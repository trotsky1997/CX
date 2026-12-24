// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <array>
using namespace cx::tensor;
int main() {
    auto logits = tensor_test::make({2,2,2},{0,0,0,0,0,0,0,0});
    const std::array<std::size_t,4> labels{1,9,0,9};
    const std::array<std::uint8_t,4> mask{1,0,1,0};
    auto loss = masked_sequence_cross_entropy(logits.view(), labels, mask);
    REQUIRE(loss);
    REQUIRE(loss->supervised_positions==2);
    REQUIRE(tensor_test::near(loss->value,std::log(2.0f)));
    REQUIRE(loss->gradient.shape()==(Shape{2,2,2}));
    REQUIRE(tensor_test::near(tensor_test::at(loss->gradient.view(),{0,0,0}),0.25f));
    REQUIRE(tensor_test::near(tensor_test::at(loss->gradient.view(),{0,0,1}),-0.25f));
    REQUIRE(tensor_test::at(loss->gradient.view(),{1,1,0})==0);
    REQUIRE(!masked_sequence_cross_entropy(logits.view(),labels));
    const std::array<std::uint8_t,4> empty{};
    CrossEntropyOptions options;
    options.empty_policy=EmptyLossPolicy::zero;
    auto zero=masked_sequence_cross_entropy(logits.view(),labels,empty,options);
    REQUIRE(zero && zero->supervised_positions==0 && zero->value==0);
    const std::array<std::int64_t,3> a{0,1,0};
    const std::array<std::int64_t,2> b{1,0};
    const std::array<std::span<const std::int64_t>,2> sequences{std::span(a),std::span(b)};
    auto batch=make_training_batch(sequences,TrainingBatchOptions{.vocab_size=2});
    auto batched=masked_sequence_cross_entropy(logits.view(),batch);
    REQUIRE(batched && batched->supervised_positions==3);
    REQUIRE(tensor_test::near(batched->value,std::log(2.0f)));
    REQUIRE(tensor_test::at(batched->gradient.view(),{1,1,1})==0);
}
