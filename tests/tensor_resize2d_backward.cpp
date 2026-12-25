// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/resize2d_backward.hpp>
#include <cmath>
#include <limits>
#include <cstdio>
#include <stdexcept>
#include <stop_token>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    require(tensor.has_value(), "Tensor allocation failed");
    std::size_t count = 0;
    for (float value : values) {
        require(count < shape[0] * shape[1] * shape[2] * shape[3], "Too many values");
        Shape index(4);
        std::size_t position = count++;
        for (std::size_t axis = 4; axis-- > 0;) {
            index[axis] = position % shape[axis];
            position /= shape[axis];
        }
        require(write_f32(tensor->view(), index, value).has_value(), "Tensor write failed");
    }
    require(count == shape[0] * shape[1] * shape[2] * shape[3], "Missing values");
    return std::move(*tensor);
}

void check_values(TensorView tensor, const Shape& shape, std::initializer_list<float> expected) {
    require(tensor.shape() == shape, "Unexpected gradient shape");
    std::size_t count = 0;
    for (float value : expected) {
        Shape index(4);
        std::size_t position = count++;
        for (std::size_t axis = 4; axis-- > 0;) {
            index[axis] = position % shape[axis];
            position /= shape[axis];
        }
        auto actual = read_f32(tensor, index);
        require(actual.has_value(), "Tensor read failed");
        require(std::abs(*actual - value) <= 1e-5f, "Unexpected gradient value");
    }
    require(count == shape[0] * shape[1] * shape[2] * shape[3], "Missing expected values");
}

void test_nearest() {
    auto input = make_tensor({1, 1, 2, 2}, {1, 2, 3, 4});
    auto upstream = make_tensor({1, 1, 3, 3}, {1, 2, 3, 4, 5, 6, 7, 8, 9});
    Resize2dOptions options{3, 3, Resize2dCoordinates::half_pixel};
    auto gradient = resize2d_nearest_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Nearest backward failed");
    // The center coordinate is a tie and selects the larger index on both axes.
    check_values(gradient->view(), {1, 1, 2, 2}, {1, 5, 11, 28});
    options.coordinates = Resize2dCoordinates::align_corners;
    gradient = resize2d_nearest_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Aligned nearest backward failed");
    check_values(gradient->view(), {1, 1, 2, 2}, {1, 5, 11, 28});
}

void test_bilinear() {
    auto input = make_tensor({1, 1, 2, 2}, {1, 2, 3, 4});
    auto upstream = make_tensor({1, 1, 3, 3}, {1, 2, 3, 4, 5, 6, 7, 8, 9});
    Resize2dOptions options{3, 3, Resize2dCoordinates::align_corners};
    auto gradient = resize2d_bilinear_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Bilinear backward failed");
    check_values(gradient->view(), {1, 1, 2, 2}, {5.25f, 8.25f, 14.25f, 17.25f});

    auto ones = make_tensor({1, 1, 4, 4}, {1, 1, 1, 1, 1, 1, 1, 1,
                                         1, 1, 1, 1, 1, 1, 1, 1});
    options = {4, 4, Resize2dCoordinates::half_pixel};
    gradient = resize2d_bilinear_backward(input.view(), ones.view(), options);
    require(gradient.has_value(), "Half-pixel backward failed");
    check_values(gradient->view(), {1, 1, 2, 2}, {4, 4, 4, 4});
}

void test_single_output_and_singleton() {
    auto input = make_tensor({1, 1, 2, 2}, {1, 2, 3, 4});
    auto upstream = make_tensor({1, 1, 1, 1}, {8});
    Resize2dOptions options{1, 1, Resize2dCoordinates::align_corners};
    auto gradient = resize2d_bilinear_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Aligned singleton backward failed");
    check_values(gradient->view(), {1, 1, 2, 2}, {8, 0, 0, 0});
    options.coordinates = Resize2dCoordinates::half_pixel;
    gradient = resize2d_bilinear_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Half-pixel singleton backward failed");
    check_values(gradient->view(), {1, 1, 2, 2}, {2, 2, 2, 2});

    auto singleton = make_tensor({1, 1, 1, 1}, {7});
    auto larger = make_tensor({1, 1, 2, 3}, {1, 2, 3, 4, 5, 6});
    options = {2, 3, Resize2dCoordinates::half_pixel};
    gradient = resize2d_bilinear_backward(singleton.view(), larger.view(), options);
    require(gradient.has_value(), "Singleton input backward failed");
    check_values(gradient->view(), {1, 1, 1, 1}, {21});
}

