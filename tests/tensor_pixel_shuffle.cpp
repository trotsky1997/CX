// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/pixel_shuffle.hpp>
#include <array>
#include <algorithm>
#include <cstring>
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
    auto other = static_cast<TensorView>(input.view());
    other.layout.dtype = static_cast<DType>(255);
    auto dtype = pixel_shuffle(other, 2);
    check(!dtype && dtype.error().code == ErrorCode::dtype, "reject unknown dtype");
}

void test_all_storage_types() {
    for (auto dt : {DType::f32,DType::f64,DType::f16,DType::bf16,DType::i32,DType::i64,DType::i8,DType::u8}) {
        auto input = take(Tensor::allocate(dt,{1,4,1,2}));
        auto bytes = input.view().storage;
        for (std::size_t i=0;i<bytes.size();++i) bytes[i]=std::byte((i*93+17)%256);
        auto out=take(pixel_shuffle(input.view(),2)); auto width=element_size(dt);
        check(out.dtype()==dt && out.shape()==Shape({1,1,2,4}),"dtype and CRD shape");
        const std::array<std::size_t,8> order{0,2,1,3,4,6,5,7};
        for (std::size_t i=0;i<8;++i)
            check(!std::memcmp(bytes.data()+width*order[i],out.view().storage.data()+width*i,width),"raw element mapping");
        auto inverse=take(pixel_unshuffle(out.view(),2));
        check(inverse.shape()==input.shape() && !std::memcmp(inverse.view().storage.data(),bytes.data(),bytes.size()),"bit-exact inverse");
        auto empty=take(Tensor::allocate(dt,{0,4,1,2},0));
        auto empty_output=take(pixel_shuffle(empty.view(),2,0));
        check(empty_output.view().storage.empty(),"empty budget");
    }
}
void trace_borrowed_ids() {
    const std::array<std::uint64_t,4> ids{0x20000000000001,0x20000000000002,0x20000000000003,0x20000000000004};
    std::array<std::byte,33> backing{}; std::memcpy(backing.data()+1,ids.data(),32);
    TensorView source{{DType::i64,{1,4,1,2},{0,8,0,0},1},backing};
    check(!pixel_shuffle(source,2,63),"short output budget");
    auto spatial=take(pixel_shuffle(source,2,64)); backing.fill(std::byte{});
    auto restored=take(pixel_unshuffle(spatial.view(),2,64));
    std::ranges::fill(spatial.view().storage,std::byte{});
    for (std::size_t i=0;i<8;++i) {
        std::uint64_t id=0; std::memcpy(&id,restored.view().storage.data()+8*i,8);
        check(id==ids[i/2],"retained owning ID");
    }
    std::puts("pixel trace: offset=1 broadcast-stride=0 output-bytes=64 retained-ids=8");
}
} // namespace

int main() {
    test_channel_to_spatial();
    test_strided_views();
    test_scale_and_errors();
    test_all_storage_types();
    trace_borrowed_ids();
}
