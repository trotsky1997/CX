#pragma once

#include "tensor.hpp"
#include <optional>
#include <span>

namespace cx::tensor {

enum class EmptyLossPolicy { error, zero };
enum class NonfiniteLogitsPolicy { error };

struct CrossEntropyOptions {
    std::optional<std::size_t> ignored_id;
    EmptyLossPolicy empty_policy = EmptyLossPolicy::error;
    NonfiniteLogitsPolicy nonfinite_policy = NonfiniteLogitsPolicy::error;
};

struct LossResult {
    float value;
    Tensor gradient;
};

// Mean negative log likelihood over non-ignored rows. Ignored rows have zero
// gradient. Nonfinite logits are rejected; no partial result is returned.
Result<LossResult> cross_entropy(TensorView logits,
                                 std::span<const std::size_t> labels,
                                 CrossEntropyOptions options = {});

// Mean squared error over all elements. Empty tensors and non-finite input
// values are rejected; the gradient is with respect to prediction.
Result<LossResult> mean_squared_error(TensorView prediction, TensorView target);

} // namespace cx::tensor
