#include "tensor_test.hpp"
#include <cx/tensor/activation.hpp>
#include <cmath>
#include <limits>
using namespace cx::tensor;

int main() {
    const auto inf = std::numeric_limits<float>::infinity();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    auto values = tensor_test::make({5}, {-inf, -1, 0, inf, nan});
    auto sigmoid = activate(values.view(), ActivationOp::sigmoid);
    REQUIRE(sigmoid);
    REQUIRE(tensor_test::at(sigmoid->view(), {0}) == 0);
    REQUIRE(tensor_test::at(sigmoid->view(), {2}) == 0.5f);
    REQUIRE(tensor_test::at(sigmoid->view(), {3}) == 1);
    REQUIRE(std::isnan(tensor_test::at(sigmoid->view(), {4})));

    for (auto op : {ActivationOp::silu, ActivationOp::gelu}) {
        auto output = activate(values.view(), op);
        REQUIRE(output);
        REQUIRE(tensor_test::at(output->view(), {0}) == 0);
        REQUIRE(std::signbit(tensor_test::at(output->view(), {0})));
        REQUIRE(std::isinf(tensor_test::at(output->view(), {3})));
    }
    auto tanh = activate(values.view(), ActivationOp::tanh);
    REQUIRE(tanh);
    REQUIRE(tensor_test::at(tanh->view(), {0}) == -1);
    REQUIRE(tensor_test::at(tanh->view(), {3}) == 1);
    REQUIRE(!activate(values.view(), static_cast<ActivationOp>(99)));
    REQUIRE(!activate(values.view(), ActivationOp::sigmoid, 4));

    auto relu_values = tensor_test::make({7}, {-inf, -3.0f, -0.0f, 0.0f, 2.5f, inf, nan});
    auto relu = activate(relu_values.view(), ActivationOp::relu);
    REQUIRE(relu);
    for (std::size_t i = 0; i < 4; ++i) {
        const float value = tensor_test::at(relu->view(), {i});
        REQUIRE(value == 0.0f);
        REQUIRE(!std::signbit(value));
    }
    REQUIRE(tensor_test::at(relu->view(), {4}) == 2.5f);
    REQUIRE(tensor_test::at(relu->view(), {5}) == inf);
    REQUIRE(std::isnan(tensor_test::at(relu->view(), {6})));
    REQUIRE(!activate(relu_values.view(), ActivationOp::relu, 4));

    const auto tail=tensor_test::make({3},{-10.0f,0.0f,10.0f});
    auto exact=activate(tail.view(),ActivationOp::gelu);
    REQUIRE(exact);
    constexpr float expected=-7.61985302416047e-23f;
    const auto negative=tensor_test::at(exact->view(),{0});
    REQUIRE(negative<0 && std::abs(negative/expected-1)<2e-6f);
    REQUIRE(tensor_test::at(exact->view(),{1})==0);
    REQUIRE(tensor_test::at(exact->view(),{2})==10);
}
