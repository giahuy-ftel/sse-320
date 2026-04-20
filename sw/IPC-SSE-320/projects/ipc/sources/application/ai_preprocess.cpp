#include "ai_preprocess.h"

#include "ai_pipeline.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <executorch/runtime/platform/log.h>

using executorch::aten::ScalarType;
using executorch::aten::Tensor;

#if !defined(ET_INPUT_FLOAT_NORMALIZE_01)
#define ET_INPUT_FLOAT_NORMALIZE_01 1
#endif

#if !defined(ET_INPUT_FLOAT_IS_NCHW)
#define ET_INPUT_FLOAT_IS_NCHW 1
#endif

#if !defined(ET_INPUT_FLOAT_IMAGENET_NORM)
#define ET_INPUT_FLOAT_IMAGENET_NORM 1
#endif

#if !defined(HDLCD_RES_WIDTH)
#define HDLCD_RES_WIDTH 0
#endif

#if !defined(HDLCD_RES_HEIGHT)
#define HDLCD_RES_HEIGHT 0
#endif

static bool infer_2d_shape_from_numel(
    size_t numel,
    size_t fallback_w,
    size_t fallback_h,
    size_t& out_w,
    size_t& out_h) {
  if ((fallback_w > 0U) && (fallback_h > 0U) &&
      (fallback_w * fallback_h == numel)) {
    out_w = fallback_w;
    out_h = fallback_h;
    return true;
  }

  // Find the largest factor <= sqrt(numel) to get a reasonable 2D layout.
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

static bool convert_bgr565_to_gray_int8_resized(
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
      const uint8_t gray =
          static_cast<uint8_t>((30U * r + 59U * g + 11U * b) / 100U);
      dst[y * dst_w + x] = static_cast<int8_t>(gray);
    }
  }
  return true;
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

static bool convert_bgr565_to_rgb_float_resized(
    const uint16_t* src565,
    size_t src_w,
    size_t src_h,
    float* dst,
    size_t dst_w,
    size_t dst_h) {
  if ((src_w == 0U) || (src_h == 0U) || (dst_w == 0U) || (dst_h == 0U)) {
    return false;
  }

  const size_t dst_px = dst_w * dst_h;
  for (size_t y = 0U; y < dst_h; ++y) {
    const size_t sy = (y * src_h) / dst_h;
    for (size_t x = 0U; x < dst_w; ++x) {
      const size_t sx = (x * src_w) / dst_w;
      const uint16_t p = src565[sy * src_w + sx];
      uint8_t r, g, b;
      bgr565_to_rgb888(p, r, g, b);

#if ET_INPUT_FLOAT_NORMALIZE_01
      const float rf = static_cast<float>(r) * (1.0f / 255.0f);
      const float gf = static_cast<float>(g) * (1.0f / 255.0f);
      const float bf = static_cast<float>(b) * (1.0f / 255.0f);
#else
      const float rf = static_cast<float>(r);
      const float gf = static_cast<float>(g);
      const float bf = static_cast<float>(b);
#endif

      float r_out = rf;
      float g_out = gf;
      float b_out = bf;

#if ET_INPUT_FLOAT_IMAGENET_NORM
#if !ET_INPUT_FLOAT_NORMALIZE_01
      r_out *= (1.0f / 255.0f);
      g_out *= (1.0f / 255.0f);
      b_out *= (1.0f / 255.0f);
#endif
      r_out = (r_out - 0.485f) / 0.229f;
      g_out = (g_out - 0.456f) / 0.224f;
      b_out = (b_out - 0.406f) / 0.225f;
#endif

      const size_t pix = y * dst_w + x;
#if ET_INPUT_FLOAT_IS_NCHW
      dst[0U * dst_px + pix] = r_out;
      dst[1U * dst_px + pix] = g_out;
      dst[2U * dst_px + pix] = b_out;
#else
      const size_t out = pix * 3U;
      dst[out + 0U] = r_out;
      dst[out + 1U] = g_out;
      dst[out + 2U] = b_out;
#endif
    }
  }
  return true;
}

