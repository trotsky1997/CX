#include <cx/tensor/cuda_matmul.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <string>

using namespace cx::tensor;

namespace {
bool close(float actual, float expected) { return std::fabs(actual - expected) < 1e-5f; }
}

int main() {
    const std::array<float, 6> a_values{1, 2, 3, 4, 5, 6};
    const std::array<float, 6> b_values{7, 8, 9, 10, 11, 12};
    auto a = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(a_values.data()), sizeof(a_values)});
    auto b = Tensor::from_bytes(DType::f32, Shape{3, 2},
        cx::Bytes{reinterpret_cast<const std::byte*>(b_values.data()), sizeof(b_values)});
    if (!a || !b) return 1;

    auto product = cuda_matmul(a->view(), b->view());
    if (!product) {
        const auto& message = product.error().message;
        if (message.find("no CUDA device available") != std::string::npos ||
            message.find("cudaGetDeviceCount") != std::string::npos) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << "CUDA matmul failed: " << message << '\n';
        return 1;
    }
    const std::array<float, 4> expected{58, 64, 139, 154};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const std::array<std::size_t, 2> index{i / 2, i % 2};
        auto value = read_f32(product->view(), index);
        if (!value || !close(*value, expected[i])) return 1;
    }

    // Logical [2,3] view with a non-contiguous row stride, backed by [3,2].
    const std::array<float, 6> transposed_values{1, 4, 2, 5, 3, 6};
    auto transposed_base = Tensor::from_bytes(DType::f32, Shape{3, 2},
        cx::Bytes{reinterpret_cast<const std::byte*>(transposed_values.data()), sizeof(transposed_values)});
    auto right = Tensor::from_bytes(DType::f32, Shape{3, 1},
        cx::Bytes{reinterpret_cast<const std::byte*>(b_values.data()), 3 * sizeof(float)});
    if (!transposed_base || !right) return 1;
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed_layout = transpose(transposed_base->layout(), permutation);
    if (!transposed_layout) return 1;
    TensorView strided{*transposed_layout, transposed_base->view().storage};
    auto strided_result = cuda_matmul(strided, right->view());
    if (!strided_result) return 1;
    const std::array<float, 2> strided_expected{50, 122};
    for (std::size_t i = 0; i < strided_expected.size(); ++i) {
        const std::array<std::size_t, 2> index{i, 0};
        auto value = read_f32(strided_result->view(), index);
        if (!value || !close(*value, strided_expected[i])) return 1;
    }

    auto wrong_shape = cuda_matmul(a->view(), a->view());
    if (wrong_shape || wrong_shape.error().code != ErrorCode::incompatible_shape) return 1;
    auto integer = Tensor::from_bytes(DType::i32, Shape{1, 1},
        cx::Bytes{reinterpret_cast<const std::byte*>(a_values.data()), sizeof(std::int32_t)});
    if (!integer) return 1;
    auto wrong_dtype = cuda_matmul(integer->view(), integer->view());
    if (wrong_dtype || wrong_dtype.error().code != ErrorCode::dtype) return 1;

    auto empty_k_lhs = Tensor::allocate(DType::f32, Shape{2, 0});
    auto empty_k_rhs = Tensor::allocate(DType::f32, Shape{0, 3});
    if (!empty_k_lhs || !empty_k_rhs) return 1;
    auto zero_result = cuda_matmul(empty_k_lhs->view(), empty_k_rhs->view());
    if (!zero_result) return 1;
    for (std::size_t i = 0; i < 6; ++i) {
        const std::array<std::size_t, 2> index{i / 3, i % 3};
        auto value = read_f32(zero_result->view(), index);
        if (!value || *value != 0.0f) return 1;
    }
    return 0;
}
