#include "task_ai.h"
#include "app.h"

#include "arm_memory_allocator.h"
#include "arm_perf_monitor.h"
#include "model_pte.h"
#include "platform_drivers.h"

#include <executorch/extension/data_loader/buffer_data_loader.h>
#include <executorch/runtime/core/memory_allocator.h>
#include <executorch/runtime/executor/program.h>
#include <executorch/runtime/platform/log.h>
#include <executorch/runtime/platform/platform.h>
#include <executorch/runtime/platform/runtime.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

using executorch::aten::Tensor;
using executorch::runtime::EValue;
using executorch::runtime::Error;
using executorch::runtime::HierarchicalAllocator;
using executorch::runtime::MemoryManager;
using executorch::runtime::Method;
using executorch::runtime::MethodMeta;
using executorch::runtime::Program;
using executorch::runtime::Result;
using executorch::runtime::Span;
using executorch::runtime::Tag;
using executorch::runtime::TensorInfo;
using executorch::extension::BufferDataLoader;


#if !defined(ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE)
#define ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE (2 * 1024 * 1024)
#endif
const size_t method_allocation_pool_size = ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE;
unsigned char __attribute__((aligned(16))) method_allocation_pool[method_allocation_pool_size];

#if !defined(ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE)
#define ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE 2048
#endif
#if !defined(ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE)
#define ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE 0x600
#endif

const size_t temp_allocation_pool_size = ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE;
unsigned char __attribute__((aligned(16))) temp_allocation_pool[temp_allocation_pool_size];


#if defined(ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE)
extern "C" {
size_t ethosu_fast_scratch_size = ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE;
unsigned char __attribute__((section(".bss.ethosu_scratch"), aligned(16)))
dedicated_sram[ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE];
unsigned char* ethosu_fast_scratch = dedicated_sram;
}
#endif

LOG_MODULE_REGISTER(task_ai);

ZBUS_CHAN_DECLARE(video_chan);

#define TASK_AI_STACK_SIZE 4096 * 3U
#define TASK_AI_PRIORITY 5

static void task_ai_entry(void* arg1, void* arg2, void* arg3);
static void run_ai(void);

ZBUS_SUBSCRIBER_DEFINE(task_ai_sub, 4);

K_THREAD_DEFINE(task_ai_tid,
                TASK_AI_STACK_SIZE,
                task_ai_entry,
                NULL,
                NULL,
                NULL,
                TASK_AI_PRIORITY,
                0,
                0);

extern "C" {

void et_pal_init(void) {
}

ET_NORETURN void et_pal_abort(void) {
  __builtin_trap();
}

et_timestamp_t et_pal_current_ticks(void) {
  return (et_timestamp_t)k_cycle_get_32();
}

et_tick_ratio_t et_pal_ticks_to_ns_multiplier(void) {
  return {1, 1};
}

void et_pal_emit_log_message(
    ET_UNUSED et_timestamp_t timestamp,
    et_pal_log_level_t level,
    const char* filename,
    const char* function,
    size_t line,
    const char* message,
    ET_UNUSED size_t length) {
  fprintf(
      stderr,
      "%c [executorch:%s:%lu %s()] %s\n",
      level,
      filename,
      static_cast<unsigned long>(line),
      function,
      message);
}

void* et_pal_allocate(ET_UNUSED size_t size) {
  return nullptr;
}

void et_pal_free(ET_UNUSED void* ptr) {
}

} // extern "C"

namespace {

constexpr uint32_t kYoloInputWidth = 224;
constexpr uint32_t kYoloInputHeight = 224;
constexpr size_t kYoloInputGrayBytes =
    static_cast<size_t>(kYoloInputWidth) * static_cast<size_t>(kYoloInputHeight);

// Lightweight heapless container to avoid dynamic allocation in task setup.
template <typename T>
class Box {
 public:
  Box() = default;

  ~Box() {
    if (has_value_) {
      ptr()->~T();
    }
  }

