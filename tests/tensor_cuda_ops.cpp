#include <cx/tensor/cuda_ops.hpp>

#include <array>
#include <cmath>
#include <iostream>

using namespace cx::tensor;

int main() {
    const std::array<float, 4> a{1.0f, 2.0f, -3.0f, 4.0f};
    const std::array<float, 4> b{5.0f, -2.0f, 3.0f, 0.5f};
    auto lhs = Tensor::from_bytes(DType::f32, Shape{4},
        cx::Bytes{reinterpret_cast<const std::byte*>(a.data()), sizeof(a)});
    auto rhs = Tensor::from_bytes(DType::f32, Shape{4},
        cx::Bytes{reinterpret_cast<const std::byte*>(b.data()), sizeof(b)});
    if (!lhs || !rhs) {
        std::cerr << "Failed to create CUDA test inputs\n";
        return 1;
    }

    auto sum = cuda_binary(lhs.value().view(), rhs.value().view(), CudaBinaryOp::add);
    if (!sum) {
        const std::string message = sum.error().message;
        if (message.find("no CUDA device available") != std::string::npos ||
            message.find("cudaGetDeviceCount") != std::string::npos) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << "CUDA add failed: " << message << '\n';
        return 1;
    }
    auto product = cuda_binary(lhs.value().view(), rhs.value().view(), CudaBinaryOp::mul);
    if (!product) {
        std::cerr << "CUDA multiply failed: " << product.error().message << '\n';
        return 1;
    }

    const std::array<float, 4> expected_sum{6.0f, 0.0f, 0.0f, 4.5f};
    const std::array<float, 4> expected_product{5.0f, -4.0f, -9.0f, 2.0f};
    for (std::size_t i = 0; i < a.size(); ++i) {
        const std::array<std::size_t, 1> index{i};
        auto actual_sum = read_f32(sum.value().view(), index);
        auto actual_product = read_f32(product.value().view(), index);
        if (!actual_sum || !actual_product ||
            std::fabs(actual_sum.value() - expected_sum[i]) > 1e-6f ||
            std::fabs(actual_product.value() - expected_product[i]) > 1e-6f) {
            std::cerr << "CUDA elementwise result mismatch at " << i << '\n';
            return 1;
        }
    }
    return 0;
}
