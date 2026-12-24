// SPDX-License-Identifier: Apache-2.0
#include "cuda_resize2d.hpp"

#include <array>
#include <cstddef>

extern "C" int cx_tensor_cuda_resize2d_raw(
    const void* input, void* output,
    std::size_t batches, std::size_t channels,
    std::size_t input_h, std::size_t input_w,
    std::size_t output_h, std::size_t output_w,
    bool align_corners, bool bilinear,
    char* message, std::size_t capacity);

namespace cx::tensor {

Result<Tensor> cuda_resize2d(TensorView input, const Resize2dOptions& options,
                             Resize2dMethod method) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA resize2d expects F32"});
    if (method != Resize2dMethod::nearest && method != Resize2dMethod::bilinear)
        return std::unexpected(Error{ErrorCode::unsupported, "unknown CUDA resize2d method"});
    if (options.coordinates != Resize2dCoordinates::align_corners &&
        options.coordinates != Resize2dCoordinates::half_pixel)
        return std::unexpected(Error{ErrorCode::unsupported, "unknown resize2d coordinate mode"});

    auto output_shape = resize2d_shape(input.shape(), options);
    if (!output_shape) return std::unexpected(output_shape.error());
    auto packed = pack(input);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, *output_shape);
    if (!output) return std::unexpected(output.error());

    const auto& shape = input.shape();
    if (elements(*output_shape).value_or(0) == 0) return output;
    std::array<char, 512> message{};
    if (cx_tensor_cuda_resize2d_raw(
            packed->view().storage.data(), output->view().storage.data(),
            shape[0], shape[1], shape[2], shape[3], options.output_h, options.output_w,
            options.coordinates == Resize2dCoordinates::align_corners,
            method == Resize2dMethod::bilinear, message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

Result<Tensor> cuda_resize2d_nearest(TensorView input, const Resize2dOptions& options) {
    return cuda_resize2d(input, options, Resize2dMethod::nearest);
}

Result<Tensor> cuda_resize2d_bilinear(TensorView input, const Resize2dOptions& options) {
    return cuda_resize2d(input, options, Resize2dMethod::bilinear);
}

} // namespace cx::tensor
