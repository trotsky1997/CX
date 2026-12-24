#include <cx/tensor/cuda_activation.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

using namespace cx::tensor;

int main() {
    const std::array<float, 7> values{-10.f, -3.f, -1.f, 0.f, 1.f, 3.f, 10.f};
    auto input = Tensor::from_bytes(DType::f32, Shape{7},
        cx::Bytes{reinterpret_cast<const std::byte*>(values.data()), sizeof(values)});
    if (!input) return 1;
    auto probe = cuda_activate(input->view(), CudaActivationOp::relu);
    if (!probe) {
        const auto& message = probe.error().message;
        if (message.find("no CUDA device available") != std::string::npos ||
            message.find("cudaGetDeviceCount") != std::string::npos) {
            std::cout << "SKIP: " << message << '\n';
            return 77;
        }
        std::cerr << message << '\n';
        return 1;
    }
    const std::array<CudaActivationOp, 5> ops{CudaActivationOp::relu,
        CudaActivationOp::sigmoid, CudaActivationOp::tanh,
        CudaActivationOp::silu, CudaActivationOp::gelu};
    for (auto op : ops) {
        auto result = cuda_activate(input->view(), op);
        if (!result || result->shape() != Shape{7}) return 1;
        for (std::size_t i = 0; i < values.size(); ++i) {
            const double x = values[i];
            const double sigmoid = 1.0 / (1.0 + std::exp(-x));
            double expected = 0;
            switch (op) {
            case CudaActivationOp::relu: expected = x > 0 ? x : 0; break;
            case CudaActivationOp::sigmoid: expected = sigmoid; break;
            case CudaActivationOp::tanh: expected = std::tanh(x); break;
            case CudaActivationOp::silu: expected = x * sigmoid; break;
            case CudaActivationOp::gelu: expected = x * 0.5 * std::erfc(-x / std::sqrt(2.0)); break;
            }
            const std::array<std::size_t, 1> index{i};
            auto actual = read_f32(result->view(), index);
            if (!actual || !(std::fabs(*actual - expected) <= 2e-6 * (1 + std::fabs(expected)))) {
                std::cerr << "Activation mismatch at " << i << '\n';
                return 1;
            }
        }
    }
    auto empty = Tensor::allocate(DType::f32, Shape{0, 3});
    if (!empty) return 1;
    auto empty_result = cuda_activate(empty->view(), CudaActivationOp::gelu);
    if (!empty_result || empty_result->shape() != Shape{0, 3}) return 1;
    if (cuda_activate(empty->view(), CudaActivationOp::relu, -1)) return 1;
    if (cuda_activate(input->view(), static_cast<CudaActivationOp>(99))) return 1;

    // Select every other element from the original host allocation.
    TensorView strided = input->view();
    strided.layout.shape = Shape{4};
    strided.layout.strides[0] *= 2;
    auto selected = cuda_activate(strided, CudaActivationOp::relu);
    if (!selected || selected->shape() != Shape{4}) return 1;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::array<std::size_t, 1> index{i};
        auto actual = read_f32(selected->view(), index);
        const float expected = values[2 * i] > 0 ? values[2 * i] : 0;
        if (!actual || *actual != expected) return 1;
    }
    return 0;
}
