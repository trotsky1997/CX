// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/random.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

namespace {
using namespace cx::tensor;

void require(bool condition) {
    if (!condition) std::abort();
}

float value(TensorView tensor, std::size_t i) {
    auto result = read_f32(tensor, index_from_linear(tensor.shape(), i));
    require(static_cast<bool>(result));
    return *result;
}

std::uint8_t mask_value(TensorView tensor, std::size_t i) {
    // Used only with freshly allocated contiguous masks.
    std::uint8_t result;
    std::memcpy(&result, tensor.storage.data() + i, sizeof(result));
    return result;
}

void same_values(TensorView a, TensorView b, std::size_t count) {
    require(a.shape() == b.shape());
    for (std::size_t i = 0; i < count; ++i) require(value(a, i) == value(b, i));
}

void test_initializers() {
    RandomGenerator a(12345), b(12345), other(67890);
    auto u = uniform({8, 16}, -3.0f, 2.0f, a);
    auto v = uniform({8, 16}, -3.0f, 2.0f, b);
    auto w = uniform({8, 16}, -3.0f, 2.0f, other);
    require(u && v && w);
    require(u->dtype() == DType::f32 && u->shape() == Shape({8, 16}));
    same_values(u->view(), v->view(), 128);
    bool differs = false;
    for (std::size_t i = 0; i < 128; ++i) {
        float x = value(u->view(), i);
        require(x >= -3.0f && x < 2.0f);
        differs = differs || x != value(w->view(), i);
    }
    require(differs);
    auto n = normal({64}, 1.0f, 2.0f, a);
    auto m = normal({64}, 1.0f, 2.0f, b);
    require(n && m);
    same_values(n->view(), m->view(), 64);
    for (std::size_t i = 0; i < 64; ++i) require(std::isfinite(value(n->view(), i)));
    a.seed(12345);
    auto repeated = uniform({8, 16}, -3.0f, 2.0f, a);
    require(static_cast<bool>(repeated));
    same_values(u->view(), repeated->view(), 128);

    RandomGenerator stream(17), untouched(17);
    auto constant = normal({2, 3}, 4.0f, 0.0f, stream);
    auto empty = uniform({2, 0, 3}, 0.0f, 1.0f, stream);
    auto scalar = normal({}, -2.0f, 0.0f, stream);
    require(constant && empty && scalar);
    for (std::size_t i = 0; i < 6; ++i) require(value(constant->view(), i) == 4.0f);
    require(scalar->shape().empty() && value(scalar->view(), 0) == -2.0f);
    require(stream.next_u32() == untouched.next_u32());

    const float adjacent = std::nextafter(1.0f, 2.0f);
    auto narrow = uniform({16}, 1.0f, adjacent, stream);
    require(static_cast<bool>(narrow));
    for (std::size_t i = 0; i < 16; ++i) require(value(narrow->view(), i) == 1.0f);
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    require(!uniform({1}, 1.0f, 1.0f, stream));
    require(!uniform({1}, 2.0f, 1.0f, stream));
    require(!uniform({1}, 0.0f, inf, stream));
    require(!uniform({1}, nan, 1.0f, stream));
    require(!normal({1}, 0.0f, -1.0f, stream));
    require(!normal({1}, inf, 1.0f, stream));
    require(!normal({1}, 0.0f, nan, stream));
    require(!uniform({std::numeric_limits<std::size_t>::max(), 2}, 0.0f, 1.0f, stream));
}

void test_stream_commit() {
    RandomGenerator stream(42), probe(42);
    auto u = uniform({3}, -1, 1, stream);
    require(bool(u));
    for (int i = 0; i < 3; ++i) (void)probe.next_u32();
    auto n = normal({4}, 0, 1, stream);
    require(bool(n));
    for (int i = 0; i < 8; ++i) (void)probe.next_u32();
    auto d = dropout(n->view(), 0.5f, stream, true);
    require(bool(d));
    for (int i = 0; i < 4; ++i) (void)probe.next_u32();
    require(stream.next_u32() == probe.next_u32());

    // Seed 42 gives positive z on the first draw (cos(2*pi*.7965) > 0).
    // The finite f32 maximum plus that draw exceeds the representable range.
    RandomGenerator fault(42), untouched(42);
    auto rejected = normal({8}, std::numeric_limits<float>::max(),
                           std::numeric_limits<float>::max(), fault);
    require(!rejected);
    // Actual engine-state instrumentation: compare subsequent raw draws.
    for (int i = 0; i < 16; ++i) require(fault.next_u32() == untouched.next_u32());
    auto retry = normal({5}, 0, 1, fault);
    auto clean = normal({5}, 0, 1, untouched);
    require(retry && clean);
    same_values(retry->view(), clean->view(), 5);
}

void test_dropout() {
    RandomGenerator init(1), a(42), b(42);
    auto input = uniform({8, 16}, 1.0f, 2.0f, init);
    require(static_cast<bool>(input));
    auto first = dropout(input->view(), 0.5f, a, true);
    auto second = dropout(input->view(), 0.5f, b, true);
    require(first && second);
    require(first->output.shape() == input->shape());
    require(first->mask.shape() == input->shape() && first->mask.dtype() == DType::u8);
    same_values(first->output.view(), second->output.view(), 128);
    auto backward = dropout_backward(input->view(), first->mask.view(), 0.5f);
    require(static_cast<bool>(backward));
    bool kept = false, dropped = false;
    for (std::size_t i = 0; i < 128; ++i) {
        auto m = mask_value(first->mask.view(), i);
        require(m <= 1 && m == mask_value(second->mask.view(), i));
        kept = kept || m == 1;
        dropped = dropped || m == 0;
        const float expected = m ? value(input->view(), i) * 2.0f : 0.0f;
        require(value(first->output.view(), i) == expected);
        require(value(backward->view(), i) == expected);
    }
    require(kept && dropped);

    RandomGenerator stream(9), untouched(9);
    auto zero = dropout(input->view(), 0.0f, stream, true);
    auto inference = dropout(input->view(), 0.75f, stream, false);
    require(zero && inference);
    same_values(input->view(), zero->output.view(), 128);
    same_values(input->view(), inference->output.view(), 128);
    for (std::size_t i = 0; i < 128; ++i) {
        require(mask_value(zero->mask.view(), i) == 1);
        require(mask_value(inference->mask.view(), i) == 1);
    }
    require(stream.next_u32() == untouched.next_u32());
    auto identity = dropout_backward(input->view(), inference->mask.view(), 0.0f);
    require(static_cast<bool>(identity));
    same_values(input->view(), identity->view(), 128);

    require(!dropout(input->view(), -0.1f, stream, true));
    require(!dropout(input->view(), 1.0f, stream, false));
    require(!dropout(input->view(), std::numeric_limits<float>::quiet_NaN(), stream, true));
    require(!dropout(first->mask.view(), 0.5f, stream, true));
    require(!dropout_backward(input->view(), first->mask.view(), 1.0f));
    require(!dropout_backward(input->view(), input->view(), 0.5f));
    auto wrong_shape = Tensor::allocate(DType::u8, {1});
    require(static_cast<bool>(wrong_shape));
    require(!dropout_backward(input->view(), wrong_shape->view(), 0.5f));
    auto invalid = Tensor::allocate(DType::u8, input->shape());
    require(static_cast<bool>(invalid));
    auto invalid_view = invalid->view();
    const std::uint8_t bad = 2;
    std::memcpy(invalid_view.storage.data(), &bad, sizeof(bad));
    require(!dropout_backward(input->view(), invalid_view, 0.5f));

    auto empty = Tensor::allocate(DType::f32, {0, 4});
    require(static_cast<bool>(empty));
    auto empty_result = dropout(empty->view(), 0.3f, stream, true);
    require(static_cast<bool>(empty_result));
    auto empty_gradient = dropout_backward(empty->view(), empty_result->mask.view(), 0.3f);
    require(static_cast<bool>(empty_gradient));
}
} // namespace

int main() {
    test_initializers();
    test_dropout();
    test_stream_commit();
}
