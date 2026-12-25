#include <cx/tensor/convolution.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>

using namespace cx::tensor;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "tensor_convolution: %s\n", message);
        std::abort();
    }
}

Tensor make_tensor(Shape shape, std::span<const float> values) {
    auto t = Tensor::allocate(DType::f32, shape);
    check(t.has_value(), "allocate");
    auto count = elements(shape);
    check(count && *count == values.size(), "value count");
    for (std::size_t i=0; i<values.size(); ++i) {
        auto index = index_from_linear(shape, i);
        check(write_f32(t->view(), index, values[i]).has_value(), "write");
    }
    return std::move(*t);
}

void expect(TensorView t, const Shape& shape, std::span<const float> values) {
    check(t.shape() == shape, "output shape");
    auto count = elements(shape);
    check(count && *count == values.size(), "output count");
    for (std::size_t i=0; i<values.size(); ++i) {
        auto index = index_from_linear(shape, i);
        auto v = read_f32(t, index);
        check(v && (*v == values[i] || (std::isnan(*v) && std::isnan(values[i]))), "output value");
    }
}

void convolution_tests() {
    constexpr std::array<float, 9> data{1,2,3,4,5,6,7,8,9};
    constexpr std::array<float, 4> kernel{1,0,0,-1};
    auto input = make_tensor({1,1,3,3}, data);
    auto weights = make_tensor({1,1,2,2}, kernel);
    auto out = conv2d(input.view(), weights.view());
    check(out.has_value(), "convolution");
    constexpr std::array<float, 4> expected{-4,-4,-4,-4};
    expect(out->view(), {1,1,2,2}, expected);

    constexpr std::array<float, 1> bias_data{2};
    auto bias = make_tensor({1}, bias_data);
    auto biased = conv2d(input.view(), weights.view(), {}, TensorView(bias.view()));
    check(biased.has_value(), "biased convolution");
    constexpr std::array<float, 4> biased_expected{-2,-2,-2,-2};
    expect(biased->view(), {1,1,2,2}, biased_expected);

    Conv2DOptions dilated;
    dilated.dilation = {2,2};
    auto spaced = conv2d(input.view(), weights.view(), dilated);
    check(spaced.has_value(), "dilated convolution");
    constexpr std::array<float, 1> spaced_expected{-8};
    expect(spaced->view(), {1,1,1,1}, spaced_expected);

    constexpr std::array<float, 8> grouped_data{1,2,3,4,5,6,7,8};
    constexpr std::array<float, 2> grouped_weights{2,3};
    auto gi = make_tensor({1,2,2,2}, grouped_data);
    auto gw = make_tensor({2,1,1,1}, grouped_weights);
    Conv2DOptions grouped;
    grouped.groups = 2;
    grouped.stride = {2,2};
    auto go = conv2d(gi.view(), gw.view(), grouped);
    check(go.has_value(), "grouped convolution");
    constexpr std::array<float, 2> grouped_expected{2,15};
    expect(go->view(), {1,2,1,1}, grouped_expected);

    auto transposed = transpose(input.layout(), std::array<std::size_t,4>{0,1,3,2});
    check(transposed.has_value(), "transpose");
    TensorView strided{*transposed, input.view().storage};
    constexpr std::array<float, 2> horizontal{1,2};
    auto hw = make_tensor({1,1,1,2}, horizontal);
    auto so = conv2d(strided, hw.view());
    check(so.has_value(), "strided convolution");
    constexpr std::array<float, 6> strided_expected{9,18,12,21,15,24};
    expect(so->view(), {1,1,3,2}, strided_expected);

    Conv2DOptions padded;
    padded.padding = {1,0,1,0};
    padded.stride = {2,2};
    auto po = conv2d(input.view(), hw.view(), padded);
    check(po.has_value(), "padded convolution");
    constexpr std::array<float, 4> padded_expected{0,0,8,17};
    expect(po->view(), {1,1,2,2}, padded_expected);

    auto empty = conv2d_shape({1,1,1,1}, {1,1,2,2});
    check(empty && *empty == Shape({1,1,0,0}), "empty convolution shape");
    auto tiny = make_tensor({1,1,1,1}, bias_data);
    auto eo = conv2d(tiny.view(), weights.view());
    check(eo && eo->shape() == Shape({1,1,0,0}), "empty convolution");
    grouped.groups = 3;
    check(!conv2d(gi.view(), gw.view(), grouped), "invalid groups");
    check(!conv2d(input.view(), weights.view(), {}, TensorView(gw.view())), "invalid bias shape");
    check(!conv2d_shape({1,2}, {1,1,1,1}), "invalid rank");
}

