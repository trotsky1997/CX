// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/activation_backward.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stop_token>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    require(tensor.has_value(), "tensor allocation failed");
    auto count = elements(shape);
    require(count && *count == values.size(), "incorrect test data size");
    std::size_t i = 0;
    for (float value : values) {
        auto written = write_f32(tensor->view(), index_from_linear(shape, i++), value);
        require(written.has_value(), "tensor write failed");
    }
    return std::move(*tensor);
}

float at(const Tensor& tensor, std::size_t i) {
    auto value = read_f32(tensor.view(), index_from_linear(tensor.shape(), i));
    require(value.has_value(), "tensor read failed");
    return *value;
}

void close(float actual, double expected, double tolerance = 1e-6) {
    if (std::abs(static_cast<double>(actual) - expected) > tolerance)
        std::cerr << "actual " << actual << ", expected " << expected << '\n';
    require(std::abs(static_cast<double>(actual) - expected) <= tolerance, "incorrect activation gradient");
}

void analytic_cases() {
    auto x = make_tensor({3}, {-1.0f, 0.0f, 1.0f});
    auto dy = make_tensor({3}, {2.0f, -3.0f, 0.5f});
    struct Case { ActivationOp op; double expected[3]; };
    const Case cases[] = {
        {ActivationOp::sigmoid, {0.3932238665, -0.75, 0.0983059666}},
        {ActivationOp::silu, {0.1446589763, -1.5, 0.4638352915}},
        {ActivationOp::gelu, {-0.1666309412, -1.5, 0.5416577417}},
        {ActivationOp::tanh, {0.8399486832, -3.0, 0.2099871708}},
        {ActivationOp::relu, {0.0, 0.0, 0.5}}
    };
    for (const auto& test : cases) {
        auto result = activation_backward(x.view(), dy.view(), test.op);
        require(result.has_value(), "backward failed");
        require(result->shape() == x.shape(), "wrong gradient shape");
        for (std::size_t i = 0; i < 3; ++i) close(at(*result, i), test.expected[i]);
    }
}

void extreme_cases() {
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto x = make_tensor({7}, {-inf, -100.0f, 0.0f, 20.0f, 100.0f, inf, nan});
    auto dy = make_tensor({7}, {1, 1, 1, 1, 1, 1, 1});
    for (auto op : {ActivationOp::sigmoid, ActivationOp::silu, ActivationOp::gelu, ActivationOp::tanh}) {
        auto result = activation_backward(x.view(), dy.view(), op);
        require(result.has_value(), "extreme backward failed");
        close(at(*result, 0), 0);
        close(at(*result, 5), op == ActivationOp::silu || op == ActivationOp::gelu ? 1 : 0);
        require(std::isnan(at(*result, 6)), "NaN must propagate");
    }
    auto sigmoid = activation_backward(x.view(), dy.view(), ActivationOp::sigmoid);
    require(sigmoid.has_value(), "sigmoid backward failed");
    require(at(*sigmoid, 3) > 0, "sigmoid tail lost");
    auto tanh = activation_backward(x.view(), dy.view(), ActivationOp::tanh);
    require(tanh.has_value(), "tanh backward failed");
    require(at(*tanh, 3) > 0, "tanh tail lost");
}

void relu_cases() {
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto x = make_tensor({8}, {-inf, -2, -0.0f, 0.0f, 0.5f, inf, nan, 3});
    auto dy = make_tensor({8}, {inf, -3, 4, -5, -6, 7, 1, nan});
    auto result = activation_backward(x.view(), dy.view(), ActivationOp::relu);
    require(result.has_value(), "ReLU backward failed");
    require(result->shape() == x.shape(), "wrong ReLU gradient shape");
    for (std::size_t i = 0; i < 4; ++i) close(at(*result, i), 0);
    close(at(*result, 4), -6);
    close(at(*result, 5), 7);
    require(std::isnan(at(*result, 6)), "ReLU input NaN must propagate");
    require(std::isnan(at(*result, 7)), "ReLU upstream NaN must propagate");
}

void errors_and_cancellation() {
    auto x = make_tensor({2}, {0, 1});
    auto wrong_shape = make_tensor({1, 2}, {1, 1});
    auto mismatch = activation_backward(x.view(), wrong_shape.view(), ActivationOp::sigmoid);
    require(!mismatch && mismatch.error().code == ErrorCode::invalid_shape, "shape mismatch accepted");
    auto invalid = activation_backward(x.view(), x.view(), static_cast<ActivationOp>(99));
    require(!invalid && invalid.error().code == ErrorCode::unsupported, "invalid operation accepted");
    auto limited = activation_backward(x.view(), x.view(), ActivationOp::sigmoid, 1);
    require(!limited, "allocation limit ignored");
    std::stop_source source;
    source.request_stop();
    auto cancelled = activation_backward(x.view(), x.view(), ActivationOp::sigmoid, default_max_bytes, source.get_token());
    require(!cancelled && cancelled.error().code == ErrorCode::cancelled, "cancellation ignored");
    auto empty = Tensor::allocate(DType::f32, {0});
    require(empty.has_value(), "empty allocation failed");
    auto result = activation_backward(empty->view(), empty->view(), ActivationOp::gelu);
    require(result && result->shape() == empty->shape(), "empty backward failed");
}

} // namespace

int main() {
    analytic_cases();
    extreme_cases();
    relu_cases();
    errors_and_cancellation();
}
