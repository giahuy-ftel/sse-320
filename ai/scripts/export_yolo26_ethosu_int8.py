#!/usr/bin/env python3
"""
Export YOLO .pt -> torch.export .pt2 -> ExecuTorch .pte for Ethos-U backend.

This script intentionally does NOT run PT2E quantization.
"""

import argparse
import glob
import os
import shutil
import site
import sys
import time
from pathlib import Path

import torch
from ultralytics import YOLO

def _prefer_local_executorch_source() -> None:
    """
    Allow running this script from ai/ without requiring pip-installed executorch.
    """
    script_dir = Path(__file__).resolve().parent
    local_src = script_dir.parent / "executorch"
    if local_src.is_dir():
        local_src_str = str(local_src)
        if local_src_str not in sys.path:
            sys.path.insert(0, local_src_str)


_prefer_local_executorch_source()


def _resolve_local_executorch_root() -> Path:
    """
    Resolve local ExecuTorch checkout root used by this workspace.
    """
    script_dir = Path(__file__).resolve().parent
    candidates = [
        script_dir.parent / "executorch",  # /ai/executorch (expected)
        script_dir / "executorch",         # fallback for legacy layout
    ]
    for candidate in candidates:
        if candidate.is_dir():
            return candidate
    return candidates[0]

from executorch.backends.arm.ethosu import EthosUCompileSpec, EthosUPartitioner
from executorch.backends.arm.quantizer import (
    EthosUQuantizer,
    get_symmetric_quantization_config as get_ethosu_quant_config,
)
from executorch.backends.cortex_m.passes.replace_quant_nodes_pass import ReplaceQuantNodesPass
from executorch.exir import (
    EdgeCompileConfig,
    ExecutorchBackendConfig,
    to_edge_transform_and_lower,
)
from executorch.exir.passes.quantize_io_pass import QuantizeInputs, QuantizeOutputs
from torchao.quantization.pt2e import move_exported_model_to_eval
from torchao.quantization.pt2e.quantize_pt2e import convert_pt2e, prepare_pt2e


def patch_ultralytics_checkpoint_compat() -> None:
    """
    Some Ultralytics checkpoints reference symbols that are missing in newer
    package versions (e.g., E2ELoss). Provide a lightweight shim so torch.load
    can deserialize trusted local checkpoints.
    """
    try:
        import ultralytics.utils.loss as loss_mod

        if not hasattr(loss_mod, "E2ELoss"):
            class E2ELoss:  # noqa: D401 - compatibility shim only
                pass

            loss_mod.E2ELoss = E2ELoss
    except Exception:
        pass


