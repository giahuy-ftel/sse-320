#pragma once

#include <cstddef>
#include <vector>
#include <executorch/runtime/core/evalue.h>

struct AIInputBufferView {
  const char* data;
  size_t size;
};

bool ai_usecase_prepare_input_tensor(
    const AIInputBufferView& input,
    size_t input_index,
    executorch::aten::Tensor& tensor,
    size_t tensor_nbytes);

void ai_usecase_process_outputs(
    const std::vector<executorch::runtime::EValue>& outputs);
