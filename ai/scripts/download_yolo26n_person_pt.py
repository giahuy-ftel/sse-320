#!/usr/bin/env python3
"""
Download YOLO model weights through Ultralytics and save a .pt checkpoint.

Optional: convert detection head to single-class "person" (class id 0) and save
as a person-only checkpoint.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import torch
from ultralytics import YOLO

DEFAULT_OUT = (
    Path(__file__).resolve().parents[1] / "models" / "yolo26" / "yolo26n_person_only.pt"
)


def _replace_last_conv_out_channel_to_one(conv: torch.nn.Conv2d, class_id: int) -> torch.nn.Conv2d:
    """Create a new conv with out_channels=1 from one selected output channel."""
    if class_id < 0 or class_id >= conv.out_channels:
        raise ValueError(
            f"class_id={class_id} out of range for conv with out_channels={conv.out_channels}"
        )
    new_conv = torch.nn.Conv2d(
        in_channels=conv.in_channels,
        out_channels=1,
        kernel_size=conv.kernel_size,
        stride=conv.stride,
        padding=conv.padding,
        dilation=conv.dilation,
        groups=conv.groups,
        bias=(conv.bias is not None),
        padding_mode=conv.padding_mode,
    )
    with torch.no_grad():
        new_conv.weight.copy_(conv.weight[class_id : class_id + 1, ...])
        if conv.bias is not None:
            new_conv.bias.copy_(conv.bias[class_id : class_id + 1])
    return new_conv


def _shrink_detect_head_to_one_class(model: torch.nn.Module, class_id: int) -> None:
    """
    Convert Ultralytics Detect head class branch to 1 class by slicing class_id.

    This is a structural conversion (no retraining). It keeps bbox branch weights
    untouched and selects one class-logit channel from class branch.
    """
    # Detect head is typically the last module.
    detect_head = model.model[-1]
    old_nc = int(getattr(detect_head, "nc", 0))
    if old_nc <= 0:
        raise RuntimeError("Unable to detect original number of classes (nc).")
    if class_id >= old_nc:
        raise ValueError(f"class_id={class_id} must be < nc={old_nc}")

    def patch_cv3_module_list(name: str) -> bool:
        cv3 = getattr(detect_head, name, None)
        if cv3 is None:
            return False
        if not isinstance(cv3, torch.nn.ModuleList):
            return False

        patched_any = False
        for i, branch in enumerate(cv3):
            if not isinstance(branch, torch.nn.Sequential) or len(branch) == 0:
                continue
            last = branch[-1]
            if isinstance(last, torch.nn.Conv2d) and last.out_channels == old_nc:
                branch[-1] = _replace_last_conv_out_channel_to_one(last, class_id)
                patched_any = True
            cv3[i] = branch
        setattr(detect_head, name, cv3)
        return patched_any

    patched = patch_cv3_module_list("cv3")
    # Some end2end variants carry one-to-one heads too.
    patched = patch_cv3_module_list("one2one_cv3") or patched

    if not patched:
        raise RuntimeError(
            "Failed to patch detect class head. Unexpected Detect head layout for this Ultralytics version."
        )

    detect_head.nc = 1
    if hasattr(detect_head, "no"):
        # no = reg_max*4 + nc in Ultralytics Detect head
        reg_max = int(getattr(detect_head, "reg_max", 16))
        detect_head.no = reg_max * 4 + 1

    # Metadata
    if hasattr(model, "nc"):
        model.nc = 1
    if hasattr(model, "names"):
        model.names = {0: "person"}


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser("Download Ultralytics YOLO and save .pt (optional person-only)")
    p.add_argument("--model", default="yolo26n.pt", help="Ultralytics model identifier to download.")
    p.add_argument(
        "--out",
        default=str(DEFAULT_OUT),
        help="Output .pt path.",
    )
    p.add_argument(
        "--person-only",
        action="store_true",
        help="Convert detect head to single class using class id 0 (person).",
    )
    p.add_argument(
        "--person-class-id",
        type=int,
        default=0,
        help="Class id to keep when --person-only is set (default: 0).",
    )
    return p.parse_args()


def main() -> None:
    args = parse_args()
    out_path = Path(args.out).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    print(f"Loading model via Ultralytics: {args.model}", flush=True)
    yolo = YOLO(args.model)
    yolo.model.eval()

    if args.person_only:
        print(f"Converting detect head to one class (class_id={args.person_class_id})...", flush=True)
        _shrink_detect_head_to_one_class(yolo.model, args.person_class_id)
        print("Set class metadata to {0: 'person'}", flush=True)

    print(f"Saving checkpoint: {out_path}", flush=True)
    # YOLO.save() writes a standard Ultralytics .pt checkpoint.
    yolo.save(str(out_path))
    print("Done.", flush=True)


if __name__ == "__main__":
    main()
