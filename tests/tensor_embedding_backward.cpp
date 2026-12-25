#include "../support/cx/tensor/embedding_backward.hpp"

#include <array>
#include <cx/tensor/nn.hpp>
#include <cx/tensor/ops.hpp>
#include <limits>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

Tensor make_gradient(Shape shape, const std::vector<float>& values) {
    auto tensor = Tensor::zeros(DType::f32, shape);
    require(tensor.has_value(), "gradient allocation failed");
    auto count = elements(shape);
    require(count && *count == values.size(), "invalid test gradient size");
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto index = index_from_linear(shape, i);
        require(write_f32(tensor->view(), index, values[i]).has_value(), "gradient write failed");
    }
    return std::move(*tensor);
}

void check_table(const Tensor& tensor, const Shape& shape, const std::vector<float>& expected) {
    require(tensor.dtype() == DType::f32, "wrong result dtype");
    require(tensor.shape() == shape, "wrong result shape");
    auto count = elements(shape);
    require(count && *count == expected.size(), "invalid expected size");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        auto value = read_f32(tensor.view(), index_from_linear(shape, i));
        require(value && *value == expected[i], "wrong gradient value");
    }
}

void test_duplicates_and_padding() {
    auto gradient = make_gradient({2, 2, 2}, {1, 2, 3, 4, 5, 6, 7, 8});
    Indices indices{{2, 2}, {2, 0, 2, 1}};
    auto result = embedding_backward(indices, gradient.view(), 4);
    require(result.has_value(), "duplicate accumulation failed");
    check_table(*result, {4, 2}, {3, 4, 7, 8, 6, 8, 0, 0});
    auto padded = embedding_backward(indices, gradient.view(), 4, 2);
    require(padded.has_value(), "padding accumulation failed");
    check_table(*padded, {4, 2}, {3, 4, 7, 8, 0, 0, 0, 0});
    auto unchanged = read_f32(gradient.view(), Shape{1, 0, 1});
    require(unchanged && *unchanged == 6, "input gradient was modified");
}

void test_unique_and_strided() {
    auto gradient = make_gradient({2, 3}, {1, 2, 3, 4, 5, 6});
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed = transpose(gradient.layout(), permutation);
    require(transposed.has_value(), "transpose failed");
    TensorView view{*transposed, static_cast<TensorView>(gradient.view()).storage};
    Indices indices{{3}, {3, 0, 2}};
    auto result = embedding_backward(indices, view, 4);
    require(result.has_value(), "strided accumulation failed");
    check_table(*result, {4, 2}, {2, 5, 0, 0, 3, 6, 1, 4});
}

void test_bounds_and_shapes() {
    auto gradient = make_gradient({2, 2}, {1, 2, 3, 4});
    for (std::int64_t bad : {-1, 3}) {
        auto result = embedding_backward(Indices{{2}, {0, bad}}, gradient.view(), 3);
        require(!result && result.error().code == ErrorCode::index, "invalid token accepted");
    }
    auto padding = embedding_backward(Indices{{2}, {0, 1}}, gradient.view(), 3, 3);
    require(!padding && padding.error().code == ErrorCode::index, "invalid padding accepted");
    auto count = embedding_backward(Indices{{2}, {0}}, gradient.view(), 3);
    require(!count && count.error().code == ErrorCode::invalid_shape, "invalid index count accepted");
    auto shape = embedding_backward(Indices{{1}, {0}}, gradient.view(), 3);
    require(!shape && shape.error().code == ErrorCode::incompatible_shape, "invalid token shape accepted");
    auto limited = embedding_backward(Indices{{2}, {0, 1}}, gradient.view(), 3, std::nullopt, 1);
    require(!limited, "allocation limit ignored");
}

void test_empty_and_scalar() {
    auto empty = make_gradient({0, 2}, {});
    auto result = embedding_backward(Indices{{0}, {}}, empty.view(), 2);
    require(result.has_value(), "empty token gradient failed");
    check_table(*result, {2, 2}, {0, 0, 0, 0});
    auto scalar = make_gradient({2}, {4, 7});
    auto single = embedding_backward(Indices{{}, {1}}, scalar.view(), 2);
    require(single.has_value(), "scalar token failed");
    check_table(*single, {2, 2}, {0, 0, 4, 7});
}


void test_repeated_token_precision() {
    const float hi=std::numeric_limits<float>::max(), inf=std::numeric_limits<float>::infinity();
    Indices repeated{{4},{1,0,1,1}};
    auto grad=make_gradient({4,2},{hi,-hi,100,200,1,2,-hi,hi});
    auto accumulated=embedding_backward(repeated,grad.view(),3,0,24);
    require(accumulated.has_value(),"repeated precise gradient");
    check_table(*accumulated,{3,2},{0,0,1,2,0,0});
    auto opposing=make_gradient({3,1},{inf,1,-inf});
    auto nan=embedding_backward(Indices{{3},{1,1,1}},opposing.view(),2);
    require(nan.has_value(),"nonfinite accumulation");
    auto value=read_f32(nan->view(),Shape{1,0});require(value&&std::isnan(*value),"opposing infinity gradient");
    // Actual lookup -> weighted gradient -> embedding backward. Forward
    // retains repeated tokens independently; actual output weights produce
    // extreme cancellation with the padding row excluded.
    auto table=make_gradient({3,2},{1,1,1,1,3,4});
    std::array<std::size_t,4> ids{1,0,1,1};
    auto gathered=embedding(table.view(),ids);require(gathered.has_value(),"genuine forward embedding");
    auto weights=make_gradient({2,4},{hi,100,1,-hi,-hi,200,2,hi});
    auto strided=transpose(weights.layout(),std::array<std::size_t,2>{1,0});require(strided.has_value(),"strided weights");
    auto upstream=binary(BinaryOp::mul,gathered->view(),{*strided,weights.view().storage});
    require(upstream.has_value(),"actual weighted token output");
    auto result=embedding_backward(repeated,upstream->view(),3,0,24);
    require(result.has_value(),"actual backward");
    check_table(*result,{3,2},{0,0,1,2,0,0});
    auto insufficient=embedding_backward(repeated,upstream->view(),3,0,23);
    require(!insufficient&&insufficient.error().code==ErrorCode::allocation,"exact output budget");
    require(result->view().storage.data()!=upstream->view().storage.data(),"gradient must own storage");
    require(write_f32(upstream->view(),Shape{2,0},42).has_value(),"mutate source");
    check_table(*result,{3,2},{0,0,1,2,0,0});
    check_table(table,{3,2},{1,1,1,1,3,4});
    std::cout<<"instrumentation: actual repeated-token lookup/weighted/backward retains residual and padding zero, owns gradient" << '\n';
}
} // namespace

int main() {
    test_duplicates_and_padding();
    test_unique_and_strided();
    test_bounds_and_shapes();
    test_empty_and_scalar();
    test_repeated_token_precision();
    return 0;
}