  Box(const Box&) = delete;
  Box& operator=(const Box&) = delete;

  template <typename... Args>
  void reset(Args&&... args) {
    if (has_value_) {
      ptr()->~T();
    }
    new (mem_) T(std::forward<Args>(args)...);
    has_value_ = true;
  }

  T& value() {
    return *ptr();
  }

  T* operator->() {
    return ptr();
  }

 private:
  alignas(T) uint8_t mem_[sizeof(T)];
  bool has_value_ = false;

  T* ptr() {
    return reinterpret_cast<T*>(mem_);
  }
};

struct RunnerContext {
  // RunnerContext() = default;
  // RunnerContext(const RunnerContext& ctx) = delete;
  // RunnerContext& operator=(const RunnerContext& ctx) = delete;

  const char* method_name = nullptr;

  Box<BufferDataLoader> loader;
  Box<Program> program;
  Box<ArmMemoryAllocator> method_allocator;
  Box<ArmMemoryAllocator> temp_allocator;
  std::vector<Span<uint8_t>> planned_spans;
  Box<HierarchicalAllocator> planned_memory;
  Box<MemoryManager> memory_manager;
  Box<Result<Method>> method;

  std::vector<EValue> input_evalues;
  std::vector<EValue> output_evalues;
  bool initialized = false;
};

RunnerContext g_ctx;
bool g_runtime_init_done = false;
bool g_init_error_logged = false;

inline uint8_t rgb565_to_gray(uint16_t p) {
  const uint8_t r = static_cast<uint8_t>(((p >> 11) & 0x1FU) << 3);
  const uint8_t g = static_cast<uint8_t>(((p >> 5) & 0x3FU) << 2);
  const uint8_t b = static_cast<uint8_t>((p & 0x1FU) << 3);
  return static_cast<uint8_t>((30U * r + 59U * g + 11U * b) / 100U);
}

bool prepare_runtime(RunnerContext& ctx) {
  if (ctx.initialized) {
    return true;
  }

  if (!g_runtime_init_done) {
    executorch::runtime::runtime_init();
    g_runtime_init_done = true;
  }
  
  const void* program_data = model_pte;
  const size_t pte_size = sizeof(model_pte);

  ctx.loader.reset(program_data, pte_size);
  Result<Program> program_result = Program::load(&ctx.loader.value());
  if (!program_result.ok()) {
    LOG_ERR("Program loading failed: 0x%" PRIx32, (uint32_t)program_result.error());
    return false;
  }
  ctx.program.reset(std::move(program_result.get()));

  LOG_INF("Program loading OK!");

  const auto method_name_result = ctx.program->get_method_name(0);
  if (!method_name_result.ok()) {
    LOG_ERR("Program has no methods");
    return false;
  }
  ctx.method_name = *method_name_result;

  LOG_INF("Context method name: %s", ctx.method_name);

  Result<MethodMeta> method_meta = ctx.program->method_meta(ctx.method_name);
  if (!method_meta.ok()) {
    LOG_ERR("Failed to get method meta: 0x%" PRIx32, (uint32_t)method_meta.error());
    return false;
  }

  LOG_INF("Get method meta OK!");

  LOG_INF(
      "Setup Method allocator pool. Size: %lu bytes.",
      static_cast<unsigned long>(method_allocation_pool_size));

  // ctx.method_allocator->reset();

  ctx.method_allocator.reset(method_allocation_pool_size, method_allocation_pool);

  LOG_INF("Reset method allocator OK!");

  ctx.planned_spans.clear();
  const size_t num_memory_planned_buffers = method_meta->num_memory_planned_buffers();
  ctx.planned_spans.reserve(num_memory_planned_buffers);

  LOG_INF("Clear planned spans OK!");

  // for (size_t id = 0; id < num_memory_planned_buffers; ++id) {
  //   const size_t buffer_size =
  //       static_cast<size_t>(method_meta->memory_planned_buffer_size(id).get());
  //   uint8_t* buffer = reinterpret_cast<uint8_t*>(ctx.method_allocator->allocate(buffer_size, 16UL));
  //   if (buffer == nullptr) {
  //     LOG_ERR("Planned buffer alloc failed for id=%u size=%u", (uint32_t)id, (uint32_t)buffer_size);
  //     return false;
  //   }
  //   ctx.planned_spans.push_back({buffer, buffer_size});
  // }

  // Span<Span<uint8_t>> planned_memory_span;
  // if (!ctx.planned_spans.empty()) {
  //   planned_memory_span = Span<Span<uint8_t>>(ctx.planned_spans.data(), ctx.planned_spans.size());
  // }
  // ctx.planned_memory.reset(planned_memory_span);

  // ctx.temp_allocator.reset(temp_allocation_pool_size, temp_allocation_pool);
  // ctx.memory_manager.reset(
  //     &ctx.method_allocator.value(),
  //     &ctx.planned_memory.value(),
  //     &ctx.temp_allocator.value());

  // executorch::runtime::EventTracer* event_tracer_ptr = nullptr;
  // ctx.method.reset(ctx.program->load_method(
  //     ctx.method_name, &ctx.memory_manager.value(), event_tracer_ptr));

  // if (!ctx.method->ok()) {
  //   LOG_ERR("Method load failed: 0x%" PRIx32, (uint32_t)ctx.method->error());
  //   return false;
  // }

  // const MethodMeta loaded_meta = ctx.method.value()->method_meta();
  // ctx.input_evalues.resize(loaded_meta.num_inputs());
  // ctx.output_evalues.resize(ctx.method.value()->outputs_size());

  // LOG_INF(
  //     "AI runtime ready: method=%s, inputs=%u, outputs=%u",
  //     ctx.method_name,
  //     (uint32_t)ctx.input_evalues.size(),
  //     (uint32_t)ctx.output_evalues.size());

  // // Helpful sanity check because this integration is specifically for YOLO 244x244.
  // if (!ctx.input_evalues.empty()) {
  //   if (ctx.method.value()->get_inputs(ctx.input_evalues.data(), ctx.input_evalues.size()) == Error::Ok &&
  //       ctx.input_evalues[0].isTensor()) {
  //     const Tensor t = ctx.input_evalues[0].toTensor();
  //     LOG_INF("Input[0] nbytes=%u (expected YOLO gray=%u)", (uint32_t)t.nbytes(), (uint32_t)kYoloInputGrayBytes);
  //   }
  // }

  ctx.initialized = true;
  return true;
}

bool set_input_from_frame(RunnerContext& ctx, const uint8_t* frame, size_t frame_size) {
  Method& method = *ctx.method.value();
  const Error status = method.get_inputs(ctx.input_evalues.data(), ctx.input_evalues.size());
  if (status != Error::Ok) {
    LOG_ERR("get_inputs failed: 0x%" PRIx32, (uint32_t)status);
    return false;
  }

  bool copied_any_tensor = false;

  for (size_t i = 0; i < ctx.input_evalues.size(); ++i) {
    const MethodMeta method_meta = method.method_meta();
    auto tag = method_meta.input_tag(i);
    if (!tag.ok() || tag.get() != Tag::Tensor || !ctx.input_evalues[i].isTensor()) {
      continue;
    }

    auto tensor_meta = method_meta.input_tensor_meta(i);
    if (!tensor_meta.ok()) {
      LOG_ERR("input_tensor_meta failed for input %u", (uint32_t)i);
      return false;
    }

    Tensor tensor = ctx.input_evalues[i].toTensor();
    uint8_t* dst = tensor.mutable_data_ptr<uint8_t>();
    if (dst == nullptr) {
      LOG_ERR("Input %u has null data pointer", (uint32_t)i);
      return false;
    }

    const size_t tensor_size = tensor_meta->nbytes();
    copied_any_tensor = true;

    if (frame != nullptr && frame_size == tensor_size) {
      std::memcpy(dst, frame, tensor_size);
      continue;
    }

    if (frame != nullptr && tensor_size == kYoloInputGrayBytes && frame_size == (kYoloInputGrayBytes * 2U)) {
      const uint16_t* src565 = reinterpret_cast<const uint16_t*>(frame);
      for (size_t px = 0; px < kYoloInputGrayBytes; ++px) {
        dst[px] = rgb565_to_gray(src565[px]);
      }
      continue;
    }

    // Fallback: best-effort copy to keep execution alive even if frame format/size differs.
    const size_t copy_size = (frame != nullptr) ? std::min(frame_size, tensor_size) : 0;
    if (copy_size > 0) {
      std::memcpy(dst, frame, copy_size);
    }
    if (tensor_size > copy_size) {
      std::memset(dst + copy_size, 0, tensor_size - copy_size);
    }

    LOG_WRN(
        "Input %u tensor/frame size mismatch: tensor=%u frame=%u (used best-effort copy)",
        (uint32_t)i,
        (uint32_t)tensor_size,
        (uint32_t)frame_size);
  }

  return copied_any_tensor;
}

bool execute_once(RunnerContext& ctx) {
  StartMeasurements();
  const Error status = ctx.method.value()->execute();
  StopMeasurements(1);

  // Reuse the same temporary arena between frames.
  ctx.temp_allocator.reset(temp_allocation_pool_size, temp_allocation_pool);

  if (status != Error::Ok) {
    LOG_ERR("Inference execute failed: 0x%" PRIx32, (uint32_t)status);
    return false;
  }

  const Error out_status =
      ctx.method.value()->get_outputs(ctx.output_evalues.data(), ctx.output_evalues.size());
  if (out_status != Error::Ok) {
    LOG_ERR("get_outputs failed: 0x%" PRIx32, (uint32_t)out_status);
    return false;
  }

  return true;
}

} // namespace