bool ai_usecase_prepare_generic_input_tensor(
    const AIInputBufferView& input,
    size_t input_index,
    Tensor& tensor,
    size_t tensor_nbytes) {
  const char* buffer = input.data;
  const size_t buffer_size = input.size;
  (void)input_index;

  if (buffer_size == tensor_nbytes) {
    std::memcpy(tensor.mutable_data_ptr<int8_t>(), buffer, buffer_size);
    return true;
  }

  // Generic path assumes frame buffer is BGR565 camera frame.
  if ((buffer_size % 2U) != 0U) {
    return false;
  }
  const uint16_t* src565 = reinterpret_cast<const uint16_t*>(buffer);
  const size_t src_px = buffer_size / 2U;

  size_t src_w = 0U;
  size_t src_h = 0U;
  if (!infer_2d_shape_from_numel(
          src_px,
          static_cast<size_t>(HDLCD_RES_WIDTH),
          static_cast<size_t>(HDLCD_RES_HEIGHT),
          src_w,
          src_h)) {
    return false;
  }

  if (tensor.scalar_type() == ScalarType::Char && tensor_nbytes > 0U) {
    // Try 1-channel first.
    size_t dst_w = 0U;
    size_t dst_h = 0U;
    if (infer_2d_shape_from_numel(tensor_nbytes, 0U, 0U, dst_w, dst_h)) {
      if (convert_bgr565_to_gray_int8_resized(
              src565, src_w, src_h, tensor.mutable_data_ptr<int8_t>(), dst_w, dst_h)) {
        ET_LOG(
            Info,
            "Input[%zu] resized BGR565 (%zux%zu) -> gray tensor (%zux%zu, %zu bytes)",
            input_index,
            src_w,
            src_h,
            dst_w,
            dst_h,
            tensor_nbytes);
        return true;
      }
    }

    // Then try 3-channel int8 layout.
    if ((tensor_nbytes % 3U) == 0U) {
      const size_t dst_px = tensor_nbytes / 3U;
      if (infer_2d_shape_from_numel(dst_px, 0U, 0U, dst_w, dst_h) &&
          convert_bgr565_to_rgb_int8_resized(
              src565, src_w, src_h, tensor.mutable_data_ptr<int8_t>(), dst_w, dst_h)) {
        ET_LOG(
            Info,
            "Input[%zu] resized BGR565 (%zux%zu) -> int8 RGB tensor (%zux%zu, %zu bytes)",
            input_index,
            src_w,
            src_h,
            dst_w,
            dst_h,
            tensor_nbytes);
        return true;
      }
    }
  }

  if (tensor.scalar_type() == ScalarType::Float &&
      (tensor_nbytes % (3U * sizeof(float))) == 0U) {
    const size_t dst_px = tensor_nbytes / (3U * sizeof(float));
    size_t dst_w = 0U;
    size_t dst_h = 0U;
    if (infer_2d_shape_from_numel(dst_px, 0U, 0U, dst_w, dst_h) &&
        convert_bgr565_to_rgb_float_resized(
            src565, src_w, src_h, tensor.mutable_data_ptr<float>(), dst_w, dst_h)) {
      ET_LOG(
          Info,
          "Input[%zu] resized BGR565 (%zux%zu) -> float RGB tensor (%zux%zu, %zu bytes) [%s, %s, %s]",
          input_index,
          src_w,
          src_h,
          dst_w,
          dst_h,
          tensor_nbytes,
#if ET_INPUT_FLOAT_NORMALIZE_01
          "norm_01"
#else
          "raw_255"
#endif
          ,
#if ET_INPUT_FLOAT_IS_NCHW
          "NCHW"
#else
          "HWC"
#endif
          ,
#if ET_INPUT_FLOAT_IMAGENET_NORM
          "imagenet_norm"
#else
          "no_imagenet_norm"
#endif
      );
      return true;
    }
  }

  return false;
}
