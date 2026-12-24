#pragma once
#include "loss.hpp"
namespace cx::tensor {
Result<Tensor> cross_entropy_backward(TensorView logits,std::span<const std::size_t> labels,
    float upstream=1.0f,CrossEntropyOptions={});
}
