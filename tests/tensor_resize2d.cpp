// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/resize2d.hpp>
#include <cassert>
#include <cmath>
#include <limits>
#include <stop_token>

using namespace cx::tensor;

namespace {

void put(Tensor& tensor, std::size_t n, std::size_t c, std::size_t y,
         std::size_t x, float value) {
    const Shape index{n, c, y, x};
    auto result = write_f32(tensor.view(), index, value);
    assert(result.has_value());
}

float get(const Tensor& tensor, std::size_t n, std::size_t c,
          std::size_t y, std::size_t x) {
    const Shape index{n, c, y, x};
    auto result = read_f32(tensor.view(), index);
    assert(result.has_value());
    return *result;
}

void close_to(float actual, float expected) {
    assert(std::abs(actual - expected) < 1e-5f);
}

Tensor make_input() {
    auto tensor = Tensor::allocate(DType::f32, {1, 1, 2, 2});
    assert(tensor.has_value());
    put(*tensor, 0, 0, 0, 0, 1);
    put(*tensor, 0, 0, 0, 1, 2);
    put(*tensor, 0, 0, 1, 0, 3);
    put(*tensor, 0, 0, 1, 1, 4);
    return std::move(*tensor);
}

void test_shape() {
    Resize2dOptions options{3, 5, Resize2dCoordinates::half_pixel};
    auto shape = resize2d_shape({2, 4, 7, 9}, options);
    assert(shape && *shape == Shape({2, 4, 3, 5}));
    assert(!resize2d_shape({1, 2, 3}, options));
    assert(!resize2d_shape({1, 1, 0, 2}, options));
    options.output_w = 0;
    assert(!resize2d_shape({1, 1, 2, 2}, options));
    options.output_w = std::numeric_limits<std::size_t>::max();
    assert(!resize2d_shape({2, 2, 2, 2}, options));
    options = {2, 2, static_cast<Resize2dCoordinates>(99)};
    assert(!resize2d_shape({1, 1, 2, 2}, options));
}

void test_nearest() {
    auto input = make_input();
    auto output = resize2d_nearest(input.view(), {4, 4, Resize2dCoordinates::half_pixel});
    assert(output && output->shape() == Shape({1, 1, 4, 4}));
    assert(is_contiguous(output->layout()));
    for (std::size_t y = 0; y < 4; ++y)
        for (std::size_t x = 0; x < 4; ++x)
            close_to(get(*output, 0, 0, y, x), float(1 + (y / 2) * 2 + x / 2));
    auto tie = resize2d_nearest(input.view(), {1, 1, Resize2dCoordinates::half_pixel});
    assert(tie);
    close_to(get(*tie, 0, 0, 0, 0), 4);
    auto corner = resize2d_nearest(input.view(), {1, 1, Resize2dCoordinates::align_corners});
    assert(corner);
    close_to(get(*corner, 0, 0, 0, 0), 1);
    put(input, 0, 0, 0, 0, 42);
    close_to(get(*output, 0, 0, 0, 0), 1);
}

void test_bilinear() {
    auto input = make_input();
    auto corners = resize2d_bilinear(input.view(), {3, 3, Resize2dCoordinates::align_corners});
    assert(corners);
    const float expected[3][3]{{1, 1.5f, 2}, {2, 2.5f, 3}, {3, 3.5f, 4}};
    for (std::size_t y = 0; y < 3; ++y)
        for (std::size_t x = 0; x < 3; ++x)
            close_to(get(*corners, 0, 0, y, x), expected[y][x]);
    auto half = resize2d_bilinear(input.view(), {4, 4, Resize2dCoordinates::half_pixel});
    assert(half);
    const float half_expected[4][4]{{1, 1.25f, 1.75f, 2},
                                   {1.5f, 1.75f, 2.25f, 2.5f},
                                   {2.5f, 2.75f, 3.25f, 3.5f},
                                   {3, 3.25f, 3.75f, 4}};
    for (std::size_t y = 0; y < 4; ++y)
        for (std::size_t x = 0; x < 4; ++x)
            close_to(get(*half, 0, 0, y, x), half_expected[y][x]);
    auto one = resize2d_bilinear(input.view(), {1, 1, Resize2dCoordinates::half_pixel});
    assert(one);
    close_to(get(*one, 0, 0, 0, 0), 2.5f);
    auto identity = resize2d_bilinear(input.view(), {2, 2, Resize2dCoordinates::half_pixel});
    assert(identity);
    close_to(get(*identity, 0, 0, 1, 1), 4);
}

void test_strides() {
    auto input = Tensor::allocate(DType::f32, {2, 2, 3, 4});
    assert(input);
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t y = 0; y < 3; ++y)
                for (std::size_t x = 0; x < 4; ++x)
                    put(*input, n, c, y, x, float(100 * n + 20 * c + 4 * y + x));
    auto view = input->view();
    auto sliced = slice(view.layout, 2, 1, 3);
    assert(sliced);
    auto stepped = slice(*sliced, 3, 0, 4, 2);
    assert(stepped);
    TensorView strided{*stepped, view.storage};
    auto output = resize2d_bilinear(strided, {3, 3, Resize2dCoordinates::align_corners});
    assert(output && output->shape() == Shape({2, 2, 3, 3}));
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t y = 0; y < 3; ++y)
                for (std::size_t x = 0; x < 3; ++x)
                    close_to(get(*output, n, c, y, x), float(100 * n + 20 * c + 4 + 2 * y + x * 1));
    auto broadcast_layout = stepped.value();
    broadcast_layout.strides[3] = 0;
    TensorView broadcast{broadcast_layout, view.storage};
    auto repeated = resize2d_nearest(broadcast, {2, 4, Resize2dCoordinates::half_pixel});
    assert(repeated);
    close_to(get(*repeated, 1, 1, 1, 3), 128);
}

