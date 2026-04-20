#include "ai_pipeline.h"

#include "ai_preprocess.h"

#include "hal_display.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>

#include <executorch/runtime/platform/log.h>

using executorch::aten::ScalarType;
using executorch::aten::Tensor;
using executorch::runtime::EValue;

struct DetectionBox {
  float x1;
  float y1;
  float x2;
  float y2;
  float score;
};

#if defined(ET_YOLO_SCORE_SCALE)
static constexpr float kYoloScoreScale = ET_YOLO_SCORE_SCALE;
#else
static constexpr float kYoloScoreScale = (1.0f / 255.0f);
#endif

#if defined(ET_YOLO_SCORE_ZP)
static constexpr int32_t kYoloScoreZeroPoint = ET_YOLO_SCORE_ZP;
#else
static constexpr int32_t kYoloScoreZeroPoint = -128;
#endif

#if defined(ET_YOLO_BOX_SCALE)
static constexpr float kYoloBoxScale = ET_YOLO_BOX_SCALE;
#else
static constexpr float kYoloBoxScale = (1.0f / 255.0f);
#endif

#if defined(ET_YOLO_BOX_ZP)
static constexpr int32_t kYoloBoxZeroPoint = ET_YOLO_BOX_ZP;
#else
static constexpr int32_t kYoloBoxZeroPoint = -128;
#endif

#if defined(ET_YOLO_SCORE_THRESHOLD)
static constexpr float kYoloScoreThreshold = ET_YOLO_SCORE_THRESHOLD;
#else
static constexpr float kYoloScoreThreshold = 0.45f;
#endif

#if defined(ET_YOLO_NMS_IOU_THRESHOLD)
static constexpr float kYoloNmsIouThreshold = ET_YOLO_NMS_IOU_THRESHOLD;
#else
static constexpr float kYoloNmsIouThreshold = 0.45f;
#endif

#if defined(ET_YOLO_MAX_DRAW)
static constexpr size_t kYoloMaxDraw = ET_YOLO_MAX_DRAW;
#else
static constexpr size_t kYoloMaxDraw = 5U;
#endif

#if defined(ET_YOLO_BOX_LINE_WIDTH)
static constexpr uint32_t kYoloBoxLineWidth = ET_YOLO_BOX_LINE_WIDTH;
#else
static constexpr uint32_t kYoloBoxLineWidth = 3U;
#endif

#if defined(ET_YOLO_FORCE_SIGMOID_SCORE)
static constexpr int kYoloForceSigmoidScore = ET_YOLO_FORCE_SIGMOID_SCORE;
#else
static constexpr int kYoloForceSigmoidScore = -1; // -1:auto, 0:off, 1:on
#endif

#if defined(ET_YOLO_RAW_HEAD_XYWH_DECODE)
static constexpr int kYoloRawHeadXywhDecode = ET_YOLO_RAW_HEAD_XYWH_DECODE;
#else
// Export script raw_head returns boxes from pred[:, 0:4, :] in YOLO eval path.
// Those boxes are xywh-style model-space coordinates.
static constexpr int kYoloRawHeadXywhDecode = 1;
#endif

#if defined(ET_YOLO_RAW_HEAD_GRID_OFFSET)
static constexpr int kYoloRawHeadGridOffset = ET_YOLO_RAW_HEAD_GRID_OFFSET;
#else
// Raw head here is per-grid candidate; add grid offset by default.
static constexpr int kYoloRawHeadGridOffset = 1;
#endif

#if defined(ET_YOLO_RAW_HEAD_BOX_FORMAT)
static constexpr int kYoloRawHeadBoxFormat = ET_YOLO_RAW_HEAD_BOX_FORMAT;
#else
// 0: xywh, 1: ltrb distances (anchor-free)
static constexpr int kYoloRawHeadBoxFormat = 1;
#endif

#if defined(ET_YOLO_DEBUG_VERBOSE)
static constexpr int kYoloDebugVerbose = ET_YOLO_DEBUG_VERBOSE;
#else
static constexpr int kYoloDebugVerbose = 0;
#endif

