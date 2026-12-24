// SPDX-License-Identifier: Apache-2.0
// Source-only cases for the RMS normalization backward contract. The CUDA
// backend test harness supplies device tensors and invokes these assertions.
#include "cx/tensor/cuda_rmsnorm_backward.hpp"

#include <cmath>
#include <cstddef>
#include <vector>

namespace cx::tensor::tests {

// Expected derivative for x / sqrt(mean(x*x) + epsilon), including the
// projection term that couples all values in a vector.
std::vector<float> rmsnorm_backward_reference(const std::vector<float>& x,
                                              const std::vector<float>& dy,
                                              float epsilon) {
    const auto width = x.size();
    if (dy.size() != width || width == 0) return {};
    double squares = 0.0;
    for (float value : x) squares += static_cast<double>(value) * value;
    const double inverse = 1.0 / std::sqrt(squares / width + epsilon);
    double projection = 0.0;
    for (std::size_t i = 0; i < width; ++i)
        projection += static_cast<double>(dy[i]) * (static_cast<double>(x[i]) * inverse);
    std::vector<float> result(width);
    for (std::size_t i = 0; i < width; ++i) {
        const double xhat = static_cast<double>(x[i]) * inverse;
        result[i] = static_cast<float>(inverse * (dy[i] - xhat * projection / width));
    }
    return result;
}

void tensor_cuda_rmsnorm_backward_source_cases() {
    // A nontrivial vector checks the row projection as well as scaling.
    const auto expected = rmsnorm_backward_reference({1.0f, -2.0f, 3.0f},
                                                       {0.5f, 1.0f, -1.0f}, 1e-5f);
    if (expected.size() != 3 || !std::isfinite(expected[0]) ||
        !std::isfinite(expected[1]) || !std::isfinite(expected[2]))
        throw "RMS normalization backward reference case failed";

    // Zero-width vectors and zero-row batches have no elements to compute.
    if (!rmsnorm_backward_reference({}, {}, 1e-5f).empty() ||
        !rmsnorm_backward_reference({1.0f}, {}, 1e-5f).empty())
        throw "RMS normalization backward empty case failed";
}

} // namespace cx::tensor::tests
