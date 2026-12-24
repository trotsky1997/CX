#include "cuda_matmul.hpp"

#include <array>
#include <limits>

extern "C" int cx_tensor_cuda_matmul_raw(const void*, const void*, void*,
    std::size_t, std::size_t, std::size_t, char*, std::size_t);

namespace cx::tensor {

Result<Tensor> cuda_matmul(TensorView lhs, TensorView rhs, std::size_t max_bytes) {
    if (lhs.dtype() != DType::f32 || rhs.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA matmul expects F32 inputs"});
    if (lhs.shape().size() != 2 || rhs.shape().size() != 2)
        return std::unexpected(Error{ErrorCode::invalid_shape, "CUDA matmul expects rank-2 inputs"});

    const auto m = lhs.shape()[0];
    const auto k = lhs.shape()[1];
    if (rhs.shape()[0] != k)
        return std::unexpected(Error{ErrorCode::incompatible_shape, "CUDA matmul inner dimensions do not match"});
    const auto n = rhs.shape()[1];
    if (m && n > std::numeric_limits<std::size_t>::max() / m)
        return std::unexpected(Error{ErrorCode::overflow, "CUDA matmul output size overflows"});

    auto output = Tensor::allocate(DType::f32, Shape{m, n}, max_bytes);
    if (!output) return std::unexpected(output.error());
    if (!m || !n) return output;
    if (!k) {
        auto view = output->view();
        std::fill(view.storage.begin(), view.storage.end(), std::byte{0});
        return output;
    }

    auto packed_lhs = pack(lhs, max_bytes);
    if (!packed_lhs) return std::unexpected(packed_lhs.error());
    auto packed_rhs = pack(rhs, max_bytes);
    if (!packed_rhs) return std::unexpected(packed_rhs.error());

    std::array<char, 512> message{};
    auto result = output->view();
    if (cx_tensor_cuda_matmul_raw(packed_lhs->view().storage.data(),
            packed_rhs->view().storage.data(), result.storage.data(), m, k, n,
            message.data(), message.size()))
        return std::unexpected(Error{ErrorCode::device, message.data()});
    return output;
}

} // namespace cx::tensor