void pooling_tests() {
    constexpr std::array<float, 4> data{1,2,3,4};
    auto input = make_tensor({1,1,2,2}, data);
    Pool2DOptions o;
    o.kernel = {2,2};
    o.padding = {1,0,1,0};
    auto maximum = max_pool2d(input.view(), o);
    check(maximum.has_value(), "max pool");
    constexpr std::array<float, 4> max_expected{1,2,3,4};
    expect(maximum->view(), {1,1,2,2}, max_expected);
    auto valid = average_pool2d(input.view(), o, AverageDivisor::valid_elements);
    auto full = average_pool2d(input.view(), o, AverageDivisor::full_kernel);
    check(valid && full, "average pool");
    constexpr std::array<float, 4> valid_expected{1,1.5f,2,2.5f};
    constexpr std::array<float, 4> full_expected{0.25f,0.75f,1,2.5f};
    expect(valid->view(), {1,1,2,2}, valid_expected);
    expect(full->view(), {1,1,2,2}, full_expected);

    Pool2DOptions outside;
    outside.padding = {2,0,0,0};
    auto m = max_pool2d(input.view(), outside);
    auto a = average_pool2d(input.view(), outside, AverageDivisor::valid_elements);
    check(m && a, "padding-only windows");
    constexpr float inf = std::numeric_limits<float>::infinity();
    constexpr std::array<float, 8> m_expected{-inf,-inf,-inf,-inf,1,2,3,4};
    constexpr std::array<float, 8> a_expected{0,0,0,0,1,2,3,4};
    expect(m->view(), {1,1,4,2}, m_expected);
    expect(a->view(), {1,1,4,2}, a_expected);

    constexpr std::array<float, 9> grid{1,2,3,4,5,6,7,8,9};
    auto big = make_tensor({1,1,3,3}, grid);
    Pool2DOptions dilated;
    dilated.kernel = {2,2};
    dilated.dilation = {2,2};
    auto d = average_pool2d(big.view(), dilated, AverageDivisor::valid_elements);
    check(d.has_value(), "dilated pool");
    constexpr std::array<float, 1> d_expected{5};
    expect(d->view(), {1,1,1,1}, d_expected);

    Pool2DOptions zero;
    zero.kernel = {3,3};
    auto z = max_pool2d(input.view(), zero);
    check(z && z->shape() == Shape({1,1,0,0}), "empty pooling output");
    zero.stride.h = 0;
    check(!pool2d_shape(input.shape(), zero), "zero stride");
    zero.stride.h = 1;
    zero.dilation.w = 0;
    check(!pool2d_shape(input.shape(), zero), "zero dilation");
    Pool2DOptions overflow;
    overflow.padding.left = std::numeric_limits<std::size_t>::max();
    auto bad = pool2d_shape(input.shape(), overflow);
    check(!bad && bad.error().code == ErrorCode::overflow, "padding overflow");
    check(!average_pool2d(input.view(), o, static_cast<AverageDivisor>(99)), "invalid divisor");
}

void view_error_tests() {
    constexpr std::array<float, 1> data{1};
    auto input = make_tensor({1,1,1,1}, data);
    auto wrong = input.view();
    wrong.layout.dtype = DType::i32;
    auto dtype_error = max_pool2d(wrong, {});
    check(!dtype_error && dtype_error.error().code == ErrorCode::dtype, "dtype error");
    auto invalid = input.view();
    invalid.layout.offset = invalid.storage.size();
    auto bounds_error = max_pool2d(invalid, {});
    check(!bounds_error && bounds_error.error().code == ErrorCode::bounds, "bounds error");
}


void spatial_precision_and_instrumentation() {
    const float hi=std::numeric_limits<float>::max();
    const std::array<float,3> values{hi,1,-hi}, kernel{2,1,2};
    auto input=make_tensor({1,1,1,3},values);
    auto weights=make_tensor({1,1,1,3},kernel);
    auto conv=conv2d(input.view(),weights.view());check(conv.has_value(),"finite convolution");
    expect(conv->view(),{1,1,1,1},std::array<float,1>{1});
    Pool2DOptions p;p.kernel={1,3};
    auto avg=average_pool2d(input.view(),p,AverageDivisor::valid_elements);
    check(avg.has_value(),"finite average");expect(avg->view(),{1,1,1,1},std::array<float,1>{1.f/3});
    auto maximal=make_tensor({1,1,1,3},std::array<float,3>{hi,hi,hi});
    auto high_avg=average_pool2d(maximal.view(),p,AverageDivisor::valid_elements);
    check(high_avg.has_value(),"finite mean extreme");expect(high_avg->view(),{1,1,1,1},std::array<float,1>{hi});
    // Actual strided source used by convolution/pooling, preserving bias
    // and valid/full kernel divisor while padding is excluded from data.
    auto backing=make_tensor({1,1,1,6},std::array<float,6>{hi,99,1,99,-hi,99});
    TensorView view=backing.view();view.layout.shape[3]=3;view.layout.strides[3]*=2;
    auto bias=make_tensor({1},std::array<float,1>{3});
    auto owned=conv2d(view,weights.view(),{},bias.view());check(owned.has_value(),"strided conv");
    expect(owned->view(),{1,1,1,1},std::array<float,1>{4});
    p.kernel={1,4};p.padding={0,0,1,0};
    auto valid=average_pool2d(view,p,AverageDivisor::valid_elements),full=average_pool2d(view,p,AverageDivisor::full_kernel);
    check(valid&&full,"strided avg divisors");
    expect(valid->view(),{1,1,1,1},std::array<float,1>{1.f/3});
    expect(full->view(),{1,1,1,1},std::array<float,1>{.25f});
    auto maximum=max_pool2d(view,p);check(maximum.has_value(),"max unchanged");
    expect(maximum->view(),{1,1,1,1},std::array<float,1>{hi});
    check(owned->view().storage.data()!=view.storage.data(),"conv output aliases source");
    check(valid->view().storage.data()!=view.storage.data(),"pool output aliases source");
    check(write_f32(backing.view(),Shape{0,0,0,2},99).has_value(),"source mutation");
    expect(owned->view(),{1,1,1,1},std::array<float,1>{4});
    expect(valid->view(),{1,1,1,1},std::array<float,1>{1.f/3});
    std::puts("instrumentation: actual strided convolution and both average-pool divisors preserve finite residual and independent output storage");
}
} // namespace

int main() {
    convolution_tests();
    pooling_tests();
    view_error_tests();
    spatial_precision_and_instrumentation();
}
