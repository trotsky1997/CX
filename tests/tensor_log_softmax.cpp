// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/log_softmax.hpp>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

#include <cassert>
#include <cstring>

using namespace cx::tensor;

namespace {

Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    std::vector<std::byte> bytes(values.size() * sizeof(float));
    std::size_t offset = 0;
    for (float value : values) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
        offset += sizeof(value);
    }
    auto result = Tensor::from_bytes(
        DType::f32, std::move(shape), cx::Bytes(bytes.data(), bytes.size()));
    assert(result.has_value());
    return std::move(*result);
}

float at(TensorView tensor, std::initializer_list<std::size_t> index) {
    auto value = read_f32(tensor, std::span<const std::size_t>(
        index.begin(), index.size()));
    assert(value.has_value());
    return *value;
}

} // namespace

static void test_1() {
    auto input = make_tensor({2, 3}, {10000.0f, 10001.0f, 9999.0f,
                                      -10000.0f, -9999.0f, -10001.0f});
    auto output = log_softmax(input.view(), 1);
    assert(output.has_value());
    const double log_sum = std::log(1.0 + std::exp(-1.0) + std::exp(-2.0));
    assert(std::abs(at(output->view(), {0, 0}) -
                   static_cast<float>(-1.0 - log_sum)) < 1e-5f);
    assert(std::abs(at(output->view(), {0, 1}) -
                   static_cast<float>(-log_sum)) < 1e-5f);
    assert(std::abs(at(output->view(), {1, 0}) -
                   static_cast<float>(-1.0 - log_sum)) < 1e-5f);
}

static void test_2() {
    const float inf = std::numeric_limits<float>::infinity();
    auto positive = make_tensor({1, 4}, {inf, 2.0f, inf, -3.0f});
    auto positive_result = log_softmax(positive.view(), 1);
    assert(positive_result.has_value());
    assert(std::abs(at(positive_result->view(), {0, 0}) + std::log(2.0f)) < 1e-6f);
    assert(std::isinf(at(positive_result->view(), {0, 1})));
    assert(at(positive_result->view(), {0, 1}) < 0.0f);
    assert(std::abs(at(positive_result->view(), {0, 2}) + std::log(2.0f)) < 1e-6f);

    auto negative = make_tensor({1, 2}, {-inf, -inf});
    auto negative_result = log_softmax(negative.view(), 1);
    assert(negative_result.has_value());
    assert(std::abs(at(negative_result->view(), {0, 0}) + std::log(2.0f)) < 1e-6f);
    assert(std::abs(at(negative_result->view(), {0, 1}) + std::log(2.0f)) < 1e-6f);

    auto nan_input = make_tensor({1, 2}, {0.0f, std::numeric_limits<float>::quiet_NaN()});
    auto nan_result = log_softmax(nan_input.view(), 1);
    assert(nan_result.has_value());
    assert(std::isnan(at(nan_result->view(), {0, 0})));
    assert(std::isnan(at(nan_result->view(), {0, 1})));
}

static void test_3() {
    auto storage = make_tensor({2, 4}, {1.0f, 99.0f, 2.0f, 99.0f,
                                        3.0f, 99.0f, 4.0f, 99.0f});
    Layout strided = storage.layout();
    strided.shape = {2, 2};
    strided.strides = {4 * sizeof(float), 2 * sizeof(float)};
    TensorView view{strided, storage.view().storage};
    auto result = log_softmax(view, 1);
    assert(result.has_value());
    assert(std::abs(at(result->view(), {0, 0}) -
                   static_cast<float>(-1.3132617)) < 1e-5f);
    assert(std::abs(at(result->view(), {0, 1}) -
                   static_cast<float>(-0.3132617)) < 1e-5f);
    assert(std::abs(at(result->view(), {1, 0}) -
                   static_cast<float>(-1.3132617)) < 1e-5f);
}

static void test_4() {
    auto input = make_tensor({3, 3}, {-0.2f, -1.2f, -2.2f,
                                      -1.0f, -0.5f, -2.0f,
                                      -0.1f, -0.2f, -2.0f});
    const std::size_t labels[] = {0, 1, 99};
    NegativeLogLikelihoodOptions options;
    options.ignored_id = 99;
    auto result = negative_log_likelihood(input.view(), labels, options);
    assert(result.has_value());
    assert(std::abs(result->value - 0.35f) < 1e-6f);
    assert(at(result->gradient.view(), {0, 0}) == -0.5f);
    assert(at(result->gradient.view(), {0, 1}) == 0.0f);
    assert(at(result->gradient.view(), {1, 1}) == -0.5f);
    assert(at(result->gradient.view(), {2, 0}) == 0.0f);
    assert(at(result->gradient.view(), {2, 1}) == 0.0f);
    assert(at(result->gradient.view(), {2, 2}) == 0.0f);
}

static void test_5() {
    auto input = make_tensor({2, 2}, {-0.1f, -2.4f, -1.5f, -0.2f});
    const std::size_t out_of_range[] = {0, 2};
    assert(!negative_log_likelihood(input.view(), out_of_range).has_value());

    const std::size_t all_ignored[] = {7, 7};
    NegativeLogLikelihoodOptions zero_options;
    zero_options.ignored_id = 7;
    zero_options.empty_policy = EmptyNegativeLogLikelihoodPolicy::zero;
    auto zero = negative_log_likelihood(input.view(), all_ignored, zero_options);
    assert(zero.has_value());
    assert(zero->value == 0.0f);
    for (std::size_t row = 0; row < 2; ++row)
        for (std::size_t column = 0; column < 2; ++column)
            assert(at(zero->gradient.view(), {row, column}) == 0.0f);

    NegativeLogLikelihoodOptions error_options;
    error_options.ignored_id = 7;
    assert(!negative_log_likelihood(input.view(), all_ignored, error_options).has_value());
}

static void test_6() {
    auto rank_one = make_tensor({2}, {-0.1f, -0.2f});
    const std::size_t labels[] = {0, 1};
    assert(!negative_log_likelihood(rank_one.view(), labels).has_value());

    auto rank_two = make_tensor({2, 2}, {-0.1f, -2.4f, -1.5f, -0.2f});
    const std::size_t one_label[] = {0};
    assert(!negative_log_likelihood(rank_two.view(), one_label).has_value());
}

static void test_confident_tail() {
    auto input=make_tensor({2,2},{0,-40,0,0});
    auto result=log_softmax(input.view(),1);assert(result);
    const double expected=-std::log1p(std::exp(-40.0));
    const float actual=at(result->view(),{0,0});
    assert(actual<0&&std::abs(actual/expected-1)<1e-6);
    assert(std::abs(at(result->view(),{1,0})+std::log(2.f))<1e-6);
}

int main() {
    test_confident_tail();
    test_1();
    test_2();
    test_3();
    test_4();
    test_5();
    test_6();
}
