#pragma once

#include "tensor.hpp"

namespace cx::tensor {

struct SamplingOptions {
    double temperature = 1.0; // Zero selects greedy argmax, retaining the lowest ID on ties.
    std::size_t top_k = 0; // Zero keeps all logits.
    double top_p = 1.0;    // Must be in (0, 1]; 1 disables nucleus filtering.
};

struct Sample {
    std::size_t id;
    double probability; // Probability after temperature, top-k, and top-p.
};

// Samples a rank-1 F32 logits tensor using the supplied u in [0, 1].
// At u=1 select the final positive-weight token in the filtered order.
// Ties retain ascending token id. NaN logits and an all-negative-infinity
// input are invalid_data; positive infinities share probability equally.
Result<Sample> sample(TensorView logits, double u,
                      SamplingOptions options = {});

} // namespace cx::tensor