static void task_ai_entry(void* arg1, void* arg2, void* arg3) {
  ARG_UNUSED(arg1);
  ARG_UNUSED(arg2);
  ARG_UNUSED(arg3);

  LOG_INF("Task ai entry");

  const struct zbus_channel* chan;
  while (1) {
    if (!zbus_sub_wait(&task_ai_sub, &chan, K_FOREVER)) {
      if (chan == &video_chan) {
        sys_msg_type_t msg;
        zbus_chan_read(&video_chan, &msg, K_NO_WAIT);
        if (msg == SYS_MSG_VIDEO_FRAME) {
          run_ai();
        }
      }
    }
  }
}

static void run_ai(void) {
  static bool busy = false;

  if (busy) {
    return;
  }
  busy = true;

  if (!prepare_runtime(g_ctx)) {
    if (!g_init_error_logged) {
      LOG_ERR("AI runtime init failed; skipping inference frames");
      g_init_error_logged = true;
    }
    busy = false;
    return;
  }

  const uintptr_t fb_base = platform_get_hdlcd_framebuffer_base();
  const int fb_size_int = platform_get_hdlcd_frame_size();
  const size_t fb_size = (fb_size_int > 0) ? static_cast<size_t>(fb_size_int) : 0U;
  const uint8_t* frame = reinterpret_cast<const uint8_t*>(fb_base);

  if (frame == nullptr || fb_size == 0U) {
    LOG_ERR("Invalid framebuffer for AI input: base=0x%08x size=%d", (uint32_t)fb_base, fb_size_int);
    busy = false;
    return;
  }

  if (!set_input_from_frame(g_ctx, frame, fb_size)) {
    LOG_ERR("Failed to set model inputs from framebuffer");
    busy = false;
    return;
  }

  if (execute_once(g_ctx)) {
    LOG_INF("AI inference executed");
  }

  busy = false;
}
