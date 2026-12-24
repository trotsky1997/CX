#include <cx/tensor/ggml_backend.hpp>

#include <array>
#include <cassert>
#include <span>

using namespace cx::tensor;

int main() {
    const std::array<float, 8> a_storage{1, 2, 3, 0, 4, 5, 6, 0};
    const std::array<float, 9> b_storage{7, 8, 0, 9, 10, 0, 11, 12, 0};
    const TensorView a{{DType::f32, {2, 3}, {16, 4}, 0}, std::as_bytes(std::span(a_storage))};
    const TensorView b{{DType::f32, {3, 2}, {12, 4}, 0}, std::as_bytes(std::span(b_storage))};
    auto result = ggml_matmul(a, b, 2);
    assert(result && result->shape() == Shape({2, 2}));
    assert(read_f32(result->view(), std::array<std::size_t, 2>{0, 0}).value() == 58);
    assert(read_f32(result->view(), std::array<std::size_t, 2>{0, 1}).value() == 64);
    assert(read_f32(result->view(), std::array<std::size_t, 2>{1, 0}).value() == 139);
    assert(read_f32(result->view(), std::array<std::size_t, 2>{1, 1}).value() == 154);
    auto shape_error = ggml_matmul(a, a);
    assert(!shape_error && shape_error.error().code == ErrorCode::incompatible_shape);
    assert(!ggml_matmul(a, b, 2, 32));
}