static bool infer_2d_shape_from_numel(size_t numel, size_t& out_w, size_t& out_h) {
  size_t best_w = 0U;
  for (size_t w = 1U; (w * w) <= numel; ++w) {
    if ((numel % w) == 0U) {
      best_w = w;
    }
  }
  if (best_w == 0U) {
    return false;
  }
  out_w = numel / best_w;
  out_h = best_w;
  return true;
}

static inline void bgr565_to_rgb888(
    uint16_t p,
    uint8_t& r,
    uint8_t& g,
    uint8_t& b) {
  r = static_cast<uint8_t>(((p >> 11) & 0x1FU) << 3);
  g = static_cast<uint8_t>(((p >> 5) & 0x3FU) << 2);
  b = static_cast<uint8_t>((p & 0x1FU) << 3);
}

static bool convert_bgr565_to_rgb_int8_resized(
    const uint16_t* src565,
    size_t src_w,
    size_t src_h,
    int8_t* dst,
    size_t dst_w,
    size_t dst_h) {
  if ((src_w == 0U) || (src_h == 0U) || (dst_w == 0U) || (dst_h == 0U)) {
    return false;
  }
  for (size_t y = 0U; y < dst_h; ++y) {
    const size_t sy = (y * src_h) / dst_h;
    for (size_t x = 0U; x < dst_w; ++x) {
      const size_t sx = (x * src_w) / dst_w;
      const uint16_t p = src565[sy * src_w + sx];
      uint8_t r, g, b;
      bgr565_to_rgb888(p, r, g, b);
      const size_t out = (y * dst_w + x) * 3U;
      dst[out + 0U] = static_cast<int8_t>(r);
      dst[out + 1U] = static_cast<int8_t>(g);
      dst[out + 2U] = static_cast<int8_t>(b);
    }
  }
  return true;
}

static bool ai_usecase_prepare_yolo_input_tensor(
    const AIInputBufferView& input,
    size_t input_index,
    Tensor& tensor,
    size_t tensor_nbytes) {
  if ((tensor.scalar_type() != ScalarType::Char) || ((tensor_nbytes % 3U) != 0U)) {
    return false;
  }
  if ((input.size % 2U) != 0U) {
    return false;
  }

  const uint16_t* src565 = reinterpret_cast<const uint16_t*>(input.data);
  const size_t src_px = input.size / 2U;
  size_t src_w = 0U;
  size_t src_h = 0U;
  if (!infer_2d_shape_from_numel(src_px, src_w, src_h)) {
    return false;
  }

  const size_t dst_px = tensor_nbytes / 3U;
  size_t dst_w = 0U;
  size_t dst_h = 0U;
  if (!infer_2d_shape_from_numel(dst_px, dst_w, dst_h)) {
    return false;
  }

  if (!convert_bgr565_to_rgb_int8_resized(
          src565, src_w, src_h, tensor.mutable_data_ptr<int8_t>(), dst_w, dst_h)) {
    return false;
  }

  ET_LOG(
      Info,
      "Input[%zu] YOLO BGR565 (%zux%zu) -> int8 RGB tensor (%zux%zu, %zu bytes)",
      input_index,
      src_w,
      src_h,
      dst_w,
      dst_h,
      tensor_nbytes);
  return true;
}

bool ai_usecase_prepare_input_tensor(
    const AIInputBufferView& input,
    size_t input_index,
    Tensor& tensor,
    size_t tensor_nbytes) {
  // Prefer RGB tensor conversion for YOLO models. Fall back to generic
  // path for unsupported tensor layouts.
  if (ai_usecase_prepare_yolo_input_tensor(
          input, input_index, tensor, tensor_nbytes)) {
    return true;
  }
  return ai_usecase_prepare_generic_input_tensor(
      input,
      input_index,
      tensor,
      tensor_nbytes);
}