class YoloWrapper(torch.nn.Module):
    def __init__(
        self,
        model: torch.nn.Module,
        output_mode: str = "raw_head",
        candidate_count: int = 300,
        enforce_candidate_count: bool = False,
    ) -> None:
        super().__init__()
        self.model = model.eval()
        self.num_classes = int(getattr(model, "nc", 80))
        self.output_mode = output_mode
        self.candidate_count = candidate_count
        self.enforce_candidate_count = enforce_candidate_count

    def _infer_boxes_candidate_dim(self, boxes: torch.Tensor) -> int:
        # Common raw shapes: [N, A, 4] or [N, 4, A]
        if boxes.ndim == 3:
            if boxes.shape[-1] == 4:
                return 1
            if boxes.shape[1] == 4:
                return 2
            return 1 if boxes.shape[1] >= boxes.shape[2] else 2
        return max(1, boxes.ndim - 1)

    def _infer_scores_candidate_dim(self, scores: torch.Tensor, num_candidates: int) -> int:
        for d in range(scores.ndim - 1, 0, -1):
            if scores.shape[d] == num_candidates:
                return d
        if scores.ndim == 3:
            return 2 if scores.shape[2] >= scores.shape[1] else 1
        return max(1, scores.ndim - 1)

    def _resize_candidate_dim(self, t: torch.Tensor, dim: int, target_count: int) -> torch.Tensor:
        current_count = t.shape[dim]
        if current_count == target_count:
            return t
        if current_count > target_count:
            return t.narrow(dim, 0, target_count)

        pad_shape = list(t.shape)
        pad_shape[dim] = target_count - current_count
        pad = torch.zeros(pad_shape, dtype=t.dtype, device=t.device)
        return torch.cat((t, pad), dim=dim)

    def _apply_fixed_candidate_count(
        self, boxes: torch.Tensor, scores: torch.Tensor
    ) -> tuple[torch.Tensor, torch.Tensor]:
        if not self.enforce_candidate_count:
            return boxes, scores
        if self.candidate_count is None or self.candidate_count <= 0:
            return boxes, scores

        box_cand_dim = self._infer_boxes_candidate_dim(boxes)
        num_candidates = boxes.shape[box_cand_dim]
        score_cand_dim = self._infer_scores_candidate_dim(scores, num_candidates)

        boxes = self._resize_candidate_dim(boxes, box_cand_dim, self.candidate_count)
        scores = self._resize_candidate_dim(scores, score_cand_dim, self.candidate_count)
        return boxes, scores

    def forward(self, x: torch.Tensor):
        y = self.model(x)

        # Preferred path for embedded runtime: expose raw head tensors.
        if self.output_mode == "raw_head":
            if isinstance(y, dict):
                y = y["one2many"] if "one2many" in y else y
                boxes = y["boxes"]
                scores = y["scores"]
                boxes, scores = self._apply_fixed_candidate_count(boxes, scores)
                return boxes, scores

            # Typical eval output is tuple/list where y[0] is [B, 4 + C, A] or [B, A, 4 + C].
            if isinstance(y, (list, tuple)) and len(y) > 0 and torch.is_tensor(y[0]):
                pred = y[0]
                if pred.ndim == 3:
                    if pred.shape[1] >= 4 + self.num_classes:
                        boxes = pred[:, 0:4, :]
                        scores = pred[:, 4 : 4 + self.num_classes, :]
                        boxes, scores = self._apply_fixed_candidate_count(boxes, scores)
                        return boxes, scores
                    if pred.shape[-1] >= 4 + self.num_classes:
                        boxes = pred[:, :, 0:4]
                        scores = pred[:, :, 4 : 4 + self.num_classes]
                        boxes, scores = self._apply_fixed_candidate_count(boxes, scores)
                        return boxes, scores

        if isinstance(y, (list, tuple)):
            return y[0]
        if isinstance(y, dict):
            return next(iter(y.values()))
        return y


def patch_tosa_serializer_ctor_compat() -> None:
    """Make TosaSerializer ctor tolerant to target* vs tosa_version_* kwargs."""
    from executorch.backends.arm.tosa import backend as _tosa_backend

    ts = _tosa_backend.ts
    orig = ts.TosaSerializer

    class CompatTosaSerializer(orig):
        def __init__(self, pathPrefix, *args, **kwargs):
            try:
                super().__init__(pathPrefix, *args, **kwargs)
                return
            except TypeError:
                retry = dict(kwargs)

                if any(
                    k in retry
                    for k in (
                        "tosa_version_major",
                        "tosa_version_minor",
                        "tosa_version_patch",
                        "tosa_version_draft",
                    )
                ):
                    if "tosa_version_major" in retry and "targetMajor" not in retry:
                        retry["targetMajor"] = retry.pop("tosa_version_major")
                    if "tosa_version_minor" in retry and "targetMinor" not in retry:
                        retry["targetMinor"] = retry.pop("tosa_version_minor")
                    if "tosa_version_patch" in retry and "targetPatch" not in retry:
                        retry["targetPatch"] = retry.pop("tosa_version_patch")
                    if "tosa_version_draft" in retry and "targetDraft" not in retry:
                        retry["targetDraft"] = retry.pop("tosa_version_draft")
                else:
                    if "targetMajor" in retry and "tosa_version_major" not in retry:
                        retry["tosa_version_major"] = retry.pop("targetMajor")
                    if "targetMinor" in retry and "tosa_version_minor" not in retry:
                        retry["tosa_version_minor"] = retry.pop("targetMinor")
                    if "targetPatch" in retry and "tosa_version_patch" not in retry:
                        retry["tosa_version_patch"] = retry.pop("targetPatch")
                    if "targetDraft" in retry and "tosa_version_draft" not in retry:
                        retry["tosa_version_draft"] = retry.pop("targetDraft")

                super().__init__(pathPrefix, *args, **retry)

    ts.TosaSerializer = CompatTosaSerializer


