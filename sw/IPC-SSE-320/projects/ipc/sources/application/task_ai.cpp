#include "task_ai.h"
#include "app.h"

#include "inference_process.hpp"
#include "model.h"
#include "labels.h"
#include "platform_drivers.h"

#include <cmsis_core.h>
#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#include <cstdint>
#include <cstring>
#include <cmath>
#include <limits>
#include <vector>

// #include "system_event.h"

/**
 * ################################################################
 *                          THREAD
 * ################################################################
 */
LOG_MODULE_REGISTER(task_ai);

ZBUS_CHAN_DECLARE(video_chan);

#define TASK_AI_STACK_SIZE 4096
#define TASK_AI_PRIORITY 5

static void task_ai_entry(void *arg1, void *arg2, void *arg3);

ZBUS_SUBSCRIBER_DEFINE(task_ai_sub, 4);

K_THREAD_DEFINE(task_ai_tid,            /* thread name/id */
                TASK_AI_STACK_SIZE,     /* stack size */
                task_ai_entry,          /* entry */
                NULL, NULL, NULL,
                TASK_AI_PRIORITY,       /* priority */
                0,                      /* options */
                0);                     /* start delay */



/**
 * ################################################################
 *                          AI
 * ################################################################
 */
constexpr size_t kModelWidth = 224U;
constexpr size_t kModelHeight = 224U;
constexpr size_t kModelChannels = 3U;
constexpr size_t kModelPixelCount = kModelWidth * kModelHeight;
constexpr size_t kModelInputSize = kModelPixelCount * kModelChannels;
constexpr size_t kModelOutputSize = 1001U;
constexpr size_t kTopK = 5U;

uint8_t tensor_arena[TENSOR_ARENA_SIZE] TENSOR_ARENA_ATTR;

#define INPUT_ATTR  __aligned(4)
#define OUTPUT_ATTR __aligned(4)

static int8_t mobilenet_input[kModelInputSize] INPUT_ATTR;
static int8_t inference_output[kModelOutputSize] OUTPUT_ATTR;

static void bgr565_to_rgb888_int8(const uint8_t *src_bgr565,
                                  int8_t *dst_rgb888_int8,
                                  size_t pixel_count);
static void print_top_results(const int8_t *scores, size_t score_count);
static void run_ai(void);

/**
 * ################################################################
 *                          IMPLEMENTATIONS
 * ################################################################
 */

static void task_ai_entry(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    LOG_INF("Task ai entry");

    const struct zbus_channel *chan;

    while (1) {
        // k_sleep(K_FOREVER);
        if (!zbus_sub_wait(&task_ai_sub, &chan, K_FOREVER)) {
            if (chan == &video_chan) {
                sys_msg_type_t msg;
                zbus_chan_read(&video_chan, &msg, K_NO_WAIT);
                if (msg == SYS_MSG_VIDEO_FRAME) {
                    LOG_INF("Task ai start inference");
                    run_ai();
                }
            }
        }
    }
}

static void run_ai(void)
{
    uint8_t *frame_bgr565 = (uint8_t *)platform_get_hdlcd_framebuffer_base();
    bgr565_to_rgb888_int8(frame_bgr565, mobilenet_input, kModelPixelCount);

    InferenceProcess::InferenceProcess process(tensor_arena, sizeof(tensor_arena));

    InferenceProcess::DataPtr model_ptr(
        (void *)vela_output_mobilenet_v2_1_0_224_INT8_vela_tflite,
        sizeof(vela_output_mobilenet_v2_1_0_224_INT8_vela_tflite));

    std::vector<InferenceProcess::DataPtr> inputs = {
        InferenceProcess::DataPtr(
            reinterpret_cast<uint8_t *>(mobilenet_input),
            sizeof(mobilenet_input))
    };

    std::vector<InferenceProcess::DataPtr> outputs = {
        InferenceProcess::DataPtr(
            reinterpret_cast<uint8_t *>(inference_output),
            sizeof(inference_output))
    };

    std::vector<InferenceProcess::DataPtr> expected_outputs;

    InferenceProcess::InferenceJob job(
        "mobilenet_v2_1_0_224_INT8_vela_tflite",
        model_ptr,
        inputs,
        outputs,
        expected_outputs);

    for (auto &in : job.input) {
        in.clean();
    }
    bool failed = process.runJob(job);

    for (auto &out : job.output) {
        out.invalidate();
    }

    if (failed) {
        LOG_ERR("Inference failed");
        return;
    }

    LOG_INF("Inference OK");
    print_top_results(inference_output, kModelOutputSize);
}

