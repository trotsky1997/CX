// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"

namespace cx::tensor {
struct DapoPolicyOptions {
    double low=0.2, high=0.28;
    std::size_t normalization_tokens=0;
};
struct DapoPolicyObjective {
    double loss, kl_sum, min_ratio, max_ratio;
    std::size_t active_tokens, clipped_tokens;
    Tensor dlogp;
};

// Selected response log probabilities are F32 [batch,time]. Each row has
// one advantage. The row-major mask contains one byte (0 or 1) per token.
// normalization_tokens supplies the full update's response count, allowing
// different microbatches to contribute the same mean objective. Zero uses
// the local active token count. KL is summed as ratio-1-log(ratio).
Result<DapoPolicyObjective> dapo_policy_objective(TensorView current,TensorView old,
    std::span<const double> row_advantages,std::span<const std::uint8_t> mask,
    DapoPolicyOptions options={});
} // namespace cx::tensor