def _add_venv_site_packages(venv_root: str) -> bool:
    candidates = sorted(glob.glob(os.path.join(venv_root, "lib", "python*", "site-packages")))
    added = False
    for candidate in candidates:
        if os.path.isdir(candidate) and candidate not in sys.path:
            site.addsitedir(candidate)
            added = True
    return added


def ensure_vela_importable() -> None:
    # First, try direct import from current interpreter env.
    try:
        from ethosu.vela import vela  # noqa: F401

        return
    except Exception:
        pass

    # Fallback for containerized split envs where Vela lives in /opt/vela-venv.
    for root in ("/opt/vela-venv", os.environ.get("VELA_VENV", "")):
        if root and os.path.isdir(root):
            _add_venv_site_packages(root)
            try:
                from ethosu.vela import vela as _vela  # type: ignore
                from executorch.backends.arm import arm_vela as _arm_vela

                _arm_vela.vela = _vela
                _arm_vela.has_vela = True
                return
            except Exception:
                continue

    raise RuntimeError(
        "ethos-u-vela is not importable. Install it into this .venv "
        "or provide /opt/vela-venv (or $VELA_VENV) with a valid site-packages."
    )


def ensure_exir_schema_resources() -> None:
    """
    Some source checkouts miss packaged schema files expected by
    executorch.exir._serialize importlib.resources calls.
    """
    root = _resolve_local_executorch_root()
    schema_dir = root / "schema"
    serialize_dir = root / "exir" / "_serialize"
    for name in ("program.fbs", "scalar_type.fbs"):
        src = schema_dir / name
        dst = serialize_dir / name
        if not dst.exists():
            if not src.exists():
                raise FileNotFoundError(
                    f"Missing {name}: expected source at {src} for ExecuTorch serialization."
                )
            shutil.copy2(src, dst)
            print(f"Installed missing schema resource: {dst}", flush=True)


