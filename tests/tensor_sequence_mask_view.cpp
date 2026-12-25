// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
int main(){
    auto logits=tensor_test::make({2,2,2},{0,0,0,0,0,0,0,0});
    auto mask=take(Tensor::zeros(DType::u8,{2,2}));
    // Physical [1,1,0,1]; transposed logical mask [1,0,1,1].
    mask.view().storage[0]=std::byte{1};mask.view().storage[1]=std::byte{1};mask.view().storage[3]=std::byte{1};
    auto layout=take(transpose(mask.layout(),Shape{1,0}));
    TensorView strided{layout,mask.view().storage};
    const std::array<std::size_t,4> labels{0,999,1,99};CrossEntropyOptions opts;opts.ignored_id=99;
    auto result=take(masked_sequence_cross_entropy_with_mask(logits.view(),labels,strided,opts));
    REQUIRE(result.supervised_positions==2 && result.gradient.shape()==Shape({2,2,2}) && tensor_test::near(result.value,std::log(2.f)));
    REQUIRE(tensor_test::at(result.gradient.view(),{0,0,0})==-.25f && tensor_test::at(result.gradient.view(),{1,0,0})==.25f);
    for(auto row:{Shape{0,1,0},Shape{0,1,1},Shape{1,1,0},Shape{1,1,1}})REQUIRE(take(read_f32(result.gradient.view(),row))==0);
    REQUIRE(!masked_sequence_cross_entropy_with_mask(logits.view(),labels,TensorView{layout,mask.view().storage.first(1)},opts));
    auto wrong=take(Tensor::zeros(DType::u8,{4}));REQUIRE(!masked_sequence_cross_entropy_with_mask(logits.view(),labels,wrong.view(),opts));
    mask.view().storage[2]=std::byte{2};auto bad=masked_sequence_cross_entropy_with_mask(logits.view(),labels,strided,opts);REQUIRE(!bad && bad.error().code==ErrorCode::invalid_data);
    mask.view().storage[2]=std::byte{1};auto bad_label=masked_sequence_cross_entropy_with_mask(logits.view(),labels,strided,opts);REQUIRE(!bad_label && bad_label.error().code==ErrorCode::index);
    REQUIRE(result.supervised_positions==2 && tensor_test::at(result.gradient.view(),{0,0,0})==-.25f);
    auto empty=take(Tensor::zeros(DType::u8,{2,2}));REQUIRE(!masked_sequence_cross_entropy_with_mask(logits.view(),labels,empty.view(),opts));
    opts.empty_policy=EmptyLossPolicy::zero;auto zero=take(masked_sequence_cross_entropy_with_mask(logits.view(),labels,empty.view(),opts));REQUIRE(zero.supervised_positions==0 && zero.value==0);
    // Actual ragged batch contract uses same owning mask, rejects invalid
    // input-ID metadata rather than trusting batch length alone.
    const std::array<std::int64_t,3> a{0,1,0};const std::array<std::int64_t,2> b{1,0};
    const std::array<std::span<const std::int64_t>,2> seq{a,b};auto batch=make_training_batch(seq,TrainingBatchOptions{.vocab_size=2});
    auto owned=take(masked_sequence_cross_entropy(logits.view(),batch));
    REQUIRE(owned.supervised_positions==3 && owned.gradient.shape()==Shape({2,2,2}));
    batch.input_ids=take(Tensor::zeros(DType::f32,{2,2}));
    auto invalid=masked_sequence_cross_entropy(logits.view(),batch);REQUIRE(!invalid && invalid.error().code==ErrorCode::invalid_shape);
    REQUIRE(owned.supervised_positions==3 && tensor_test::at(owned.gradient.view(),{1,1,0})==0);
}
