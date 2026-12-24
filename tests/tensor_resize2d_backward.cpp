// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/resize2d_backward.hpp>
#include <cmath>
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
    check_values(gradient->view(), {1, 1, 2, 2}, {5.25f, 9.75f, 18.75f, 23.25f});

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

} // namespace

int main() {
    try {
        test_nearest();
        test_bilinear();
        test_single_output_and_singleton();
        test_batches_and_channels();
        test_errors();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
