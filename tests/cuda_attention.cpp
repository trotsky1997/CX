// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/cuda_attention.hpp>
#include <limits>
using namespace cx::tensor;

int main() {
    auto devices = cuda_device_count();
    if (!devices) return 1;
    if (!*devices) return 77;
    auto q = tensor_test::make({2,1},{1,1});
    auto k = tensor_test::make({2,1},{1,1});
    auto v = tensor_test::make({2,1},{4,8});
    AttentionOptions options;
    options.causal = true;
    auto answer = cuda_scaled_dot_product_attention(q.view(), k.view(), v.view(), options);
    REQUIRE(answer);
    REQUIRE(answer->shape() == (Shape{2,1}));
    REQUIRE(tensor_test::near(tensor_test::at(answer->view(), {0,0}),4));
    REQUIRE(tensor_test::near(tensor_test::at(answer->view(), {1,0}),6));
    auto masked = tensor_test::make({1,2},{-std::numeric_limits<float>::infinity(),
                                             -std::numeric_limits<float>::infinity()});
    options.additive_mask = masked.view();
    auto zero = cuda_scaled_dot_product_attention(q.view(), k.view(), v.view(),options);
    REQUIRE(zero);
    REQUIRE(tensor_test::at(zero->view(),{0,0}) == 0);
    REQUIRE(tensor_test::at(zero->view(),{1,0}) == 0);
    auto bq=tensor_test::make({2,1,1},{1,1});
    auto bk=tensor_test::make({2,3,1},{1,1,1,1,1,1});
    auto bv=tensor_test::make({2,3,1},{2,4,8,10,20,40});
    auto mask=tensor_test::make({1,3},{0,0,-std::numeric_limits<float>::infinity()});
    options.causal_offset=1; options.additive_mask=mask.view();
    auto batched=cuda_scaled_dot_product_attention(bq.view(),bk.view(),bv.view(),options);
    REQUIRE(batched && batched->shape()==(Shape{2,1,1}));
    REQUIRE(tensor_test::near(tensor_test::at(batched->view(),{0,0,0}),3));
    REQUIRE(tensor_test::near(tensor_test::at(batched->view(),{1,0,0}),15));
    auto qd = CudaTensor::from_view(q.view());
    auto kd = CudaTensor::from_view(k.view());
    auto vd = CudaTensor::from_view(v.view());
    REQUIRE(qd && kd && vd);
    auto resident = cuda_scaled_dot_product_attention(*qd,*kd,*vd);
    REQUIRE(resident);
    auto output = resident->download();
    REQUIRE(output);
    REQUIRE(tensor_test::near(tensor_test::at(output->view(),{0,0}),6));
}
