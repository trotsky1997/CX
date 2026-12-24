#include "cuda_activation.hpp"

#include <array>

extern "C" int cx_tensor_cuda_activation_raw(const void*, void*, std::size_t,
                                             int, int, char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_activate(TensorView input, CudaActivationOp operation,
                             int device, std::size_t max_bytes) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA activation expects F32"});
    switch (operation) {
    case CudaActivationOp::relu:
    case CudaActivationOp::sigmoid:
    case CudaActivationOp::tanh:
    case CudaActivationOp::silu:
    case CudaActivationOp::gelu:
        break;
    default:
        return std::unexpected(Error{ErrorCode::unsupported, "unknown CUDA activation"});
    }
    if (device < 0)
        return std::unexpected(Error{ErrorCode::device, "invalid CUDA device"});
    auto count = elements(input.shape());
    if (!count) return std::unexpected(count.error());
    auto packed = pack(input, max_bytes);
    if (!packed) return std::unexpected(packed.error());
    auto output = Tensor::allocate(DType::f32, input.shape(), max_bytes);
    if (!output) return output;
    std::array<char, 512> message{};
    if (cx_tensor_cuda_activation_raw(packed->view().storage.data(),
            output->view().storage.data(), *count, static_cast<int>(operation),
            device, message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
