// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/dropout.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stop_token>

using namespace cx::tensor;

namespace {

float value(const Tensor& tensor, std::size_t i) {
    const std::array<std::size_t, 1> index{i};
    auto result = read_f32(tensor.view(), index);
    assert(result);
    return *result;
}

std::uint8_t bit(const Tensor& tensor, std::size_t i) {
    auto view = tensor.view();
    assert(view.dtype() == DType::u8 && i < view.storage.size());
    std::uint8_t result;
    std::memcpy(&result, view.storage.data() + i, sizeof(result));
    return result;
}

Tensor make_input(std::size_t n) {
    auto tensor = Tensor::allocate(DType::f32, Shape{n});
    assert(tensor);
    for (std::size_t i = 0; i < n; ++i) {
        const std::array<std::size_t, 1> index{i};
        auto written = write_f32(tensor->view(), index, static_cast<float>(i + 1));
        assert(written);
    }
    return std::move(*tensor);
}

void test_seeded_training() {
    auto input = make_input(128);
    auto a = dropout(input.view(), 0.5f, 123u, true);
    auto b = dropout(input.view(), 0.5f, 123u, true);
    auto c = dropout(input.view(), 0.5f, 456u, true);
    assert(a && b && c);
    assert(a->output.dtype() == DType::f32 && a->mask.dtype() == DType::u8);
    assert(a->output.shape() == input.shape() && a->mask.shape() == input.shape());
    RandomGenerator rng(123u);
    bool kept = false, dropped = false, different = false;
    for (std::size_t i = 0; i < 128; ++i) {
        const auto expected = static_cast<std::uint8_t>(rng.uniform01() >= 0.5f);
        const auto mask = bit(a->mask, i);
        assert(mask == expected && mask == bit(b->mask, i));
        assert(value(a->output, i) == (mask ? 2.0f * value(input, i) : 0.0f));
        assert(value(a->output, i) == value(b->output, i));
        kept |= mask == 1;
        dropped |= mask == 0;
        different |= mask != bit(c->mask, i);
    }
    assert(kept && dropped && different);
    auto grad = dropout_backward(input.view(), a->mask.view(), 0.5f, DropoutOptions{});
    auto again = dropout_backward(input.view(), a->mask.view(), 0.5f, DropoutOptions{});
    assert(grad && again);
    for (std::size_t i = 0; i < 128; ++i) {
        assert(value(*grad, i) == value(a->output, i));
        assert(value(*again, i) == value(*grad, i));
    }
}

void test_identity_and_ownership() {
    auto input = make_input(4);
    auto inference = dropout(input.view(), 0.75f, 1u, false);
    auto zero = dropout(input.view(), 0.0f, 2u, true);
    assert(inference && zero);
    const std::array<std::size_t, 1> index{0};
    auto written = write_f32(input.view(), index, 99.0f);
    assert(written);
    assert(value(inference->output, 0) == 1.0f);
    for (std::size_t i = 0; i < 4; ++i) {
        assert(bit(inference->mask, i) == 1 && bit(zero->mask, i) == 1);
        assert(value(inference->output, i) == static_cast<float>(i + 1));
    }
    auto grad = dropout_backward(input.view(), inference->mask.view(), 0.0f, DropoutOptions{});
    assert(grad && value(*grad, 0) == 99.0f);
    auto empty = make_input(0);
    auto result = dropout(empty.view(), 0.5f, 0u, true);
    assert(result && result->output.shape() == empty.shape());
    auto empty_grad = dropout_backward(empty.view(), result->mask.view(), 0.5f, DropoutOptions{});
    assert(empty_grad && empty_grad->shape() == empty.shape());
}

void test_errors() {
    auto input = make_input(4);
    for (float rate : {-0.1f, 1.0f, std::numeric_limits<float>::infinity(),
                       std::numeric_limits<float>::quiet_NaN()}) {
        assert(!dropout(input.view(), rate, 0u, true));
        assert(!dropout(input.view(), rate, 0u, false));
    }
    auto mask = Tensor::allocate(DType::u8, Shape{4});
    auto wrong_shape = Tensor::allocate(DType::u8, Shape{3});
    assert(mask && wrong_shape);
    assert(!dropout(mask->view(), 0.5f, 0u, true));
    assert(!dropout_backward(input.view(), input.view(), 0.5f, DropoutOptions{}));
    assert(!dropout_backward(input.view(), wrong_shape->view(), 0.5f, DropoutOptions{}));
    std::uint8_t invalid = 2;
    auto mask_view = mask->view();
    std::memcpy(mask_view.storage.data(), &invalid, sizeof(invalid));
    assert(!dropout_backward(input.view(), mask_view, 0.5f, DropoutOptions{}));
    DropoutOptions limited;
    limited.max_bytes = 1;
    assert(!dropout(input.view(), 0.5f, 0u, true, limited));
    assert(!dropout_backward(input.view(), mask->view(), 0.5f, limited));
    std::stop_source source;
    source.request_stop();
    DropoutOptions cancelled;
    cancelled.stop = source.get_token();
    assert(!dropout(input.view(), 0.5f, 0u, true, cancelled));
    assert(!dropout_backward(input.view(), mask->view(), 0.5f, cancelled));
}

} // namespace

int main() {
    test_seeded_training();
    test_identity_and_ownership();
    test_errors();
}
