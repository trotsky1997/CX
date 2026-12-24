// SPDX-License-Identifier: Apache-2.0
#include "cuda_dropout.hpp"

#include <array>
#include <cmath>
#include <stop_token>

extern "C" int cx_tensor_cuda_dropout_raw(const void*, void*, unsigned char*,
        std::size_t, float, std::uint32_t, int, int, char*, std::size_t);
extern "C" int cx_tensor_cuda_dropout_backward_raw(const void*, const unsigned char*,
        void*, std::size_t, float, int, char*, std::size_t);

namespace cx::tensor {
namespace {
Result<void> validate_rate(float rate) {
    if (!std::isfinite(rate) || rate < 0.0f || rate >= 1.0f)
        return std::unexpected(Error{ErrorCode::bounds, "dropout rate must be finite and in [0, 1)"});
    return {};
}
}

Result<DropoutResult> cuda_dropout(TensorView input, float rate,
        std::uint32_t seed, bool training, int device, DropoutOptions options) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA dropout expects F32"});
    auto valid_rate = validate_rate(rate);
    if (!valid_rate) return std::unexpected(valid_rate.error());
    if (device < 0)
        return std::unexpected(Error{ErrorCode::device, "invalid CUDA device"});
    if (options.stop.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "CUDA dropout cancelled"});
    auto count = elements(input.shape());
    if (!count) return std::unexpected(count.error());
    auto packed = pack(input, options.max_bytes);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, input.shape(), options.max_bytes);
    if (!output) return std::unexpected(output.error());
    auto mask = Tensor::allocate(DType::u8, input.shape(), options.max_bytes);
    if (!mask) return std::unexpected(mask.error());
    std::array<char, 512> message{};
    if (cx_tensor_cuda_dropout_raw(packed->view().storage.data(),
            output->view().storage.data(),
            reinterpret_cast<unsigned char*>(mask->view().storage.data()), *count,
            rate, seed, training ? 1 : 0, device, message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return DropoutResult{std::move(*output), std::move(*mask)};
}

Result<Tensor> cuda_dropout_backward(TensorView gradient, TensorView mask,
        float rate, int device, DropoutOptions options) {
    if (gradient.dtype() != DType::f32 || mask.dtype() != DType::u8)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA dropout backward expects F32 gradient and U8 mask"});
    auto valid_rate = validate_rate(rate);
    if (!valid_rate) return std::unexpected(valid_rate.error());
    if (gradient.shape() != mask.shape())
        return std::unexpected(Error{ErrorCode::invalid_shape, "dropout gradient and mask shapes differ"});
    if (device < 0)
        return std::unexpected(Error{ErrorCode::device, "invalid CUDA device"});
    if (options.stop.stop_requested())
        return std::unexpected(Error{ErrorCode::cancelled, "CUDA dropout backward cancelled"});
    auto count = elements(gradient.shape());
    if (!count) return std::unexpected(count.error());
    auto packed_gradient = pack(gradient, options.max_bytes);
    if (!packed_gradient) return std::unexpected(packed_gradient.error());
    auto packed_mask = pack(mask, options.max_bytes);
    if (!packed_mask) return std::unexpected(packed_mask.error());
    auto output = Tensor::allocate(DType::f32, gradient.shape(), options.max_bytes);
    if (!output) return std::unexpected(output.error());
    std::array<char, 512> message{};
    if (cx_tensor_cuda_dropout_backward_raw(packed_gradient->view().storage.data(),
            reinterpret_cast<const unsigned char*>(packed_mask->view().storage.data()),
            output->view().storage.data(), *count, rate, device,
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
