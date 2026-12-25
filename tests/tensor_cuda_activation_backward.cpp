// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_activation_backward.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>

using namespace cx::tensor;

namespace {

template<std::size_t N>
Result<Tensor> make_tensor(const std::array<float, N>& values, Shape shape) {
    return Tensor::from_bytes(DType::f32, std::move(shape),
        cx::Bytes{reinterpret_cast<const std::byte*>(values.data()), sizeof(values)});
}

double derivative(double x, CudaActivationOp op) {
    const double e = std::exp(-std::fabs(x));
    const double s = x >= 0 ? 1 / (1 + e) : e / (1 + e);
    const double d = e / ((1 + e) * (1 + e));
    switch (op) {
    case CudaActivationOp::relu: return x > 0 ? 1 : 0;
    case CudaActivationOp::sigmoid: return d;
    case CudaActivationOp::tanh: {
        const double t = std::tanh(x);
        return 1 - t * t;
    }
    case CudaActivationOp::silu: return s + x * d;
    case CudaActivationOp::gelu:
        return 0.5 * std::erfc(-x / std::sqrt(2.0)) +
            x * std::exp(-0.5 * x * x) / std::sqrt(2 * std::acos(-1.0));
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

int main() {
    auto devices = cuda_device_count();
    if (!devices || *devices == 0) {
        std::cout << "SKIP: CUDA device unavailable\n";
        return 77;
    }
    const std::array<float, 9> x{-10, -3, -1, -0.1f, 0, 0.1f, 1, 3, 10};
    const std::array<float, 9> g{2, -1, 0.5f, 3, -2, 0, 1, -4, 0.25f};
    auto hx = make_tensor(x, Shape{3, 3});
    auto hg = make_tensor(g, Shape{3, 3});
    if (!hx || !hg) return 1;
    auto dx = CudaTensor::from_view(hx->view());
    auto dg = CudaTensor::from_view(hg->view());
    auto stream = CudaStream::create();
    if (!dx || !dg || !stream) return 1;
    const std::array<CudaActivationOp, 5> ops{CudaActivationOp::relu,
        CudaActivationOp::sigmoid, CudaActivationOp::tanh,
        CudaActivationOp::silu, CudaActivationOp::gelu};
    for (auto op : ops) {
        auto result = cuda_activation_backward(*dx, *dg, op, *stream);
        if (!result || result->shape() != Shape{3, 3} || result->dtype() != DType::f32)
            return 1;
        auto event = CudaEvent::create();
        if (!event || !event->record(*stream) || !event->synchronize()) return 1;
        const auto complete = event->query();
        if (!complete || !*complete) return 1;
        auto host = result->download();
        if (!host) return 1;
        for (std::size_t i = 0; i < x.size(); ++i) {
            const std::array<std::size_t, 2> index{i / 3, i % 3};
            auto actual = read_f32(host->view(), index);
            const double expected = g[i] * derivative(x[i], op);
            if (!actual || !(std::fabs(*actual - expected) <= 3e-6 * (1 + std::fabs(expected)))) {
                std::cerr << "Backward mismatch at " << i << '\n';
                return 1;
            }
        }
    }
    auto reshaped = make_tensor(x, Shape{9});
    if (!reshaped) return 1;
    auto wrong_shape = CudaTensor::from_view(reshaped->view());
    if (!wrong_shape) return 1;
    if (cuda_activation_backward(*dx, *wrong_shape, CudaActivationOp::relu, *stream)) return 1;
    if (cuda_activation_backward(*dx, *dg, static_cast<CudaActivationOp>(99), *stream)) return 1;
    CudaStream invalid_stream;
    if (cuda_activation_backward(*dx, *dg, CudaActivationOp::relu, invalid_stream)) return 1;
    CudaTensor invalid_tensor;
    if (cuda_activation_backward(invalid_tensor, *dg, CudaActivationOp::relu, *stream)) return 1;
    if (cuda_activation_backward(*dx, *dg, CudaActivationOp::relu, *stream, 1)) return 1;

    auto empty = CudaTensor::allocate(DType::f32, Shape{0, 3});
    if (!empty) return 1;
    auto empty_result = cuda_activation_backward(*empty, *empty, CudaActivationOp::gelu, *stream);
    if (!empty_result || empty_result->shape() != Shape{0, 3}) return 1;
    std::cout << "CUDA activation: gradients=45 kernel-results=5 completed-events=5\n";
    return 0;
}
