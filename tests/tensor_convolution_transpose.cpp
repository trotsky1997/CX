#include <cx/tensor/convolution_transpose.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::abort();
    }
}

template<class T>
T take(Result<T> result) {
    require(result.has_value(), "Unexpected tensor error");
    return std::move(*result);
}

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto tensor = take(Tensor::allocate(DType::f32, std::move(shape)));
    auto view = tensor.view();
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto index = index_from_linear(view.shape(), i);
        require(write_f32(view, index, values[i]).has_value(), "Tensor write failed");
    }
    return tensor;
}

void check_values(const Tensor& tensor, const Shape& shape, std::span<const float> expected) {
    require(tensor.shape() == shape, "Unexpected output shape");
    auto view = tensor.view();
    for (std::size_t i = 0; i < expected.size(); ++i) {
        auto index = index_from_linear(shape, i);
        auto value = take(read_f32(view, index));
        require(std::fabs(value - expected[i]) < 1e-5f, "Unexpected output value");
    }
}

void overlap_and_bias() {
    const std::array<float, 2> input_values{1, 2};
    const std::array<float, 2> weight_values{3, 4};
    const std::array<float, 1> bias_values{1};
    auto input = make_tensor({1, 1, 1, 2}, input_values);
    auto weights = make_tensor({1, 1, 1, 2}, weight_values);
    auto bias = make_tensor({1}, bias_values);
    auto result = take(conv_transpose2d(input.view(), weights.view(), {}, bias.view()));
    const std::array<float, 3> expected{4, 11, 9};
    check_values(result, {1, 1, 1, 3}, expected);
}

void groups_and_stride() {
    const std::array<float, 4> input_values{1, 2, 3, 4};
    const std::array<float, 4> weight_values{2, 5, 7, 11};
    auto input = make_tensor({1, 2, 1, 2}, input_values);
    auto weights = make_tensor({2, 2, 1, 1}, weight_values);
    ConvTranspose2DOptions o;
    o.groups = 2;
    o.stride = {1, 2};
    o.output_padding = {0, 1};
    auto result = take(conv_transpose2d(input.view(), weights.view(), o));
    const std::array<float, 16> expected{2, 0, 4, 0, 5, 0, 10, 0,
                                         21, 0, 28, 0, 33, 0, 44, 0};
    check_values(result, {1, 4, 1, 4}, expected);
}

void dilation_and_asymmetric_padding() {
    const std::array<float, 2> input_values{2, 3};
    const std::array<float, 2> weight_values{5, 7};
    auto input = make_tensor({1, 1, 1, 2}, input_values);
    auto weights = make_tensor({1, 1, 1, 2}, weight_values);
    ConvTranspose2DOptions o;
    o.stride = {1, 2};
    o.dilation = {1, 2};
    o.padding = {0, 0, 1, 0};
    auto result = take(conv_transpose2d(input.view(), weights.view(), o));
    const std::array<float, 4> expected{0, 29, 0, 21};
    check_values(result, {1, 1, 1, 4}, expected);
}

void strided_view() {
    const std::array<float, 4> input_values{1, 99, 2, 99};
    const std::array<float, 1> weight_values{3};
    auto storage = make_tensor({1, 1, 1, 4}, input_values);
    auto weights = make_tensor({1, 1, 1, 1}, weight_values);
    TensorView input = storage.view();
    input.layout.shape[3] = 2;
    input.layout.strides[3] *= 2;
    auto result = take(conv_transpose2d(input, weights.view()));
    const std::array<float, 2> expected{3, 6};
    check_values(result, {1, 1, 1, 2}, expected);
}

void invalid_parameters() {
    const Shape input{1, 2, 2, 2};
    const Shape weights{2, 1, 2, 2};
    ConvTranspose2DOptions o;
    o.groups = 0;
    require(!conv_transpose2d_shape(input, weights, o), "Zero groups accepted");
    o.groups = 3;
    require(!conv_transpose2d_shape(input, weights, o), "Invalid groups accepted");
    o = {};
    o.stride.h = 0;
    require(!conv_transpose2d_shape(input, weights, o), "Zero stride accepted");
    o = {};
    o.dilation.w = 0;
    require(!conv_transpose2d_shape(input, weights, o), "Zero dilation accepted");
    o = {};
    o.output_padding.w = 1;
    require(!conv_transpose2d_shape(input, weights, o), "Invalid output padding accepted");
    o = {};
    o.padding.top = 100;
    require(!conv_transpose2d_shape(input, weights, o), "Excessive padding accepted");
    require(!conv_transpose2d_shape({1, 2, 2}, weights), "Invalid rank accepted");
    require(!conv_transpose2d_shape(input, {1, 1, 2, 2}), "Invalid weight channels accepted");
    o = {};
    o.stride.h = std::numeric_limits<std::size_t>::max();
    require(!conv_transpose2d_shape({1, 2, 3, 2}, weights, o), "Extent overflow accepted");
}

void invalid_data_and_limit() {
    const std::array<float, 1> values{2};
    const std::array<float, 2> bad_bias_values{1, 2};
    auto input = make_tensor({1, 1, 1, 1}, values);
    auto weights = make_tensor({1, 1, 1, 1}, values);
    auto bad_bias = make_tensor({2}, bad_bias_values);
    require(!conv_transpose2d(input.view(), weights.view(), {}, bad_bias.view()), "Invalid bias accepted");
    TensorView short_view = input.view();
    short_view.layout.offset = short_view.storage.size();
    require(!conv_transpose2d(short_view, weights.view()), "Out-of-bounds input accepted");
    TensorView wrong_type = input.view();
    wrong_type.layout.dtype = static_cast<DType>(-1);
    require(!conv_transpose2d(wrong_type, weights.view()), "Invalid dtype accepted");
    ConvTranspose2DOptions o;
    o.max_bytes = sizeof(float) - 1;
    require(!conv_transpose2d(input.view(), weights.view(), o), "Allocation limit ignored");
}

} // namespace

int main() {
    overlap_and_bias();
    groups_and_stride();
    dilation_and_asymmetric_padding();
    strided_view();
    invalid_parameters();
    invalid_data_and_limit();
}
