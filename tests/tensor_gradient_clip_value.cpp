// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/gradient_clip_value.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <limits>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    assert(tensor);
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto written = write_f32(tensor->view(), index_from_linear(shape, i), values[i]);
        assert(written);
    }
    return std::move(*tensor);
}

float at(TensorView view, std::size_t i) {
    auto value = read_f32(view, index_from_linear(view.layout.shape, i));
    assert(value);
    return *value;
}
}

// Invoke from the project's tensor test runner.
void test_tensor_gradient_clip_value() {
    const std::array values{-3.0f, -1.0f, 0.0f, 1.0f, 4.0f};
    auto input = make_tensor({5}, values);
    auto empty = make_tensor({0}, {});
    const std::array<TensorView,2> views{input.view(), empty.view()};
    auto clipped = clip_grad_value(views, 1.0f);
    assert(clipped && clipped->gradients.size() == 2);
    assert(clipped->clipped_elements == 2);
    const std::array expected{-1.0f, -1.0f, 0.0f, 1.0f, 1.0f};
    for (std::size_t i = 0; i < values.size(); ++i) {
        assert(at(clipped->gradients[0].view(), i) == expected[i]);
        assert(at(input.view(), i) == values[i]);
    }
    assert(clipped->gradients[1].view().layout.shape == Shape{0});

    auto zero = clip_grad_value(views, 0.0f);
    assert(zero && zero->clipped_elements == 4);
    auto none = clip_grad_value({}, 1.0f);
    assert(none && none->gradients.empty() && none->clipped_elements == 0);
    assert(!clip_grad_value(views, -1.0f));
    assert(!clip_grad_value(views, std::numeric_limits<float>::infinity()));
    assert(!clip_grad_value(views, std::numeric_limits<float>::quiet_NaN()));

    const std::array special_values{std::numeric_limits<float>::quiet_NaN(),
                                   std::numeric_limits<float>::infinity(),
                                   -std::numeric_limits<float>::infinity()};
    auto special = make_tensor({3}, special_values);
    const std::array<TensorView,1> special_views{special.view()};
    assert(!clip_grad_value(special_views, 2.0f));
    auto preserved = clip_grad_value(special_views, 2.0f, ClipValueNaNPolicy::preserve);
    assert(preserved && preserved->clipped_elements == 2);
    assert(std::isnan(at(preserved->gradients[0].view(), 0)));
    assert(at(preserved->gradients[0].view(), 1) == 2.0f);
    assert(at(preserved->gradients[0].view(), 2) == -2.0f);

    const std::array scalar_value{3.0f};
    auto scalar = make_tensor({}, scalar_value);
    const std::array<TensorView,1> scalar_views{scalar.view()};
    auto scalar_result = clip_grad_value(scalar_views, 2.0f);
    assert(scalar_result && scalar_result->clipped_elements == 1);
    assert(at(scalar_result->gradients[0].view(), 0) == 2.0f);
}

int main() { test_tensor_gradient_clip_value(); return 0; }