static float tensor_value_at_dequant(
    const Tensor& tensor,
    size_t idx,
    float scale,
    int32_t zero_point) {
  if (tensor.scalar_type() == ScalarType::Float) {
    return tensor.const_data_ptr<float>()[idx];
  }
  if (tensor.scalar_type() == ScalarType::Char) {
    const int32_t q = static_cast<int32_t>(tensor.const_data_ptr<int8_t>()[idx]);
    return static_cast<float>(q - zero_point) * scale;
  }
  if (tensor.scalar_type() == ScalarType::Int) {
    return static_cast<float>(tensor.const_data_ptr<int>()[idx]);
  }
  return 0.0f;
}

static float sigmoidf(float x) {
  if (x >= 0.0f) {
    const float z = std::exp(-x);
    return 1.0f / (1.0f + z);
  }
  const float z = std::exp(x);
  return z / (1.0f + z);
}

static void log_tensor_debug_once(
    const char* name,
    const Tensor& t,
    float scale,
    int32_t zp) {
  const size_t n = t.numel();
  if (n == 0U) {
    ET_LOG(Info, "%s: empty tensor", name);
    return;
  }

  float min_v = 1.0e38f;
  float max_v = -1.0e38f;
  for (size_t i = 0U; i < n; ++i) {
    const float v = tensor_value_at_dequant(t, i, scale, zp);
    min_v = std::min(min_v, v);
    max_v = std::max(max_v, v);
  }

  ET_LOG(
      Info,
      "%s: type=%d numel=%zu dequant[min=%.5f max=%.5f] scale=%.6f zp=%d",
      name,
      static_cast<int>(t.scalar_type()),
      n,
      min_v,
      max_v,
      scale,
      static_cast<int>(zp));

  const size_t k = std::min(static_cast<size_t>(8U), n);
  for (size_t i = 0U; i < k; ++i) {
    float raw = 0.0f;
    if (t.scalar_type() == ScalarType::Float) {
      raw = t.const_data_ptr<float>()[i];
    } else if (t.scalar_type() == ScalarType::Char) {
      raw = static_cast<float>(t.const_data_ptr<int8_t>()[i]);
    } else if (t.scalar_type() == ScalarType::Int) {
      raw = static_cast<float>(t.const_data_ptr<int>()[i]);
    }
    const float dq = tensor_value_at_dequant(t, i, scale, zp);
    ET_LOG(Info, "%s[%zu]: raw=%.5f deq=%.5f", name, i, raw, dq);
  }
}

static void log_output_tensor_summary(const std::vector<EValue>& outputs) {
  ET_LOG(
      Info,
      "Task=%s output tensor summary (%zu outputs):",
      "yolo",
      outputs.size());
  for (size_t i = 0U; i < outputs.size(); ++i) {
    if (!outputs[i].isTensor()) {
      ET_LOG(Info, "Output[%zu]: non-tensor", i);
      continue;
    }
    const Tensor t = outputs[i].toTensor();
    ET_LOG(
        Info,
        "Output[%zu]: type=%d numel=%zu",
        i,
        static_cast<int>(t.scalar_type()),
        static_cast<size_t>(t.numel()));
  }
}

