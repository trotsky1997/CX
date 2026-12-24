// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/dapo_policy_objective.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
int main() {
    auto current=tensor_test::make({2,2},{0.0f,std::log(2.0f),std::log(0.5f),
        std::numeric_limits<float>::quiet_NaN()});
    auto old=tensor_test::make({2,2},{0,0,0,0});
    const std::array<double,2> advantages{1,-1};
    const std::array<std::uint8_t,4> mask{1,1,1,0};
    auto result=dapo_policy_objective(current.view(),old.view(),advantages,mask,
        DapoPolicyOptions{.low=0.2,.high=0.3,.normalization_tokens=6});
    REQUIRE(result);
    REQUIRE(result->active_tokens==3 && result->clipped_tokens==2);
    REQUIRE(std::abs(result->loss-(-1.0-1.3+0.8)/6)<1e-6);
    REQUIRE(std::abs(result->min_ratio-0.5)<1e-6 && std::abs(result->max_ratio-2.0)<1e-6);
    REQUIRE(tensor_test::near(tensor_test::at(result->dlogp.view(),{0,0}),-1.0f/6));
    REQUIRE(tensor_test::at(result->dlogp.view(),{0,1})==0);
    REQUIRE(tensor_test::at(result->dlogp.view(),{1,0})==0);
    REQUIRE(tensor_test::at(result->dlogp.view(),{1,1})==0);
    REQUIRE(!dapo_policy_objective(current.view(),old.view(),advantages,mask,
        DapoPolicyOptions{.normalization_tokens=2}));
    const std::array<std::uint8_t,4> none{};
    auto empty=dapo_policy_objective(current.view(),old.view(),advantages,none);
    REQUIRE(empty && empty->active_tokens==0 && empty->loss==0);
}
