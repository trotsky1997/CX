#pragma once

#include "tensor.hpp"

namespace cx::tensor {

enum class BinaryOp { add, sub, mul, div, minimum, maximum };
enum class UnaryOp { neg, relu, exp, log, sqrt, abs, log1p, expm1 };

// IEEE-754 arithmetic is preserved: division by zero and invalid operations
// produce the platform's IEEE infinities/NaNs, and NaNs propagate through
// arithmetic and the minimum/maximum operations. Shape and dtype errors are
// returned; operands are never silently reshaped or substituted.
Result<Tensor> binary(BinaryOp op, TensorView lhs, TensorView rhs);
Result<Tensor> unary(UnaryOp op, TensorView input);
// Shape-preserving F32 clamp with finite ordered bounds and NaN propagation.
Result<Tensor> clamp(TensorView input, float minimum, float maximum);
Result<Tensor> full(Shape shape, float value);
Result<Tensor> scale(TensorView input, float factor);

} // namespace cx::tensor