static void print_top_results(const int8_t *scores, size_t score_count)
{
    int best_indices[kTopK];
    int8_t best_scores[kTopK];
    float probs[kModelOutputSize];

    for (size_t i = 0; i < kTopK; ++i) {
        best_indices[i] = -1;
        best_scores[i] = std::numeric_limits<int8_t>::min();
    }

    /* Convert quantized logits to softmax probabilities for readable output. */
    int8_t max_score = std::numeric_limits<int8_t>::min();
    for (size_t i = 0; i < score_count; ++i) {
        if (scores[i] > max_score) {
            max_score = scores[i];
        }
    }

    float sum_exp = 0.0f;
    for (size_t i = 0; i < score_count; ++i) {
        probs[i] = std::exp((float)scores[i] - (float)max_score);
        sum_exp += probs[i];
    }
    if (sum_exp > 0.0f) {
        for (size_t i = 0; i < score_count; ++i) {
            probs[i] /= sum_exp;
        }
    }

    for (size_t i = 0; i < score_count; ++i) {
        const int8_t score = scores[i];

        for (size_t slot = 0; slot < kTopK; ++slot) {
            if (score <= best_scores[slot]) {
                continue;
            }

            for (size_t shift = kTopK - 1U; shift > slot; --shift) {
                best_scores[shift] = best_scores[shift - 1U];
                best_indices[shift] = best_indices[shift - 1U];
            }

            best_scores[slot] = score;
            best_indices[slot] = (int)i;
            break;
        }
    }

    for (size_t i = 0; i < kTopK; ++i) {
        const int idx = best_indices[i];
        const float conf_pct = (idx >= 0) ? (probs[(size_t)idx] * 100.0f) : 0.0f;
        const uint32_t conf_x100 = (uint32_t)(conf_pct * 100.0f + 0.5f);
        LOG_INF("Top[%u] class=%d confidence=%u.%02u%% raw_score=%d",
               (unsigned int)i,
               idx,
               (unsigned int)(conf_x100 / 100U),
               (unsigned int)(conf_x100 % 100U),
               (int)best_scores[i]);
    }
    LOG_INF("RESULT: %s\n", mobilenet_v2_label_or_unknown((size_t)best_indices[0] - 1));
}

static void bgr565_to_rgb888_int8(const uint8_t *src_bgr565,
                                  int8_t *dst_rgb888_int8,
                                  size_t pixel_count)
{
    for (size_t i = 0; i < pixel_count; ++i) {
        const uint16_t pixel =
            (uint16_t)src_bgr565[(i * 2U) + 0U] |
            ((uint16_t)src_bgr565[(i * 2U) + 1U] << 8U);

        const uint8_t blue = (uint8_t)(((pixel >> 11) & 0x1FU) << 3U);
        const uint8_t green = (uint8_t)(((pixel >> 5) & 0x3FU) << 2U);
        const uint8_t red = (uint8_t)((pixel & 0x1FU) << 3U);

        dst_rgb888_int8[(i * 3U) + 0U] = (int8_t)((int)red - 128);
        dst_rgb888_int8[(i * 3U) + 1U] = (int8_t)((int)green - 128);
        dst_rgb888_int8[(i * 3U) + 2U] = (int8_t)((int)blue - 128);
    }
}
