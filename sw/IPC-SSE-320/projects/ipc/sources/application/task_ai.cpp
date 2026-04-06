#include "task_ai.h"
#include "app.h"

#include "arm_memory_allocator.h"
#include "arm_perf_monitor.h"
#include "hal_display.h"
#include "platform_drivers.h"
#include "model_pte.h"
#include "../models/mobilenet/labels.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>


#include <errno.h>
#include <executorch/extension/data_loader/buffer_data_loader.h>
#include <executorch/extension/runner_util/inputs.h>
#include <executorch/runtime/core/memory_allocator.h>
#include <executorch/runtime/executor/program.h>
#include <executorch/runtime/platform/log.h>
#include <executorch/runtime/platform/platform.h>
#include <executorch/runtime/platform/runtime.h>
#include <stdio.h>
#include <unistd.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include <algorithm>
#if __has_include(<cmsis_core.h>)
#include <cmsis_core.h>
#endif
#if __has_include(<m-profile/armv8m_pmu.h>)
#include <m-profile/armv8m_pmu.h>
#elif __has_include(<pmu_armv8.h>)
#include <pmu_armv8.h>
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


static void task_ai_entry(void* arg1, void* arg2, void* arg3) {
  ARG_UNUSED(arg1);
  ARG_UNUSED(arg2);
  ARG_UNUSED(arg3);

  LOG_INF("Task ai entry");

#if defined(PMU_CNTENSET_CCNTR_ENABLE_Msk) && defined(DCB_DEMCR_TRCENA_Msk)
  DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk; // Enable trace/PMU block
  ARM_PMU_Enable();
  ARM_PMU_CYCCNT_Reset();
  ARM_PMU_CNTR_Enable(PMU_CNTENSET_CCNTR_ENABLE_Msk);
#endif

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



/**
 * #############################################################
 *                          Executorch
 * #############################################################
 */
using executorch::aten::ScalarType;
using executorch::aten::Tensor;
using executorch::extension::BufferDataLoader;
using executorch::runtime::Error;
using executorch::runtime::EValue;
using executorch::runtime::HierarchicalAllocator;
using executorch::runtime::MemoryAllocator;
using executorch::runtime::MemoryManager;
using executorch::runtime::Method;
using executorch::runtime::MethodMeta;
using executorch::runtime::Program;
using executorch::runtime::Result;
using executorch::runtime::Span;
using executorch::runtime::Tag;
using executorch::runtime::TensorInfo;
#if defined(ET_EVENT_TRACER_ENABLED)
using executorch::etdump::BufferDataSink;
using executorch::etdump::ETDumpGen;
using executorch::etdump::ETDumpResult;
using executorch::runtime::EventTracerDebugLogLevel;
using torch::executor::etdump_result;
#endif

#if !defined(ET_INPUT_FLOAT_NORMALIZE_01)
#define ET_INPUT_FLOAT_NORMALIZE_01 1
#endif

#if !defined(ET_INPUT_FLOAT_IS_NCHW)
#define ET_INPUT_FLOAT_IS_NCHW 1
#endif

#if !defined(ET_INPUT_FLOAT_IMAGENET_NORM)
#define ET_INPUT_FLOAT_IMAGENET_NORM 1
#endif

#if !defined(ET_CLASS_LABEL_HOLD_MS)
#define ET_CLASS_LABEL_HOLD_MS 500000
#endif

/**
 * The method_allocation_pool should be large enough to fit the setup, input
 * used and other data used like the planned memory pool (e.g. memory-planned
 * buffers to use for mutable tensor data) In this example we run on a
 * Corstone-3xx FVP so we can use a lot of memory to be able to run and test
 * large models if you run on HW this should be lowered to fit into your
 * availible memory.
 */
#if !defined(ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE)
#define ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE (60 * 1024 * 1024)
#endif
const size_t method_allocation_pool_size =
    ET_ARM_BAREMETAL_METHOD_ALLOCATOR_POOL_SIZE;
unsigned char __attribute__((
    section("input_data_sec"),
    aligned(16))) method_allocation_pool[method_allocation_pool_size];

/**
 * The temp_allocation_pool is used for allocating temporary data during kernel
 * or delegate execution. This will be reset after each kernel or delegate call.
 * Currently a MemoryAllocator is used but a PlatformMemoryAllocator is probably
 * a better fit.
 *
 * The Corstone-300/Corstone-320 platforms have 2MB/4MB of SRAM respectively.
 * For Shared_Sram, ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE is
 * 2MB and the linker script places the .bss.tensor_arena symbol in the SRAM.
 * For Dedicated_Sram, the .bss.tensor_arena symbol is placed in the DDR in the
 * linker script. Hence, we allocate 128MB in DDR and 384KB in the SRAM
 * (.bss.ethosu_scratch is placed in the SRAM). The examples/arm/CMakeLists.txt
 * contains the logic for the sizes of
 * ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE and
 * ET_ARM_BAREMETAL_FAST_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE (Is for cortex A and DDR, so we dont mention)
 */
#if !defined(ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE)
#define ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE (10U * 1024U * 1024U)
#endif
const size_t temp_allocation_pool_size =
    ET_ARM_BAREMETAL_SCRATCH_TEMP_ALLOCATOR_POOL_SIZE;
unsigned char __attribute__((
    section("tensor_arena"),
    aligned(16))) temp_allocation_pool[temp_allocation_pool_size];

// Lightweight heapless container that constructs and stores a T in-place.
template <typename T>
class Box {
 public:
  Box() = default;

  ~Box() {
    if (has_value) {
      ptr()->~T();
    }
  }

  Box(const Box&) = delete;
  Box& operator=(const Box&) = delete;

  /// Destructs the already contained object if it's present and initialize a
  /// new contained object while forwarding its constructor arguments.
  template <typename... Args>
  void reset(Args&&... args) {
    if (has_value) {
      // Destroy the already contained object.
      reinterpret_cast<T*>(mem)->~T();
    }
    // Init the new object.
    new (mem) T(std::forward<Args>(args)...);
    has_value = true;
  }

  /// Returns a reference to the contained object.
  T& value() {
    return *ptr();
  }

  /// Returns a const reference to the contained object.
  const T& value() const {
    return *ptr();
  }

  T* operator->() {
    return ptr();
  }

  const T* operator->() const {
    return ptr();
  }

 private:
  alignas(T) uint8_t mem[sizeof(T)];
  bool has_value = false;

  T* ptr() {
    return reinterpret_cast<T*>(mem);
  }

  const T* ptr() const {
    return reinterpret_cast<const T*>(mem);
  }
};

Error prepare_input_tensors(
    Method &method,
    MemoryAllocator &allocator,
    const std::vector<std::pair<char *, size_t>> &input_buffers)
{
  MethodMeta method_meta = method.method_meta();
  size_t num_inputs = method_meta.num_inputs();
  size_t num_allocated = 0;

  EValue *input_evalues =
      static_cast<EValue *>(allocator.allocate(num_inputs * sizeof(EValue *)));
  ET_CHECK_OR_RETURN_ERROR(
      input_evalues != nullptr,
      MemoryAllocationFailed,
      "Could not allocate memory for input evalues.");

  Error err = method.get_inputs(input_evalues, num_inputs);
  ET_CHECK_OK_OR_RETURN_ERROR(err);

  for (size_t i = 0; i < num_inputs; i++)
  {
    auto tag = method_meta.input_tag(i);
    ET_CHECK_OK_OR_RETURN_ERROR(tag.error());

    if (tag.get() != Tag::Tensor)
    {
      ET_LOG(Debug, "Skipping non-tensor input %zu", i);
      continue;
    }
    Result<TensorInfo> tensor_meta = method_meta.input_tensor_meta(i);
    ET_CHECK_OK_OR_RETURN_ERROR(tensor_meta.error());

    err = Error::Ok;
    if (i < input_buffers.size())
    {
      auto [buffer, buffer_size] = input_buffers.at(i);
      if (!input_evalues[i].isTensor())
      {
        ET_LOG(
            Error,
            "Input[%zu] is not a Tensor (buffer size=%zu)",
            i,
            buffer_size);
        err = Error::InvalidArgument;
      }
      else {
        // Copy the data from the input buffer to the tensor.
        Tensor &tensor = input_evalues[i].toTensor();
        const size_t tensor_nbytes = tensor_meta->nbytes();

        if (buffer_size == tensor_nbytes) {
        std::memcpy(tensor.mutable_data_ptr<int8_t>(), buffer, buffer_size);
        } else if (
            tensor.scalar_type() == ScalarType::Char &&
            buffer_size == (tensor_nbytes * 2U)) {
          // Common camera/display path: BGR565 frame to 8-bit tensor.
          const uint16_t *src565 = reinterpret_cast<const uint16_t *>(buffer);
          int8_t *dst = tensor.mutable_data_ptr<int8_t>();
          for (size_t px = 0; px < tensor_nbytes; ++px) {
            const uint16_t p = src565[px];
            const uint8_t r = static_cast<uint8_t>(((p >> 11) & 0x1FU) << 3);
            const uint8_t g = static_cast<uint8_t>(((p >> 5) & 0x3FU) << 2);
            const uint8_t b = static_cast<uint8_t>((p & 0x1FU) << 3);
            const uint8_t gray =
                static_cast<uint8_t>((30U * r + 59U * g + 11U * b) / 100U);
            dst[px] = static_cast<int8_t>(gray);
          }
          ET_LOG(
              Info,
              "Input[%zu] converted BGR565 frame (%zu) -> gray tensor (%zu)",
              i,
              buffer_size,
              tensor_nbytes);
        } else if (
            tensor.scalar_type() == ScalarType::Char &&
            (buffer_size % 2U) == 0U &&
            ((buffer_size / 2U) * 3U) == tensor_nbytes) {
          // Common camera/display path: BGR565 frame to RGB888 tensor.
          const uint16_t *src565 = reinterpret_cast<const uint16_t *>(buffer);
          int8_t *dst = tensor.mutable_data_ptr<int8_t>();
          const size_t px_count = buffer_size / 2U;
          for (size_t px = 0; px < px_count; ++px) {
            const uint16_t p = src565[px];
            const uint8_t r = static_cast<uint8_t>(((p >> 11) & 0x1FU) << 3);
            const uint8_t g = static_cast<uint8_t>(((p >> 5) & 0x3FU) << 2);
            const uint8_t b = static_cast<uint8_t>((p & 0x1FU) << 3);
            const size_t out = px * 3U;
            dst[out + 0U] = static_cast<int8_t>(r);
            dst[out + 1U] = static_cast<int8_t>(g);
            dst[out + 2U] = static_cast<int8_t>(b);
          }
          ET_LOG(
              Info,
              "Input[%zu] converted BGR565 frame (%zu) -> RGB tensor (%zu)",
              i,
              buffer_size,
              tensor_nbytes);
        } else if (
            tensor.scalar_type() == ScalarType::Float &&
            (buffer_size % 2U) == 0U &&
            (((buffer_size / 2U) * 3U * sizeof(float)) == tensor_nbytes)) {
          // Common camera/display path: BGR565 frame to float RGB tensor.
          const uint16_t *src565 = reinterpret_cast<const uint16_t *>(buffer);
          float *dst = tensor.mutable_data_ptr<float>();
          const size_t px_count = buffer_size / 2U;

          for (size_t px = 0; px < px_count; ++px) {
            const uint16_t p = src565[px];
            const uint8_t r = static_cast<uint8_t>(((p >> 11) & 0x1FU) << 3);
            const uint8_t g = static_cast<uint8_t>(((p >> 5) & 0x3FU) << 2);
            const uint8_t b = static_cast<uint8_t>((p & 0x1FU) << 3);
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
            // torchvision ImageNet normalization: (x - mean) / std
            r_out = (r_out - 0.485f) / 0.229f;
            g_out = (g_out - 0.456f) / 0.224f;
            b_out = (b_out - 0.406f) / 0.225f;
#endif

#if ET_INPUT_FLOAT_IS_NCHW
            dst[0U * px_count + px] = r_out;
            dst[1U * px_count + px] = g_out;
            dst[2U * px_count + px] = b_out;
#else
            const size_t out = px * 3U;
            dst[out + 0U] = r_out;
            dst[out + 1U] = g_out;
            dst[out + 2U] = b_out;
#endif
          }
          ET_LOG(
              Info,
              "Input[%zu] converted BGR565 frame (%zu) -> float RGB tensor (%zu) [%s, %s, %s]",
              i,
              buffer_size,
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
        } else {
          ET_LOG(
              Error,
              "Input[%zu] size mismatch: buffer=%zu tensor=%zu",
              i,
              buffer_size,
              tensor_nbytes);
          err = Error::InvalidArgument;
        }
      }
    }

    // If there is no external buffer for this input, fill it with 1's.
    if (i >= input_buffers.size())
    {
      if (input_evalues[i].isTensor())
      {
        Tensor &tensor = input_evalues[i].toTensor();
        switch (tensor.scalar_type())
        {
        case ScalarType::Int:
          std::fill(
              tensor.mutable_data_ptr<int>(),
              tensor.mutable_data_ptr<int>() + tensor.numel(),
              1);
          break;
        case ScalarType::Float:
          std::fill(
              tensor.mutable_data_ptr<float>(),
              tensor.mutable_data_ptr<float>() + tensor.numel(),
              1.0);
          break;
        case ScalarType::Char:
          std::fill(
              tensor.mutable_data_ptr<int8_t>(),
              tensor.mutable_data_ptr<int8_t>() + tensor.numel(),
              1);
          break;
        }
      }
      else
      {
        printf("Input[%d]: Not Tensor\n", i);
      }
    }
  }

  return err;
}

/// Holds all state needed for setup and run phases
struct RunnerContext {
  RunnerContext() = default;
  RunnerContext(const RunnerContext& ctx) = delete;
  RunnerContext& operator=(const RunnerContext& ctx) = delete;

  const char* method_name = nullptr;
  size_t planned_buffer_memsize = 0;
  size_t method_loaded_memsize = 0;
  size_t executor_membase = 0;
  size_t program_data_len = 0;
  size_t input_memsize = 0;
  size_t pte_size = 0;
  bool bundle_io = false;
  Box<ArmMemoryAllocator> method_allocator;
  Box<ArmMemoryAllocator> temp_allocator;
  Box<Result<Method>> method;
#if defined(ET_EVENT_TRACER_ENABLED)
  Box<ETDumpGen> etdump_gen;
#if defined(ET_DUMP_INTERMEDIATE_OUTPUTS) || defined(ET_DUMP_OUTPUTS)
  void* debug_buffer;
#endif
#endif
};

void runner_init(
    RunnerContext& ctx,
    std::vector<std::pair<char*, size_t>> input_buffers,
    size_t pte_size) {
  // Find the offset to the embedded Program.
  const void* program_data = model_pte;
  ctx.program_data_len = pte_size;
  ctx.pte_size = pte_size;

  auto loader = BufferDataLoader(program_data, ctx.program_data_len);
  ET_LOG(Info, "PTE Model data loaded. Size: %lu bytes.", ctx.program_data_len);

  // Parse the program file. This is immutable, and can also be reused
  // between multiple execution invocations across multiple threads.
  Result<Program> program = Program::load(&loader);
  if (!program.ok()) {
    ET_LOG(
        Info,
        "Program loading failed @ 0x%p: 0x%" PRIx32,
        program_data,
        program.error());
  }

  ET_LOG(Info, "Model buffer loaded, has %lu methods", program->num_methods());

  {
    const auto method_name_result = program->get_method_name(0);
    ET_CHECK_MSG(method_name_result.ok(), "Program has no methods");
    ctx.method_name = *method_name_result;
  }
  ET_LOG(Info, "Running method %s", ctx.method_name);

  Result<MethodMeta> method_meta = program->method_meta(ctx.method_name);
  if (!method_meta.ok()) {
    ET_LOG(
        Info,
        "Failed to get method_meta for %s: 0x%x",
        ctx.method_name,
        (unsigned int)method_meta.error());
  }

  ET_LOG(
      Info,
      "Setup Method allocator pool. Size: %lu bytes.",
      method_allocation_pool_size);

  ctx.method_allocator.reset(
      method_allocation_pool_size, method_allocation_pool);

  std::vector<uint8_t*> planned_buffers; // Owns the memory
  std::vector<Span<uint8_t>> planned_spans; // Passed to the allocator
  size_t num_memory_planned_buffers = method_meta->num_memory_planned_buffers();

  size_t planned_buffer_membase = ctx.method_allocator->used_size();

  for (size_t id = 0; id < num_memory_planned_buffers; ++id) {
    size_t buffer_size =
        static_cast<size_t>(method_meta->memory_planned_buffer_size(id).get());
    ET_LOG(Info, "Setting up planned buffer %zu, size %zu.", id, buffer_size);

    /* Move to it's own allocator when MemoryPlanner is in place. */
    /* Ethos-U driver requires 16 bit alignment. */
    uint8_t* buffer = reinterpret_cast<uint8_t*>(
        ctx.method_allocator->allocate(buffer_size, 16UL));
    ET_CHECK_MSG(
        buffer != nullptr,
        "Could not allocate memory for memory planned buffer size %zu",
        buffer_size);
    planned_buffers.push_back(buffer);
    planned_spans.push_back({planned_buffers.back(), buffer_size});
  }

  ctx.planned_buffer_memsize =
      ctx.method_allocator->used_size() - planned_buffer_membase;

  HierarchicalAllocator planned_memory(
      {planned_spans.data(), planned_spans.size()});

  ctx.temp_allocator.reset(temp_allocation_pool_size, temp_allocation_pool);

  MemoryManager memory_manager(
      &ctx.method_allocator.value(),
      &planned_memory,
      &ctx.temp_allocator.value());

  size_t method_loaded_membase = ctx.method_allocator->used_size();

  executorch::runtime::EventTracer* event_tracer_ptr = nullptr;

#if defined(ET_EVENT_TRACER_ENABLED)
  ET_LOG(Info, "Setting up ETDump");
  ctx.etdump_gen.reset();
  event_tracer_ptr = &ctx.etdump_gen.value();

#if defined(ET_DUMP_INTERMEDIATE_OUTPUTS) || defined(ET_DUMP_OUTPUTS)
  // Alloc debug buffer and create if and only if we need to log intermediate
  // tensor outputs
  ctx.debug_buffer = ctx.method_allocator->allocate(ET_DEBUG_BUFFER_SIZE, 16);
  if (ctx.debug_buffer != nullptr) {
    Span<uint8_t> debug_buffer_span(
        (uint8_t*)ctx.debug_buffer, ET_DEBUG_BUFFER_SIZE);

    Result<bool> result =
        ctx.etdump_gen.value().set_debug_buffer(debug_buffer_span);

    if (result.ok()) {
      // Everything worked, we got the buffer setup, lets enable output logging
      // depending on the compile flag ET_DUMP_INTERMEDIATE_OUTPUTS e.g.
      // kIntermediateOutputs or kProgramOutputs
#if defined(ET_DUMP_INTERMEDIATE_OUTPUTS)
      ET_LOG(
          Info,
          "ETDump: Allocated intermediate output buffer size: %d at 0x%p",
          ET_DEBUG_BUFFER_SIZE,
          ctx.debug_buffer);
      ctx.etdump_gen.value().set_event_tracer_debug_level(
          EventTracerDebugLogLevel::kIntermediateOutputs);
#else // defined(ET_DUMP_INTERMEDIATE_OUTPUTS)
      ET_LOG(
          Info,
          "ETDump: Allocated output buffer size: %d at 0x%p",
          ET_DEBUG_BUFFER_SIZE,
          ctx.debug_buffer);
      ctx.etdump_gen.value().set_event_tracer_debug_level(
          EventTracerDebugLogLevel::kProgramOutputs);
#endif // defined(ET_DUMP_INTERMEDIATE_OUTPUTS)

    } else {
      // set_debug_buffer() failed
      // Here we would free ctx.debug_buffer if it was possible, but we can't as
      // the allocator don't support it.
      ctx.debug_buffer = nullptr;
      ET_LOG(
          Error,
          "ETDump: Could not set_debug_buffer() for output buffer size %zu error:0x%" PRIx32,
          ET_DEBUG_BUFFER_SIZE,
          result.error());
    }
  } else {
    // debug buffer allocation failed
    ET_LOG(
        Error,
        "ETDump: Could not allocate memory for output buffer size %zu",
        ET_DEBUG_BUFFER_SIZE);
  }
#endif // defined(ET_DUMP_INTERMEDIATE_OUTPUTS) || defined(ET_DUMP_OUTPUTS)
#endif // defined(ET_EVENT_TRACER_ENABLED)

  ctx.method.reset(
      program->load_method(ctx.method_name, &memory_manager, event_tracer_ptr));

  if (!ctx.method->ok()) {
    ET_LOG(
        Info,
        "Loading of method %s failed with status 0x%" PRIx32,
        ctx.method_name,
        ctx.method->error());
  }
  ctx.method_loaded_memsize =
      ctx.method_allocator->used_size() - method_loaded_membase;
  ET_LOG(Info, "Method '%s' loaded.", ctx.method_name);

  ET_LOG(Info, "Preparing inputs...");
  size_t input_membase = ctx.method_allocator->used_size();

  {
    Error status = ::prepare_input_tensors(
        *ctx.method.value(), ctx.method_allocator.value(), input_buffers);
    ET_CHECK_MSG(
        status == Error::Ok, "Failed to prepare inputs 0x%" PRIx32, status);
  }
#if defined(ET_LOG_DUMP_INPUT)
  {
    std::vector<EValue> inputs((*ctx.method.value())->inputs_size());
    ET_LOG(Info, "%zu inputs: ", inputs.size());
    Error status = ctx.method.value()->get_inputs(inputs.data(), inputs.size());
    ET_CHECK(status == Error::Ok);

    for (int i = 0; i < inputs.size(); ++i) {
      if (inputs[i].isTensor()) {
        Tensor tensor = inputs[i].toTensor();
        // The output might be collected and parsed so printf() is used instead
        // of ET_LOG() here
        for (int j = 0; j < tensor.numel(); ++j) {
          if (tensor.scalar_type() == ScalarType::Int) {
            printf(
                "Input[%d][%d]: (int) %d\n",
                i,
                j,
                tensor.const_data_ptr<int>()[j]);
          } else if (tensor.scalar_type() == ScalarType::Float) {
            printf(
                "Input[%d][%d]: (float) %f\n",
                i,
                j,
                tensor.const_data_ptr<float>()[j]);
          } else if (tensor.scalar_type() == ScalarType::Char) {
            printf(
                "Input[%d][%d]: (char) %d\n",
                i,
                j,
                tensor.const_data_ptr<int8_t>()[j]);
          } else if (tensor.scalar_type() == ScalarType::Bool) {
            printf(
                "Input[%d][%d]: (bool) %s (0x%x)\n",
                i,
                j,
                tensor.const_data_ptr<int8_t>()[j] ? "true" : "false",
                tensor.const_data_ptr<int8_t>()[j]);
          }
        }
      } else {
        printf("Input[%d]: Not Tensor\n", i);
      }
    }
  }
#endif
  ctx.input_memsize = ctx.method_allocator->used_size() - input_membase;
  ctx.executor_membase = ctx.method_allocator->used_size();

  ET_LOG(Info, "Input prepared.");
}

void log_mem_status(RunnerContext& ctx) {
  size_t executor_memsize =
      ctx.method_allocator->used_size() - ctx.executor_membase;

  ET_LOG(Info, "model_pte_program_size:     %lu bytes.", ctx.program_data_len);
  ET_LOG(Info, "model_pte_loaded_size:      %lu bytes.", ctx.pte_size);

  if (ctx.method_allocator->size() != 0) {
    size_t method_allocator_used = ctx.method_allocator->used_size();
    ET_LOG(
        Info,
        "method_allocator_used:     %zu / %zu  free: %zu ( used: %zu %% ) ",
        method_allocator_used,
        ctx.method_allocator->size(),
        ctx.method_allocator->free_size(),
        100 * method_allocator_used / ctx.method_allocator->size());
    ET_LOG(
        Info,
        "method_allocator_planned:  %zu bytes",
        ctx.planned_buffer_memsize);
    ET_LOG(
        Info,
        "method_allocator_loaded:   %zu bytes",
        ctx.method_loaded_memsize);
    ET_LOG(Info, "method_allocator_input:    %zu bytes", ctx.input_memsize);
    ET_LOG(Info, "method_allocator_executor: %zu bytes", executor_memsize);
  }
  if (ctx.temp_allocator->size() > 0) {
    ET_LOG(Info, "temp_allocator:            %zu", ctx.temp_allocator->size());
  }
#if defined(ET_EVENT_TRACER_ENABLED)
#if defined(ET_DUMP_INTERMEDIATE_OUTPUTS) || defined(ET_DUMP_OUTPUTS)
  if (ctx.debug_buffer != nullptr) {
    size_t outputdump_len = ctx.etdump_gen->get_data_sink()->get_used_bytes();
    ET_LOG(
        Info,
        "ETDump_outputs_buffer:     %zu / %zu free: %zu ( used: %zu %% ) ",
        outputdump_len,
        ET_DEBUG_BUFFER_SIZE,
        ET_DEBUG_BUFFER_SIZE - outputdump_len,
        100 * outputdump_len / ET_DEBUG_BUFFER_SIZE);
  }
#endif
#endif
}

void print_outputs(RunnerContext& ctx) {
  std::vector<EValue> outputs(ctx.method.value()->outputs_size());
  ET_LOG(Info, "%zu outputs: ", outputs.size());
  Error status =
      ctx.method.value()->get_outputs(outputs.data(), outputs.size());
  ET_CHECK(status == Error::Ok);

  // Print the outputs.
  for (int i = 0; i < outputs.size(); ++i) {
    if (outputs[i].isTensor()) {
      Tensor tensor = outputs[i].toTensor();

#if defined(ET_LOG_DUMP_OUTPUT)
      // The output might be collected and parsed so printf() is used instead
      // of ET_LOG() here
      for (int j = 0; j < tensor.numel(); ++j) {
        if (tensor.scalar_type() == ScalarType::Int) {
          printf(
              "Output[%d][%d]: (int) %d\n",
              i,
              j,
              tensor.const_data_ptr<int>()[j]);
        } else if (tensor.scalar_type() == ScalarType::Float) {
          printf(
              "Output[%d][%d]: (float) %f\n",
              i,
              j,
              tensor.const_data_ptr<float>()[j]);
        } else if (tensor.scalar_type() == ScalarType::Char) {
          printf(
              "Output[%d][%d]: (char) %d\n",
              i,
              j,
              tensor.const_data_ptr<int8_t>()[j]);
        } else if (tensor.scalar_type() == ScalarType::Bool) {
          printf(
              "Output[%d][%d]: (bool) %s (0x%x)\n",
              i,
              j,
              tensor.const_data_ptr<int8_t>()[j] ? "true " : "false",
              tensor.const_data_ptr<int8_t>()[j]);
        }
      }
#endif

    } else {
      printf("Output[%d]: Not Tensor\n", i);
    }
  }
}

bool verify_result(RunnerContext& ctx, const void* model_pte) {
  bool model_ok = false;
  (void)ctx;
  (void)model_pte;
  // No checking done, assume true
  model_ok = true;
  return model_ok;
}

struct ClassificationResult {
  size_t class_idx;
  float class_score;
  bool valid;
};

struct TopClass {
  size_t class_idx;
  float score;
};

#if defined(ET_CLASS_OUTPUT_SCALE)
static constexpr float kClassOutputScale = ET_CLASS_OUTPUT_SCALE;
#else
// Default int8 -> [0..1] mapping: (q - (-128)) * (1/255)
static constexpr float kClassOutputScale = (1.0f / 255.0f);
#endif

#if defined(ET_CLASS_OUTPUT_ZP)
static constexpr int32_t kClassOutputZeroPoint = ET_CLASS_OUTPUT_ZP;
#else
static constexpr int32_t kClassOutputZeroPoint = -128;
#endif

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

static bool select_largest_output_tensor(
    const std::vector<EValue>& outputs,
    size_t& out_index) {
  bool found = false;
  size_t best_numel = 0U;
  for (size_t i = 0; i < outputs.size(); ++i) {
    if (!outputs[i].isTensor()) {
      continue;
    }
    const Tensor t = outputs[i].toTensor();
    if (!found || t.numel() > best_numel) {
      out_index = i;
      best_numel = t.numel();
      found = true;
    }
  }
  return found && (best_numel > 0U);
}

static ClassificationResult postprocess_classification(
    const std::vector<EValue>& outputs) {
  ClassificationResult best = {
      .class_idx = 0U,
      .class_score = 0.0f,
      .valid = false};
  if (outputs.empty()) {
    return best;
  }

  size_t cls_tensor_index = 0U;
  if (!select_largest_output_tensor(outputs, cls_tensor_index)) {
    ET_LOG(Info, "No tensor output found for classification postprocess");
    return best;
  }
  const Tensor cls_tensor = outputs[cls_tensor_index].toTensor();

  static bool s_logged_qparams = false;
  if (!s_logged_qparams) {
    s_logged_qparams = true;
    if (cls_tensor.scalar_type() == ScalarType::Char) {
      ET_LOG(
          Info,
          "Classification output int8 qparams: scale=%.6f zp=%d",
          kClassOutputScale,
          static_cast<int>(kClassOutputZeroPoint));
    } else if (cls_tensor.scalar_type() == ScalarType::Float) {
      ET_LOG(Info, "Classification output type: float (no dequantization)");
    } else if (cls_tensor.scalar_type() == ScalarType::Int) {
      ET_LOG(Info, "Classification output type: int");
    } else {
      ET_LOG(Info, "Classification output type: %d", (int)cls_tensor.scalar_type());
    }
  }

  const size_t n = cls_tensor.numel();
  float best_score = -1.0e38f;
  size_t best_idx = 0U;
  for (size_t i = 0; i < n; ++i) {
    const float score = tensor_value_at_dequant(
        cls_tensor,
        i,
        kClassOutputScale,
        kClassOutputZeroPoint);
    if (score > best_score) {
      best_score = score;
      best_idx = i;
    }
  }

  best.class_idx = best_idx;
  best.class_score = best_score;
  best.valid = true;
  return best;
}

static void log_topk_classes(const std::vector<EValue>& outputs, size_t k) {
  if (outputs.empty() || k == 0U) {
    return;
  }

  size_t cls_tensor_index = 0U;
  if (!select_largest_output_tensor(outputs, cls_tensor_index)) {
    return;
  }
  const Tensor cls_tensor = outputs[cls_tensor_index].toTensor();

  std::vector<TopClass> topk;
  topk.reserve(k);
  for (size_t i = 0; i < cls_tensor.numel(); ++i) {
    const float score = tensor_value_at_dequant(
        cls_tensor,
        i,
        kClassOutputScale,
        kClassOutputZeroPoint);
    if (topk.size() < k) {
      topk.push_back({i, score});
      std::sort(topk.begin(), topk.end(), [](const TopClass& a, const TopClass& b) {
        return a.score > b.score;
      });
      continue;
    }
    if (score > topk.back().score) {
      topk.back() = {i, score};
      std::sort(topk.begin(), topk.end(), [](const TopClass& a, const TopClass& b) {
        return a.score > b.score;
      });
    }
  }

  for (size_t i = 0; i < topk.size(); ++i) {
    const TopClass& c = topk[i];
    ET_LOG(
        Info,
        "Top-%zu: idx=%zu score=%.5f label=%s",
        i + 1U,
        c.class_idx,
        c.score,
        mobilenet_v2_label_or_unknown(c.class_idx));
  }
}

static ClassificationResult postprocess_person_detection(const std::vector<EValue>& outputs) {
  return postprocess_classification(outputs);
}

bool run_model(RunnerContext& ctx, const void* model_pte) {
  Error status;
  ET_LOG(Info, "Starting running inferences...");

  StartMeasurements();

  // Run the model.
  status = ctx.method.value()->execute();
  if (status != Error::Ok) {
    return false;
  }
  // Reset the temporary allocator holding the scratch buffer between
  // inferences. We want to reuse the temp_allocator between inferences of the
  // same Ethos-U custom delegate, not allocate memory with every new
  // inference.
  ctx.temp_allocator.reset(temp_allocation_pool_size, temp_allocation_pool);

  StopMeasurements(1);

  ET_CHECK_MSG(
      status == Error::Ok,
      "Execution of method %s failed with status 0x%" PRIx32,
      ctx.method_name,
      status);

  ET_LOG(Info, "Inferences finished");
  print_outputs(ctx);
  {
    std::vector<EValue> outputs(ctx.method.value()->outputs_size());
    Error out_status = ctx.method.value()->get_outputs(outputs.data(), outputs.size());
    ET_CHECK(out_status == Error::Ok);
    const ClassificationResult det = postprocess_person_detection(outputs);
    if (det.valid) {
      const char* label = mobilenet_v2_label_or_unknown(det.class_idx);
      char overlay_text[96];
      snprintf(
          overlay_text,
          sizeof(overlay_text),
          "Top1: %s (%.2f)",
          label,
          det.class_score);

      ET_LOG(
          Info,
          "Top-1 class: idx=%zu score=%.5f label=%s",
          det.class_idx,
          det.class_score,
          label);
      log_topk_classes(outputs, 5U);

      // Draw a simple text banner on the frame for immediate visual feedback.
      // Coordinates and size are conservative for 224x224 default output.
      const uint32_t banner_x = 2U;
      const uint32_t banner_y = 2U;
      const uint32_t banner_w = 220U;
      const uint32_t banner_h = 20U;
      (void)hal_display_show_box(
          banner_x,
          banner_y,
          banner_w,
          banner_h,
          HAL_DISPLAY_COLOR_BLACK,
          1U,
          true);
      (void)hal_display_set_text_color(HAL_DISPLAY_COLOR_YELLOW);
      (void)hal_display_show_text(
          overlay_text,
          strnlen(overlay_text, sizeof(overlay_text)),
          banner_x + 2U,
          banner_y + 2U,
          true);

#if (ET_CLASS_LABEL_HOLD_MS > 0)
      // Keep the overlay visible briefly before the next frame refresh.
      k_msleep(ET_CLASS_LABEL_HOLD_MS);
#endif
    } else {
      ET_LOG(Info, "No valid classification output");
    }
  }
  bool model_ok = verify_result(ctx, model_pte);
  ET_LOG(Info, "Model run: %d", model_ok);
  return model_ok;
}

static void run_ai(void) {
  executorch::runtime::runtime_init();
  std::vector<std::pair<char*, size_t>> input_buffers;
  uint8_t *frame_buf = reinterpret_cast<uint8_t *>(platform_get_hdlcd_framebuffer_base());
  const int frame_size = platform_get_hdlcd_frame_size();
  if ((frame_buf != nullptr) && (frame_size > 0)) {
    input_buffers.push_back(std::make_pair(reinterpret_cast<char *>(frame_buf), (size_t)frame_size));
    ET_LOG(Info, "Using HDLCD frame buffer as model input: %p (%d bytes)", frame_buf, frame_size);
  } else {
    ET_LOG(Info, "HDLCD frame buffer unavailable, fallback to synthetic input");
  }

  size_t pte_size = sizeof(model_pte);

  RunnerContext ctx;

  ET_LOG(
      Info,
      "PTE @ %p [----%c%c%c%c]",
      model_pte,
      model_pte[4],
      model_pte[5],
      model_pte[6],
      model_pte[7]);

  runner_init(ctx, input_buffers, pte_size);
  bool model_ok = run_model(ctx, model_pte);
  ET_LOG(Info, "Model run: %d", model_ok);

  log_mem_status(ctx);

  ET_CHECK_MSG(model_ok == true, "Problem running model");

  ET_LOG(Info, "Program complete, exiting.");

  sys_msg_type_t msg = SYS_MSG_AI_RESULT;
  zbus_chan_pub(&video_chan, &msg, K_FOREVER);
}
