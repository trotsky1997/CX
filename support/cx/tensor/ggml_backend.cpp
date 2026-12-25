#include "ggml_backend.hpp"
#include "cpu_detail.hpp"

#include <ggml.h>
#include <ggml-cpu.h>

#include <array>
#include <cstring>
#include <limits>
#include <memory>

namespace cx::tensor {
namespace {
struct ContextDeleter {
    void operator()(ggml_context* context) const noexcept {
        if (context) ggml_free(context);
    }
};

std::unexpected<Error> error(ErrorCode code, std::string message) {
    return std::unexpected(Error{code, std::move(message)});
}
} // namespace

Result<Tensor> ggml_matmul(TensorView a, TensorView b, int threads, std::size_t max_bytes) {
    if (a.dtype() != DType::f32 || b.dtype() != DType::f32)
        return error(ErrorCode::dtype, "ggml matrix multiplication expects F32");
    if (a.shape().size() != 2 || b.shape().size() != 2 || a.shape()[1] != b.shape()[0])
        return error(ErrorCode::incompatible_shape, "ggml expects A[m,k] and B[k,n]");
    if (threads < 1 || threads > 256)
        return error(ErrorCode::invalid_data, "invalid ggml thread count");
    if (auto s = detail::view_status(a); !s) return std::unexpected(s.error());
    if (auto s = detail::view_status(b); !s) return std::unexpected(s.error());
    const auto m = a.shape()[0], k = a.shape()[1], n = b.shape()[1];
    auto a_count = elements(a.shape()), b_count = elements(b.shape());
    auto out_count = elements(Shape{m, n});
    if (!a_count) return std::unexpected(a_count.error());
    if (!b_count) return std::unexpected(b_count.error());
    if (!out_count) return std::unexpected(out_count.error());

    if (m == 0 || n == 0 || k == 0)
        return Tensor::allocate(DType::f32, {m, n}, max_bytes);
    // Account for each context tensor, graph metadata and the owning CX result.
    const auto overhead = ggml_graph_overhead() + 3 * ggml_tensor_overhead() + 4096;
    std::size_t remaining = max_bytes;
    auto reserve = [&](std::size_t bytes) {
        if (bytes > remaining) return false;
        remaining -= bytes;
        return true;
    };
    auto reserve_floats = [&](std::size_t count) {
        return count <= remaining / sizeof(float) && reserve(count * sizeof(float));
    };
    if (!reserve(overhead) || !reserve_floats(*a_count) || !reserve_floats(*b_count) ||
        !reserve_floats(*out_count) || !reserve_floats(*out_count))
        return error(ErrorCode::allocation, "ggml tensor allocation exceeds memory budget");
    auto output = Tensor::allocate(DType::f32, {m, n}, *out_count * sizeof(float));
    if (!output) return output;
    const auto context_size = max_bytes - remaining - *out_count * sizeof(float);
    ggml_init_params params{};
    params.mem_size = context_size;
    std::unique_ptr<ggml_context, ContextDeleter> context(ggml_init(params));
    if (!context) return error(ErrorCode::allocation, "ggml context allocation failed");

    // ggml dimensions are ordered fastest first. The weight tensor contains
    // the rows of B-transpose, one contiguous reduction vector per column of B.
    auto* weight = ggml_new_tensor_2d(context.get(), GGML_TYPE_F32,
        static_cast<std::int64_t>(k), static_cast<std::int64_t>(n));
    auto* input = ggml_new_tensor_2d(context.get(), GGML_TYPE_F32,
        static_cast<std::int64_t>(k), static_cast<std::int64_t>(m));
    if (!weight || !input) return error(ErrorCode::allocation, "ggml input allocation failed");
    auto* a_data = static_cast<float*>(input->data);
    auto* b_data = static_cast<float*>(weight->data);

    for (std::size_t row = 0; row < m; ++row) {
        for (std::size_t inner = 0; inner < k; ++inner) {
            auto value = read_f32(a, std::array<std::size_t, 2>{row, inner});
            if (!value) return std::unexpected(value.error());
            a_data[row * k + inner] = *value;
        }
    }
    for (std::size_t column = 0; column < n; ++column) {
        for (std::size_t inner = 0; inner < k; ++inner) {
            auto value = read_f32(b, std::array<std::size_t, 2>{inner, column});
            if (!value) return std::unexpected(value.error());
            b_data[column * k + inner] = *value;
        }
    }

    auto* product = ggml_mul_mat(context.get(), weight, input);
    auto* graph = ggml_new_graph(context.get());
    ggml_build_forward_expand(graph, product);
    if (ggml_graph_compute_with_ctx(context.get(), graph, threads) != GGML_STATUS_SUCCESS)
        return error(ErrorCode::device, "ggml CPU graph execution failed");
    auto bytes = output->view().storage;
    std::memcpy(bytes.data(), product->data, bytes.size());
    return output;
}

} // namespace cx::tensor