def strip_unsupported_call_module_nodes(graph_module: torch.fx.GraphModule) -> torch.fx.GraphModule:
    """Arm PT2E passes do not support call_module nodes like export guard modules."""
    to_erase = []
    for node in graph_module.graph.nodes:
        if node.op == "call_module":
            if node.target == "_guards_fn" or len(node.users) == 0:
                to_erase.append(node)

    for node in reversed(to_erase):
        graph_module.graph.erase_node(node)

    graph_module.graph.lint()
    graph_module.recompile()
    return graph_module


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser("Export YOLO .pt -> .pt2 -> Ethos-U .pte")
    parser.add_argument("--weights", default=None, help="local .pt; if omitted, download from HF")
    parser.add_argument("--hf-repo", default="openvision/yolo26-n")
    parser.add_argument("--hf-filename", default="model.pt")
    parser.add_argument("--imgsz", type=int, default=640)
    parser.add_argument(
        "--mode",
        choices=("fp32", "int8_ethosu"),
        default="fp32",
        help="fp32: no quantization; int8_ethosu: PT2E int8 quantization for Ethos-U delegate.",
    )

    parser.add_argument(
        "--output-mode",
        choices=("raw_head", "native"),
        default="raw_head",
        help="raw_head: emit YOLO raw boxes/scores; native: emit first model output.",
    )
    parser.add_argument(
        "--candidate-count",
        type=int,
        default=300,
        help="Target candidate count used when --candidate-count-in-graph is enabled.",
    )
    parser.add_argument(
        "--candidate-count-in-graph",
        action="store_true",
        help="Enforce fixed candidate count in graph (adds truncate/pad ops).",
    )

    parser.add_argument("--ethosu-target", default="ethos-u85-2048")
    parser.add_argument("--ethosu-system-config", default=None)
    parser.add_argument("--ethosu-memory-mode", default=None)
    parser.add_argument("--ethosu-config-ini", default=None)
    parser.add_argument("--calib-steps", type=int, default=32, help="Calibration steps for int8_ethosu mode.")
    parser.add_argument("--calib-log-every", type=int, default=1, help="Log every N calibration steps.")
    parser.add_argument(
        "--quantized-io",
        action="store_true",
        help="(int8_ethosu mode) Keep model inputs/outputs quantized by removing boundary q/dq ops.",
    )

    parser.add_argument(
        "--pt2-out",
        default="yolo26_pre_tosa.pt2",
        help="torch.export graph artifact before TOSA lowering",
    )
    parser.add_argument("--out", default="yolo26_ethosu_u85_2048.pte", help="final ExecuTorch program")
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    t0 = time.time()

    weights = args.weights
    if not weights:
        from huggingface_hub import hf_hub_download

        weights = hf_hub_download(repo_id=args.hf_repo, filename=args.hf_filename)
        print(f"Downloaded weights to: {weights}", flush=True)

    print(f"Loading model from: {weights}", flush=True)
    patch_ultralytics_checkpoint_compat()
    yolo = YOLO(weights)

    # Disable end2end postprocess branch for stable raw export behavior.
    if hasattr(yolo.model, "end2end"):
        yolo.model.end2end = False

    model = YoloWrapper(
        yolo.model,
        output_mode=args.output_mode,
        candidate_count=args.candidate_count,
        enforce_candidate_count=args.candidate_count_in_graph,
    ).eval()

    if args.mode == "int8_ethosu" and args.output_mode == "raw_head":
        # Force Detect training branch to bypass decode/make_anchors path, which can
        # introduce FX patterns currently unsupported by Arm PT2E passes.
        detect_head = model.model.model[-1]
        detect_head.train()
        # Keep BN layers in eval to avoid training-only batch_norm ops that later
        # fail ExecuTorch out-variant requirements.
        for module in detect_head.modules():
            if isinstance(module, torch.nn.modules.batchnorm._BatchNorm):
                module.eval()
        print("int8_ethosu+raw_head: using Detect training branch with BN in eval.", flush=True)

    if args.output_mode == "raw_head":
        if args.candidate_count > 0 and not args.candidate_count_in_graph:
            print(
                "candidate-count is not enforced in-graph; outputs are emitted directly from backend.",
                flush=True,
            )
        if args.candidate_count_in_graph:
            print(
                f"candidate-count is enforced in-graph at {args.candidate_count}.",
                flush=True,
            )

    sample_inputs = (torch.randn(1, 3, args.imgsz, args.imgsz),)

    patch_tosa_serializer_ctor_compat()
    ensure_vela_importable()
    ensure_exir_schema_resources()

    compile_spec_kwargs = {
        "target": args.ethosu_target,
        "system_config": args.ethosu_system_config,
        "memory_mode": args.ethosu_memory_mode,
    }
    if args.ethosu_config_ini:
        compile_spec_kwargs["config_ini"] = args.ethosu_config_ini
    compile_spec = EthosUCompileSpec(**compile_spec_kwargs)

    print(
        f"Compile spec ready (target={args.ethosu_target}, system_config={args.ethosu_system_config}, "
        f"memory_mode={args.ethosu_memory_mode}, mode={args.mode}).",
        flush=True,
    )

    if args.mode == "fp32":
        print("Exporting float graph to .pt2...", flush=True)
        exported_program = torch.export.export(model, sample_inputs)
    else:
        print("Exporting training graph for int8 PT2E...", flush=True)
        training_graph = torch.export.export(model, sample_inputs).module()
        training_graph = strip_unsupported_call_module_nodes(training_graph)
        quantizer = EthosUQuantizer(compile_spec)
        quant_config = get_ethosu_quant_config()
        quantizer.set_global(quant_config)
        if args.quantized_io:
            quantizer.set_io(quant_config)

        print("Preparing PT2E quantization observers...", flush=True)
        prepared = prepare_pt2e(training_graph, quantizer)

        print(f"Calibrating with {args.calib_steps} step(s)...", flush=True)
        with torch.inference_mode():
            for i in range(args.calib_steps):
                prepared(torch.randn(1, 3, args.imgsz, args.imgsz))
                if (
                    args.calib_log_every > 0
                    and ((i + 1) % args.calib_log_every == 0 or (i + 1) == args.calib_steps)
                ):
                    print(f"  calibration {i + 1}/{args.calib_steps}", flush=True)

        print("Converting calibrated graph to quantized graph...", flush=True)
        quantized = convert_pt2e(prepared)
        move_exported_model_to_eval(quantized)
        exported_program = torch.export.export(quantized, sample_inputs)

    if hasattr(torch.export, "save"):
        torch.export.save(exported_program, args.pt2_out)
        print(f"Wrote {args.pt2_out}", flush=True)
    else:
        print("torch.export.save not available; skipped writing .pt2 artifact", flush=True)

    print("Lowering to edge and partitioning for Ethos-U...", flush=True)
    edge_encoder = to_edge_transform_and_lower(
        programs=exported_program,
        partitioner=[EthosUPartitioner(compile_spec)],
        compile_config=EdgeCompileConfig(_check_ir_validity=False),
    )

    if args.mode == "int8_ethosu":
        if args.quantized_io:
            # Remove leading input quantize ops so runtime expects quantized inputs.
            ep = edge_encoder.exported_program()
            graph = ep.graph_module.graph
            quant_input_indices = []
            for i, user_input in enumerate(ep.graph_signature.user_inputs):
                placeholders = [n for n in graph.nodes if n.op == "placeholder" and n.name == user_input]
                if not placeholders:
                    continue
                placeholder = placeholders[0]
                if len(placeholder.users) != 1:
                    continue
                input_user = next(iter(placeholder.users))
                if (
                    getattr(input_user, "op", None) == "call_function"
                    and "quantize_per_tensor" in str(getattr(input_user, "target", ""))
                ):
                    quant_input_indices.append(i)
            if quant_input_indices:
                edge_encoder = edge_encoder.transform([QuantizeInputs(edge_encoder, quant_input_indices)])

            # Remove trailing output dequantize ops so outputs stay quantized.
            output_node = edge_encoder.exported_program().graph_module.graph.output_node()
            output_vals = (
                list(output_node.args[0])
                if isinstance(output_node.args[0], (list, tuple))
                else [output_node.args[0]]
            )
            dq_output_indices = [
                i
                for i, n in enumerate(output_vals)
                if getattr(n, "op", None) == "call_function"
                and "dequantize_per_tensor" in str(getattr(n, "target", ""))
            ]
            if dq_output_indices:
                edge_encoder = edge_encoder.transform([QuantizeOutputs(edge_encoder, dq_output_indices)])

        print("Applying quant node replacement pass...", flush=True)
        edge_encoder = edge_encoder.transform([ReplaceQuantNodesPass()])

    print("Serializing ExecuTorch program...", flush=True)
    et_program = edge_encoder.to_executorch(
        config=ExecutorchBackendConfig(extract_delegate_segments=False)
    )

    with open(args.out, "wb") as out_file:
        out_file.write(et_program.buffer)

    print(f"Wrote {args.out}", flush=True)
    print(f"Done in {time.time() - t0:.1f}s", flush=True)


if __name__ == "__main__":
    main()
