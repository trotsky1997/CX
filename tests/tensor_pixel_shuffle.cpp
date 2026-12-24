// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/pixel_shuffle.hpp>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stop_token>
#include <utility>

using namespace cx::tensor;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "pixel shuffle test failed: %s\n", message);
        std::abort();
    }
}

template<class T>
T take(Result<T> result) {
    if (!result) {
        std::fprintf(stderr, "unexpected tensor error: %s\n", result.error().message.c_str());
        std::abort();
    }
    return std::move(*result);
}

float get(TensorView view, std::size_t n, std::size_t c,
          std::size_t y, std::size_t x) {
    return take(read_f32(view, std::array<std::size_t, 4>{n, c, y, x}));
}

void put(MutableTensorView view, std::size_t n, std::size_t c,
         std::size_t y, std::size_t x, float value) {
    auto result = write_f32(view, std::array<std::size_t, 4>{n, c, y, x}, value);
    check(result.has_value(), "write_f32");
}

void test_channel_to_spatial() {
    auto input = take(Tensor::allocate(DType::f32, {2, 8, 2, 3}));
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 8; ++c)
            for (std::size_t y = 0; y < 2; ++y)
                for (std::size_t x = 0; x < 3; ++x)
                    put(input.view(), n, c, y, x,
                        static_cast<float>(1000*n + 100*c + 10*y + x));

    auto shuffled = take(pixel_shuffle(input.view(), 2));
    check(shuffled.shape() == Shape({2, 2, 4, 6}), "shuffle shape");
    check(is_contiguous(shuffled.layout()), "shuffle output contiguous");
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t y = 0; y < 4; ++y)
                for (std::size_t x = 0; x < 6; ++x) {
                    const auto channel = c*4 + (y%2)*2 + x%2;
                    const float expected = static_cast<float>(1000*n + 100*channel + 10*(y/2) + x/2);
                    check(get(shuffled.view(), n, c, y, x) == expected, "channel-to-spatial mapping");
                }

    auto restored = take(pixel_unshuffle(shuffled.view(), 2));
    check(restored.shape() == input.shape(), "inverse shape");
    for (std::size_t n = 0; n < 2; ++n)
        for (std::size_t c = 0; c < 8; ++c)
            for (std::size_t y = 0; y < 2; ++y)
                for (std::size_t x = 0; x < 3; ++x)
                    check(get(restored.view(), n, c, y, x) == get(input.view(), n, c, y, x),
                          "inverse mapping");
}

void test_strided_views() {
    auto backing = take(Tensor::allocate(DType::f32, {1, 8, 3, 4}));
    for (std::size_t c = 0; c < 8; ++c)
        for (std::size_t y = 0; y < 3; ++y)
            for (std::size_t x = 0; x < 4; ++x)
                put(backing.view(), 0, c, y, x, static_cast<float>(100*c + 10*y + x));

    auto view = static_cast<TensorView>(backing.view());
    view.layout = take(slice(view.layout, 2, 1, 3));
    view.layout = take(slice(view.layout, 3, 0, 4, 2));
    check(view.shape() == Shape({1, 8, 2, 2}), "sliced shape");
    auto shuffled = take(pixel_shuffle(view, 2));
    check(shuffled.shape() == Shape({1, 2, 4, 4}), "strided shuffle shape");
    auto restored = take(pixel_unshuffle(shuffled.view(), 2));
    for (std::size_t c = 0; c < 8; ++c)
        for (std::size_t y = 0; y < 2; ++y)
            for (std::size_t x = 0; x < 2; ++x) {
                const float expected = static_cast<float>(100*c + 10*(y+1) + 2*x);
                check(get(restored.view(), 0, c, y, x) == expected, "strided input mapping");
            }

    auto spatial = static_cast<TensorView>(shuffled.view());
    spatial.layout = take(transpose(spatial.layout, std::array<std::size_t, 4>{0, 1, 3, 2}));
    auto packed = take(pixel_unshuffle(spatial, 2));
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t y = 0; y < 2; ++y)
            for (std::size_t x = 0; x < 2; ++x)
                for (std::size_t dy = 0; dy < 2; ++dy)
                    for (std::size_t dx = 0; dx < 2; ++dx)
                        check(get(packed.view(), 0, c*4 + dy*2 + dx, y, x) ==
                              get(spatial, 0, c, y*2 + dy, x*2 + dx), "strided unshuffle mapping");
}

void test_scale_and_errors() {
    check(take(pixel_shuffle_shape({1, 18, 2, 1}, 3)) == Shape({1, 2, 6, 3}), "scale three");
    check(take(pixel_unshuffle_shape({1, 2, 6, 3}, 3)) == Shape({1, 18, 2, 1}), "inverse shape three");
    check(!pixel_shuffle_shape({1, 4, 2}, 2), "reject rank");
    check(!pixel_shuffle_shape({1, 4, 2, 2}, 0), "reject zero scale");
    check(!pixel_shuffle_shape({1, 3, 2, 2}, 2), "reject channels");
    check(!pixel_unshuffle_shape({1, 1, 3, 4}, 2), "reject spatial shape");
    auto overflow = pixel_shuffle_shape({1, 1, 1, 1}, std::numeric_limits<std::size_t>::max());
    check(!overflow && overflow.error().code == ErrorCode::overflow, "scale overflow");

    auto input = take(Tensor::allocate(DType::f32, {1, 4, 1, 1}));
    for (std::size_t c = 0; c < 4; ++c) put(input.view(), 0, c, 0, 0, static_cast<float>(c));
    auto identity = take(pixel_shuffle(input.view(), 1));
    check(identity.shape() == input.shape(), "scale one shape");
    check(get(identity.view(), 0, 3, 0, 0) == 3, "scale one values");
    check(!pixel_shuffle(input.view(), 2, 1), "output byte limit");
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = pixel_shuffle(input.view(), 2, default_max_bytes, stop.get_token());
    check(!cancelled && cancelled.error().code == ErrorCode::cancelled, "cancellation");
    auto invalid = static_cast<TensorView>(input.view());
    invalid.layout.offset = invalid.storage.size();
    check(!pixel_shuffle(invalid, 2), "reject out-of-bounds layout");
    auto other = take(Tensor::allocate(DType::i32, {1, 4, 1, 1}));
    auto dtype = pixel_shuffle(other.view(), 2);
    check(!dtype && dtype.error().code == ErrorCode::dtype, "reject non-f32");
}

} // namespace

int main() {
    test_channel_to_spatial();
    test_strided_views();
    test_scale_and_errors();
}
