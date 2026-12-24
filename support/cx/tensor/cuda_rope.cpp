#include "cuda_rope.hpp"

#include <array>
#include <cmath>
#include <limits>

extern "C" int cx_tensor_cuda_rope_raw(const void*, void*, std::size_t,
    std::size_t, std::size_t, std::size_t, std::size_t, double, int,
    char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_rope(TensorView input, std::size_t rotary_dimension,
                         std::size_t position_offset, double theta,
                         int device, std::size_t max_bytes) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA RoPE expects F32"});
    const auto shape = input.shape();
    if (shape.size() != 2 && shape.size() != 3)
        return std::unexpected(Error{ErrorCode::unsupported,
            "CUDA RoPE supports [sequence, features] or [batch, sequence, features]"});
    const std::size_t sequence = shape[shape.size() - 2];
    const std::size_t features = shape[shape.size() - 1];
    if (rotary_dimension % 2 != 0 || rotary_dimension > features)
        return std::unexpected(Error{ErrorCode::unsupported, "invalid rotary dimension"});
    if (!std::isfinite(theta) || theta <= 0.0)
        return std::unexpected(Error{ErrorCode::unsupported, "theta must be finite and positive"});
    if (sequence && position_offset > std::numeric_limits<std::size_t>::max() - (sequence - 1))
        return std::unexpected(Error{ErrorCode::unsupported, "RoPE position overflow"});
    if (device < 0)
        return std::unexpected(Error{ErrorCode::device, "invalid CUDA device"});
    auto count = elements(shape);
    if (!count) return std::unexpected(count.error());
    auto packed = pack(input, max_bytes);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, shape, max_bytes);
    if (!output) return output;
    std::array<char, 512> message{};
    if (cx_tensor_cuda_rope_raw(packed->view().storage.data(),
            output->view().storage.data(), *count, sequence, features,
            rotary_dimension, position_offset, theta, device,
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