void test_singleton_and_nan() {
    auto input = Tensor::allocate(DType::f32, {1, 1, 1, 1});
    assert(input);
    put(*input, 0, 0, 0, 0, 7);
    auto output = resize2d_bilinear(input->view(), {3, 5, Resize2dCoordinates::half_pixel});
    assert(output);
    for (std::size_t y = 0; y < 3; ++y)
        for (std::size_t x = 0; x < 5; ++x)
            close_to(get(*output, 0, 0, y, x), 7);
    auto mixed = make_input();
    put(mixed, 0, 0, 0, 1, std::numeric_limits<float>::quiet_NaN());
    auto same = resize2d_bilinear(mixed.view(), {2, 2, Resize2dCoordinates::align_corners});
    assert(same);
    close_to(get(*same, 0, 0, 0, 0), 1);
    assert(std::isnan(get(*same, 0, 0, 0, 1)));
}

void test_errors() {
    auto input = make_input();
    const Resize2dOptions options{4, 4, Resize2dCoordinates::half_pixel};
    auto limited = resize2d_nearest(input.view(), options, 4);
    assert(!limited);
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = resize2d_bilinear(input.view(), options, default_max_bytes, stop.get_token());
    assert(!cancelled && cancelled.error().code == ErrorCode::cancelled);
    auto invalid_method = resize2d(input.view(), options, static_cast<Resize2dMethod>(99));
    assert(!invalid_method && invalid_method.error().code == ErrorCode::unsupported);
    auto wrong_type = Tensor::allocate(DType::i32, {1, 1, 2, 2});
    assert(wrong_type);
    auto dtype = resize2d_nearest(wrong_type->view(), options);
    assert(!dtype && dtype.error().code == ErrorCode::dtype);
    auto malformed = static_cast<TensorView>(input.view());
    malformed.layout.offset = malformed.storage.size();
    auto bounds = resize2d_bilinear(malformed, options);
    assert(!bounds);
    malformed = static_cast<TensorView>(input.view());
    malformed.layout.strides.pop_back();
    assert(!resize2d_nearest(malformed, options));
}

} // namespace

int main() {
    test_shape();
    test_nearest();
    test_bilinear();
    test_strides();
    test_singleton_and_nan();
    test_errors();
}