void test_batches_and_channels() {
    auto input = make_tensor({2, 2, 1, 2}, {0, 0, 0, 0, 0, 0, 0, 0});
    auto upstream = make_tensor({2, 2, 1, 3}, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    Resize2dOptions options{1, 3, Resize2dCoordinates::align_corners};
    auto gradient = resize2d_bilinear_backward(input.view(), upstream.view(), options);
    require(gradient.has_value(), "Batch backward failed");
    check_values(gradient->view(), {2, 2, 1, 2}, {2, 4, 6.5f, 8.5f, 11, 13, 15.5f, 17.5f});
}

void test_errors() {
    auto input = make_tensor({1, 1, 2, 2}, {1, 2, 3, 4});
    auto upstream = make_tensor({1, 1, 1, 1}, {1});
    Resize2dOptions options{2, 2, Resize2dCoordinates::half_pixel};
    require(!resize2d_nearest_backward(input.view(), upstream.view(), options), "Shape mismatch accepted");
    options = {1, 1, Resize2dCoordinates::half_pixel};
    require(!resize2d_backward(input.view(), upstream.view(), options, static_cast<Resize2dMethod>(-1)),
            "Invalid method accepted");
    require(!resize2d_bilinear_backward(input.view(), upstream.view(), options, 1), "Byte limit ignored");
    std::stop_source source;
    source.request_stop();
    auto cancelled = resize2d_nearest_backward(input.view(), upstream.view(), options,
                                                default_max_bytes, source.get_token());
    require(!cancelled && cancelled.error().code == ErrorCode::cancelled, "Cancellation ignored");
}


void test_residual_and_actual_resize() {
    const float hi=std::numeric_limits<float>::max(),nan=std::numeric_limits<float>::quiet_NaN();
    auto singleton=make_tensor({1,1,1,1},{7});
    auto singleton_seed=make_tensor({1,1,1,3},{hi,1,-hi});
    Resize2dOptions o{1,3,Resize2dCoordinates::half_pixel};
    auto nearest=resize2d_nearest_backward(singleton.view(),singleton_seed.view(),o,4);
    auto linear=resize2d_bilinear_backward(singleton.view(),singleton_seed.view(),o,4);
    require(nearest&&linear,"singleton residual");
    check_values(nearest->view(),{1,1,1,1},{1});
    check_values(linear->view(),{1,1,1,1},{1});
    // Real half-pixel upsample, first three clamped outputs all contribute
    // to the first input; weighted seed is borrowed from strided storage.
    auto input=make_tensor({1,1,1,2},{7,9});
    o={1,12,Resize2dCoordinates::half_pixel};
    auto forward=resize2d_bilinear(input.view(),o);
    require(forward.has_value(),"actual bilinear resize");
    auto first=read_f32(forward->view(),Shape{0,0,0,0});require(first&&*first==7,"clamped first");
    auto backing=make_tensor({1,1,1,24},{hi,99,1,99,-hi,99,0,99,0,99,0,99,0,99,0,99,0,99,0,99,0,99,0,99});
    TensorView seed=backing.view();seed.layout.shape[3]=12;seed.layout.strides[3]*=2;
    auto gradient=resize2d_bilinear_backward(input.view(),seed,o,8);
    require(gradient.has_value(),"actual backward");
    check_values(gradient->view(),{1,1,1,2},{1,0});
    auto short_budget=resize2d_bilinear_backward(input.view(),seed,o,7);
    require(!short_budget&&short_budget.error().code==ErrorCode::allocation,"short output budget");
    require(gradient->view().storage.data()!=seed.storage.data(),"gradient aliases seed");
    require(write_f32(backing.view(),Shape{0,0,0,2},99).has_value(),"mutate seed");
    check_values(gradient->view(),{1,1,1,2},{1,0});
    // A sample with zero coefficient must not propagate a NaN into the
    // skipped input coordinate.
    auto one=make_tensor({1,1,1,1},{nan});o={1,1,Resize2dCoordinates::align_corners};
    auto border=resize2d_bilinear_backward(input.view(),one.view(),o);
    require(border.has_value(),"border backward");
    auto a=read_f32(border->view(),Shape{0,0,0,0}),b=read_f32(border->view(),Shape{0,0,0,1});
    require(a&&b&&std::isnan(*a)&&*b==0,"zero weight propagated NaN");
    std::puts("instrumentation: actual half-pixel resize and strided weighted VJP preserve residual, zero coefficients and independent output");
}
} // namespace

int main() {
    try {
        test_nearest();
        test_bilinear();
        test_single_output_and_singleton();
        test_batches_and_channels();
        test_errors();
        test_residual_and_actual_resize();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
