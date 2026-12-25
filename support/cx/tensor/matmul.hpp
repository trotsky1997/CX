#pragma once

#include "tensor.hpp"
#include <cstddef>

namespace cx::tensor {

// Computes row-major logical [..., m, k] * [..., k, n], broadcasting the
// leading dimensions. Finite dot products use compensated double summation,
// then narrow to the owning contiguous F32 result. IEEE nonfinite products
// retain the ordinary sequential sum behavior.
Result<Tensor> matmul(TensorView a, TensorView b,
                      std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
