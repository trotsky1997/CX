#pragma once

#include "tensor.hpp"

#include <cstdint>

namespace cx::tensor {

// Convert IEEE-754 binary32 bit patterns to and from IEEE-754 binary16.
std::uint16_t float_to_half_bits(float value) noexcept;
float half_bits_to_float(std::uint16_t bits) noexcept;

// Convert IEEE-754 binary32 bit patterns to and from bfloat16.
std::uint16_t float_to_bfloat16_bits(float value) noexcept;
float bfloat16_bits_to_float(std::uint16_t bits) noexcept;

// Convert a tensor with dtype f32, f16, or bf16 to another of those dtypes.
// The result owns contiguous storage and retains the source's logical shape.
// Same-dtype requests preserve every stored bit; conversions to a different
// format retain the scalar converter's rounding and NaN behavior.
Result<Tensor> convert_float(TensorView source, DType target,
                             std::size_t max_bytes = default_max_bytes);

} // namespace cx::tensor
