#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// Computes row-major logical [..., m, k] * [..., k, n], broadcasting the
// leading dimensions. The returned tensor is contiguous F32 storage.
Result<Tensor> matmul(TensorView a, TensorView b,
                      std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
