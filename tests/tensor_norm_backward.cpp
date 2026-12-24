#include <cx/tensor/norm_backward.hpp>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, const std::vector<float>& values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    auto view = result->view();
    for (std::size_t i = 0; i < values.size(); ++i)
        assert(detail::linear(view, i, values[i]));
    return std::move(*result);
}

void close(float actual, float expected, float tolerance = 1e-5f) {
    assert(std::fabs(actual - expected) <= tolerance);
}
}

int main() {
    {
        auto x = make_tensor({2, 3}, {1, 2, 3, 2, 4, 6});
        auto dy = make_tensor({2, 3}, {1, 2, 3, -1, 0, 1});
        auto dx = layer_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(dx && dx->shape() == x.shape());
        auto v = dx->view();
        close(*detail::linear(v, 0), -0.408244f, 2e-5f);
        close(*detail::linear(v, 1), 0.0f, 2e-5f);
        close(*detail::linear(v, 2), 0.408244f, 2e-5f);
        close(*detail::linear(v, 3), -0.204122f, 2e-5f);
        close(*detail::linear(v, 4), 0.0f, 2e-5f);
        close(*detail::linear(v, 5), 0.204122f, 2e-5f);
    }
    {
        auto x = make_tensor({2, 2}, {1, 2, 3, 4});
        auto dy = make_tensor({2, 2}, {1, 1, 1, 1});
        auto dx = rms_norm_backward(x.view(), dy.view(), 0, 1e-4f);
        assert(dx && dx->shape() == x.shape());
        auto v = dx->view();
        close(*detail::linear(v, 0), 0.44719f, 2e-4f);
        close(*detail::linear(v, 1), 0.17888f, 2e-4f);
        close(*detail::linear(v, 2), 0.14906f, 2e-4f);
        close(*detail::linear(v, 3), 0.05962f, 2e-4f);
    }
    {
        // A non-contiguous last axis: padded row stride, with sentinel padding.
        const float raw[] = {1, 2, 99, 3, 4, 99};
        Layout layout{DType::f32, {2, 2}, {3, 1}, 0};
        TensorView x{layout, cx::Bytes(reinterpret_cast<const std::byte*>(raw), sizeof(raw))};
        auto dy = make_tensor({2, 2}, {1, -1, 2, -2});
        auto dx = layer_norm_backward(x, dy.view(), 1, 0.0f);
        assert(dx && dx->shape() == Shape({2, 2}));
        auto v = dx->view();
        close(*detail::linear(v, 0), 0.0f);
        close(*detail::linear(v, 1), 0.0f);
        close(*detail::linear(v, 2), 0.0f);
        close(*detail::linear(v, 3), 0.0f);
    }
    {
        auto x = make_tensor({2, 0, 3}, {});
        auto dy = make_tensor({2, 0, 3}, {});
        auto dx = rms_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(dx && dx->shape() == Shape({2, 0, 3}));
    }
    {
        auto x = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
        auto dy = make_tensor({2, 2}, {1, 1, 1, 1});
        auto mismatch = layer_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(!mismatch && mismatch.error().code == ErrorCode::invalid_shape);
        auto bad_axis = rms_norm_backward(x.view(), x.view(), 2, 1e-5f);
        assert(!bad_axis && bad_axis.error().code == ErrorCode::invalid_axis);
        auto bad_epsilon = layer_norm_backward(x.view(), x.view(), 1,
                                                std::numeric_limits<float>::infinity());
        assert(!bad_epsilon && bad_epsilon.error().code == ErrorCode::invalid_data);
    }
    {
        auto x = make_tensor({1, 2}, {7, 7});
        auto dy = make_tensor({1, 2}, {3, -1});
        auto dx = layer_norm_backward(x.view(), dy.view(), 1, 0.0f);
        assert(dx);
        close(*detail::linear(dx->view(), 0), 0.0f);
        close(*detail::linear(dx->view(), 1), 0.0f);
    }
}