static inline float clampf(float v, float lo, float hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static float box_iou(const DetectionBox& a, const DetectionBox& b) {
  const float inter_x1 = std::max(a.x1, b.x1);
  const float inter_y1 = std::max(a.y1, b.y1);
  const float inter_x2 = std::min(a.x2, b.x2);
  const float inter_y2 = std::min(a.y2, b.y2);
  const float iw = std::max(0.0f, inter_x2 - inter_x1);
  const float ih = std::max(0.0f, inter_y2 - inter_y1);
  const float inter = iw * ih;

  const float area_a = std::max(0.0f, a.x2 - a.x1) * std::max(0.0f, a.y2 - a.y1);
  const float area_b = std::max(0.0f, b.x2 - b.x1) * std::max(0.0f, b.y2 - b.y1);
  const float uni = area_a + area_b - inter;
  return (uni > 0.0f) ? (inter / uni) : 0.0f;
}

static void draw_status_banner(const char* text) {
  (void)hal_display_show_box(
      2U,
      2U,
      220U,
      20U,
      HAL_DISPLAY_COLOR_BLACK,
      1U,
      true);
  (void)hal_display_set_text_color(HAL_DISPLAY_COLOR_YELLOW);
  (void)hal_display_show_text(
      text,
      strnlen(text, 96U),
      4U,
      4U,
      true);
}

static bool maybe_normalized_box(float a, float b, float c, float d) {
  const float max_abs = std::max(
      std::max(std::fabs(a), std::fabs(b)),
      std::max(std::fabs(c), std::fabs(d)));
  return max_abs <= 2.0f;
}

static float yolo_stride_for_index(size_t det_idx, size_t det_count) {
  // 224x224, 3-scale head: 28x28 + 14x14 + 7x7 = 1029
  if (det_count == 1029U) {
    if (det_idx < (28U * 28U)) {
      return 8.0f;
    }
    if (det_idx < ((28U * 28U) + (14U * 14U))) {
      return 16.0f;
    }
    return 32.0f;
  }

  // 640x640, 3-scale head: 80x80 + 40x40 + 20x20 = 8400
  if (det_count == 8400U) {
    if (det_idx < (80U * 80U)) {
      return 8.0f;
    }
    if (det_idx < ((80U * 80U) + (40U * 40U))) {
      return 16.0f;
    }
    return 32.0f;
  }

  return 1.0f;
}

static void yolo_grid_xy_for_index(
    size_t det_idx,
    size_t det_count,
    float& out_gx,
    float& out_gy) {
  out_gx = 0.0f;
  out_gy = 0.0f;

  if (det_count == 1029U) {
    // 28x28 + 14x14 + 7x7
    if (det_idx < 784U) {
      out_gx = static_cast<float>(det_idx % 28U);
      out_gy = static_cast<float>(det_idx / 28U);
      return;
    }
    if (det_idx < (784U + 196U)) {
      const size_t local = det_idx - 784U;
      out_gx = static_cast<float>(local % 14U);
      out_gy = static_cast<float>(local / 14U);
      return;
    }
    const size_t local = det_idx - (784U + 196U);
    out_gx = static_cast<float>(local % 7U);
    out_gy = static_cast<float>(local / 7U);
    return;
  }

  if (det_count == 8400U) {
    // 80x80 + 40x40 + 20x20
    if (det_idx < 6400U) {
      out_gx = static_cast<float>(det_idx % 80U);
      out_gy = static_cast<float>(det_idx / 80U);
      return;
    }
    if (det_idx < (6400U + 1600U)) {
      const size_t local = det_idx - 6400U;
      out_gx = static_cast<float>(local % 40U);
      out_gy = static_cast<float>(local / 40U);
      return;
    }
    const size_t local = det_idx - (6400U + 1600U);
    out_gx = static_cast<float>(local % 20U);
    out_gy = static_cast<float>(local / 20U);
    return;
  }
}

static DetectionBox decode_candidate_box(
    const Tensor& box_tensor,
    size_t det_idx,
    size_t det_count,
    float score,
    uint32_t display_w,
    uint32_t display_h) {
  // Exported head layout from graph: [1, 4, N] for boxes.
  const size_t idx_x = det_idx + (0U * det_count);
  const size_t idx_y = det_idx + (1U * det_count);
  const size_t idx_w = det_idx + (2U * det_count);
  const size_t idx_h = det_idx + (3U * det_count);
  float v0 = tensor_value_at_dequant(box_tensor, idx_x, kYoloBoxScale, kYoloBoxZeroPoint);
  float v1 = tensor_value_at_dequant(box_tensor, idx_y, kYoloBoxScale, kYoloBoxZeroPoint);
  float v2 = tensor_value_at_dequant(box_tensor, idx_w, kYoloBoxScale, kYoloBoxZeroPoint);
  float v3 = tensor_value_at_dequant(box_tensor, idx_h, kYoloBoxScale, kYoloBoxZeroPoint);
  const float stride = yolo_stride_for_index(det_idx, det_count);

  if (kYoloRawHeadXywhDecode != 0) {
    // Raw head decode in stride-space.
    float gx = 0.0f;
    float gy = 0.0f;
    if ((kYoloRawHeadGridOffset != 0) && (stride > 1.0f)) {
      yolo_grid_xy_for_index(det_idx, det_count, gx, gy);
    }
    DetectionBox out = {0.0f, 0.0f, 0.0f, 0.0f, score};
    if (kYoloRawHeadBoxFormat == 1) {
      // [l, t, r, b] distances from grid center (anchor-free).
      const float ax = (gx + 0.5f) * stride;
      const float ay = (gy + 0.5f) * stride;
      out.x1 = ax - std::max(0.0f, v0 * stride);
      out.y1 = ay - std::max(0.0f, v1 * stride);
      out.x2 = ax + std::max(0.0f, v2 * stride);
      out.y2 = ay + std::max(0.0f, v3 * stride);
    } else {
      // [cx, cy, w, h]
      const float cx = (v0 + gx) * stride;
      const float cy = (v1 + gy) * stride;
      const float w = std::max(0.0f, v2 * stride);
      const float h = std::max(0.0f, v3 * stride);
      out.x1 = cx - 0.5f * w;
      out.y1 = cy - 0.5f * h;
      out.x2 = cx + 0.5f * w;
      out.y2 = cy + 0.5f * h;
    }
    out.x1 = clampf(out.x1, 0.0f, static_cast<float>(display_w - 1U));
    out.y1 = clampf(out.y1, 0.0f, static_cast<float>(display_h - 1U));
    out.x2 = clampf(out.x2, 0.0f, static_cast<float>(display_w - 1U));
    out.y2 = clampf(out.y2, 0.0f, static_cast<float>(display_h - 1U));
    return out;
  }

  const bool norm = maybe_normalized_box(v0, v1, v2, v3);
  const float sx = norm ? static_cast<float>(display_w) : 1.0f;
  const float sy = norm ? static_cast<float>(display_h) : 1.0f;

  // Candidate interpretation A: [cx, cy, w, h].
  const float cx = v0 * sx;
  const float cy = v1 * sy;
  const float w = std::max(0.0f, v2 * sx);
  const float h = std::max(0.0f, v3 * sy);
  DetectionBox box_xywh = {
      cx - 0.5f * w,
      cy - 0.5f * h,
      cx + 0.5f * w,
      cy + 0.5f * h,
      score};

  // Candidate interpretation B: [x1, y1, x2, y2].
  DetectionBox box_xyxy = {v0 * sx, v1 * sy, v2 * sx, v3 * sy, score};

  const float area_xywh = std::max(0.0f, box_xywh.x2 - box_xywh.x1) *
      std::max(0.0f, box_xywh.y2 - box_xywh.y1);
  const float area_xyxy = std::max(0.0f, box_xyxy.x2 - box_xyxy.x1) *
      std::max(0.0f, box_xyxy.y2 - box_xyxy.y1);

  DetectionBox out = (area_xyxy > area_xywh) ? box_xyxy : box_xywh;
  out.x1 = clampf(out.x1, 0.0f, static_cast<float>(display_w - 1U));
  out.y1 = clampf(out.y1, 0.0f, static_cast<float>(display_h - 1U));
  out.x2 = clampf(out.x2, 0.0f, static_cast<float>(display_w - 1U));
  out.y2 = clampf(out.y2, 0.0f, static_cast<float>(display_h - 1U));
  return out;
}

static bool process_yolo_like_outputs(const std::vector<EValue>& outputs) {
  if (outputs.size() < 2U) {
    return false;
  }
  if (!outputs[0].isTensor() || !outputs[1].isTensor()) {
    return false;
  }

  const Tensor t0 = outputs[0].toTensor();
  const Tensor t1 = outputs[1].toTensor();
  const size_t n0 = t0.numel();
  const size_t n1 = t1.numel();

  // YOLO export used here yields two tensors: boxes (4*N) and scores (N).
  const Tensor* box_tensor = nullptr;
  const Tensor* score_tensor = nullptr;
  size_t det_count = 0U;
  if (n0 == (n1 * 4U)) {
    box_tensor = &t0;
    score_tensor = &t1;
    det_count = n1;
  } else if (n1 == (n0 * 4U)) {
    box_tensor = &t1;
    score_tensor = &t0;
    det_count = n0;
  } else {
    ET_LOG(
        Info,
        "YOLO postprocess skipped: expected pair (4*N, N) but got (%zu, %zu)",
        n0,
        n1);
    return false;
  }

  if (kYoloDebugVerbose != 0) {
    log_tensor_debug_once("YOLO box_tensor", *box_tensor, kYoloBoxScale, kYoloBoxZeroPoint);
    log_tensor_debug_once(
        "YOLO score_tensor", *score_tensor, kYoloScoreScale, kYoloScoreZeroPoint);
  }

  const uint32_t display_w = hal_display_get_width();
  const uint32_t display_h = hal_display_get_height();
  if ((display_w == 0U) || (display_h == 0U)) {
    ET_LOG(Info, "YOLO postprocess skipped: invalid display size %ux%u", display_w, display_h);
    return false;
  }

  std::vector<DetectionBox> candidates;
  candidates.reserve(det_count);
  float best_score_raw_any = -1.0e38f;
  float best_score_conf_any = -1.0e38f;
  size_t best_score_index = 0U;
  float min_score_raw = 1.0e38f;
  float max_score_raw = -1.0e38f;

  const bool use_sigmoid_score = (kYoloForceSigmoidScore == 1);
  const bool disable_sigmoid_score = (kYoloForceSigmoidScore == 0);
  bool auto_need_sigmoid = false;
  if (!use_sigmoid_score && !disable_sigmoid_score) {
    for (size_t i = 0U; i < det_count; ++i) {
      const float s_raw = tensor_value_at_dequant(
          *score_tensor, i, kYoloScoreScale, kYoloScoreZeroPoint);
      min_score_raw = std::min(min_score_raw, s_raw);
      max_score_raw = std::max(max_score_raw, s_raw);
    }
    auto_need_sigmoid = (min_score_raw < -0.01f) || (max_score_raw > 1.01f);
  }
  const bool apply_sigmoid_score =
      use_sigmoid_score || (!disable_sigmoid_score && auto_need_sigmoid);

  ET_LOG(
      Info,
      "YOLO score mode: sigmoid=%d raw_range=[%.5f, %.5f] thr=%.3f",
      static_cast<int>(apply_sigmoid_score),
      min_score_raw,
      max_score_raw,
      kYoloScoreThreshold);

  for (size_t i = 0U; i < det_count; ++i) {
    const float s_raw = tensor_value_at_dequant(
        *score_tensor,
        i,
        kYoloScoreScale,
        kYoloScoreZeroPoint);
    const float s = apply_sigmoid_score ? sigmoidf(s_raw) : s_raw;
    if (s_raw > best_score_raw_any) {
      best_score_raw_any = s_raw;
    }
    if (s > best_score_conf_any) {
      best_score_conf_any = s;
      best_score_index = i;
    }
    if (s < kYoloScoreThreshold) {
      continue;
    }
    DetectionBox box =
        decode_candidate_box(*box_tensor, i, det_count, s, display_w, display_h);
    if ((box.x2 <= box.x1) || (box.y2 <= box.y1)) {
      continue;
    }
    candidates.push_back(box);
  }

  if (candidates.empty()) {
    ET_LOG(
        Info,
        "YOLO: no detections above threshold %.2f (best_conf=%.5f best_raw=%.5f @ idx=%zu)",
        kYoloScoreThreshold,
        best_score_conf_any,
        best_score_raw_any,
        best_score_index);

    char overlay_text[96];
    snprintf(
        overlay_text,
        sizeof(overlay_text),
        "yolo: max=%.2f raw=%.2f",
        best_score_conf_any,
        best_score_raw_any);
    (void)best_score_index;
    draw_status_banner(overlay_text);
    return true;
  }

  std::sort(
      candidates.begin(),
      candidates.end(),
      [](const DetectionBox& a, const DetectionBox& b) { return a.score > b.score; });

  std::vector<DetectionBox> selected;
  selected.reserve(std::min(static_cast<size_t>(kYoloMaxDraw), candidates.size()));
  for (const DetectionBox& cand : candidates) {
    bool suppressed = false;
    for (const DetectionBox& kept : selected) {
      if (box_iou(cand, kept) > kYoloNmsIouThreshold) {
        suppressed = true;
        break;
      }
    }
    if (!suppressed) {
      selected.push_back(cand);
      if (selected.size() >= kYoloMaxDraw) {
        break;
      }
    }
  }

  for (size_t i = 0U; i < selected.size(); ++i) {
    const DetectionBox& b = selected[i];
    const uint32_t x = static_cast<uint32_t>(b.x1);
    const uint32_t y = static_cast<uint32_t>(b.y1);
    const uint32_t w = std::max(1U, static_cast<uint32_t>(b.x2 - b.x1));
    const uint32_t h = std::max(1U, static_cast<uint32_t>(b.y2 - b.y1));
    const uint32_t cx = x + (w / 2U);
    const uint32_t cy = y + (h / 2U);

    ET_LOG(
        Info,
        "YOLO box[%zu]: x=%u y=%u w=%u h=%u score=%.4f",
        i,
        x,
        y,
        w,
        h,
        b.score);

    // High-contrast border rectangle.
    (void)hal_display_show_box(
        x,
        y,
        w,
        h,
        HAL_DISPLAY_COLOR_RED,
        kYoloBoxLineWidth,
        false);

    // Draw filled corner and center markers so tiny boxes are still visible.
    (void)hal_display_show_box(
        x,
        y,
        6U,
        6U,
        HAL_DISPLAY_COLOR_CYAN,
        1U,
        true);
    (void)hal_display_show_box(
        (cx > 2U) ? (cx - 2U) : 0U,
        (cy > 2U) ? (cy - 2U) : 0U,
        5U,
        5U,
        HAL_DISPLAY_COLOR_GREEN,
        1U,
        true);

    // Confidence label near the top-left corner of the box.
    char conf_text[16];
    // Current score head is capped near 0.5 (sigmoid(logit<=0)).
    // Normalize display so 0.5 maps to 100%.
    const float prob_pct = clampf((b.score / 0.5f) * 100.0f, 0.0f, 100.0f);
    snprintf(conf_text, sizeof(conf_text), "%.1f%%", prob_pct);
    const uint32_t label_w = 56U;
    const uint32_t label_h = 14U;
    const uint32_t label_x =
        (x + label_w < display_w) ? x : ((display_w > label_w) ? (display_w - label_w) : 0U);
    const uint32_t label_y = (y > label_h) ? (y - label_h) : y;
    (void)hal_display_show_box(
        label_x,
        label_y,
        label_w,
        label_h,
        HAL_DISPLAY_COLOR_BLACK,
        1U,
        true);
    (void)hal_display_set_text_color(HAL_DISPLAY_COLOR_YELLOW);
    (void)hal_display_show_text(
        conf_text,
        strnlen(conf_text, sizeof(conf_text)),
        label_x + 2U,
        label_y + 2U,
        false);
  }

  char overlay_text[96];
  snprintf(
      overlay_text,
      sizeof(overlay_text),
      "yolo: det=%zu keep=%zu",
      candidates.size(),
      selected.size());
  draw_status_banner(overlay_text);

  ET_LOG(
      Info,
      "YOLO postprocess: candidates=%zu selected=%zu (thr=%.2f iou=%.2f)",
      candidates.size(),
      selected.size(),
      kYoloScoreThreshold,
      kYoloNmsIouThreshold);
  return true;
}

void ai_usecase_process_outputs(
    const std::vector<executorch::runtime::EValue>& outputs) {
  if (!process_yolo_like_outputs(outputs)) {
    log_output_tensor_summary(outputs);
    draw_status_banner("yolo: invalid outputs");
  }
}
