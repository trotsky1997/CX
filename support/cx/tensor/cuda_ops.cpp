#include "cuda_ops.hpp"

#include <array>

extern "C" int cx_tensor_cuda_binary_raw(const void*, const void*, void*, std::size_t,
                                           bool, bool, char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_binary(TensorView lhs, TensorView rhs, CudaBinaryOp operation) {
    if (lhs.dtype() != DType::f32 || rhs.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA binary operation expects F32"});
    auto count = elements(lhs.shape()), right_count = elements(rhs.shape());
    if (!count) return std::unexpected(count.error());
    if (!right_count) return std::unexpected(right_count.error());
    const bool scalar_rhs = *right_count == 1;
    if (!scalar_rhs && rhs.shape() != lhs.shape())
        return std::unexpected(Error{ErrorCode::incompatible_shape, "CUDA operands have incompatible shapes"});
    if (operation != CudaBinaryOp::add && operation != CudaBinaryOp::mul)
        return std::unexpected(Error{ErrorCode::unsupported, "unknown CUDA binary operation"});

    auto left = pack(lhs);
    if (!left) return std::unexpected(left.error());
    auto right = pack(rhs);
    if (!right) return std::unexpected(right.error());
    auto output = Tensor::allocate(DType::f32, lhs.shape());
    if (!output || !*count) return output;
    std::array<char, 512> message{};
    if (cx_tensor_cuda_binary_raw(left->view().storage.data(), right->view().storage.data(),
         output->view().storage.data(), *count, scalar_rhs, operation == CudaBinaryOp::mul,
         message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
