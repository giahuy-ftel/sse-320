#pragma once

#include <cstddef>
#include <executorch/runtime/core/evalue.h>

struct AIInputBufferView;

bool ai_usecase_prepare_generic_input_tensor(
    const AIInputBufferView& input,
    size_t input_index,
    executorch::aten::Tensor& tensor,
    size_t tensor_nbytes);
