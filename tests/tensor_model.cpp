// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/model.hpp>
#include <cx/tensor/gguf_write.hpp>
#include <cx/tensor/half.hpp>
#include <array>
#include <limits>
#include <optional>
using namespace cx::tensor;
Result<DenseEmbeddingModel> classifier(DenseModelOptions options={}){
    return DenseEmbeddingModel::from_weights(
        tensor_test::make({3,2},{1,0,0,1,1,1}),
        tensor_test::make({2,2},{1,0,0,1}),
        std::optional<Tensor>{tensor_test::make({2},{0.5f,-0.5f})},options);
}
int main(){
    DenseModelOptions plain;plain.rms_normalize=false;auto model=classifier(plain);REQUIRE(model);
    REQUIRE(model->vocabulary_size()==3);REQUIRE(model->hidden_size()==2);REQUIRE(model->output_size()==2);
    const std::array<std::size_t,3> ids{0,2,1};auto batch=model->infer_tokens(ids);REQUIRE(batch);REQUIRE(batch->logits.shape()==Shape({3,2}));REQUIRE(batch->probabilities.shape()==Shape({3,2}));
    REQUIRE(tensor_test::at(batch->logits.view(),{0,0})==1.5f);REQUIRE(tensor_test::at(batch->logits.view(),{0,1})==-0.5f);
    REQUIRE(tensor_test::at(batch->logits.view(),{1,1})==0.5f);REQUIRE(tensor_test::at(batch->logits.view(),{2,0})==0.5f);
    REQUIRE(tensor_test::near(tensor_test::at(batch->probabilities.view(),{0,0}),1.0f/(1.0f+std::exp(-2.0f))));
    REQUIRE(tensor_test::at(batch->probabilities.view(),{2,0})==0.5f);
    auto input=tensor_test::make({2,3},{1,2,3,4,5,6});auto transposed=transpose(input.layout(),std::array<std::size_t,2>{1,0});REQUIRE(transposed);
    auto dense=model->infer_dense({*transposed,input.view().storage});REQUIRE(dense);REQUIRE(tensor_test::at(dense->logits.view(),{2,0})==3.5f);REQUIRE(tensor_test::at(dense->logits.view(),{2,1})==5.5f);
    auto empty=model->infer_tokens({});REQUIRE(empty);REQUIRE(empty->logits.shape()==Shape({0,2}));REQUIRE(empty->probabilities.view().storage.empty());
    std::optional<DenseModelOutput> survivor;
    {auto temporary=classifier(plain);REQUIRE(temporary);auto result=temporary->infer_tokens(Shape{2});REQUIRE(result);survivor.emplace(std::move(*result));}
    REQUIRE(tensor_test::at(survivor->logits.view(),{0,0})==1.5f);
    // Normalization is an explicit part of this small model, independently testable.
    DenseModelOptions normalized;normalized.epsilon=0;
    auto rms=DenseEmbeddingModel::from_weights(tensor_test::make({1,2},{3,4}),tensor_test::make({2,2},{1,0,0,1}),{},normalized);REQUIRE(rms);
    auto normalized_output=rms->infer_tokens(Shape{0});REQUIRE(normalized_output);const auto denominator=std::sqrt(12.5f);
    REQUIRE(tensor_test::near(tensor_test::at(normalized_output->logits.view(),{0,0}),3/denominator));
    REQUIRE(tensor_test::near(tensor_test::at(normalized_output->logits.view(),{0,1}),4/denominator));
    // Matrix orientation is selected, including the non-square case.
    DenseModelOptions hidden_rows=plain;hidden_rows.output_layout=DenseWeightLayout::hidden_rows;
    auto oriented=DenseEmbeddingModel::from_weights(tensor_test::make({1,2},{1,0}),tensor_test::make({2,3},{1,2,3,4,5,6}),{},hidden_rows);REQUIRE(oriented);
    auto oriented_output=oriented->infer_tokens(Shape{0});REQUIRE(oriented_output);REQUIRE(oriented_output->logits.shape()==Shape({1,3}));REQUIRE(tensor_test::at(oriented_output->logits.view(),{0,2})==3);
    // Explicit GGUF names, F16 conversion, and owning results after file release.
    auto embeddings=tensor_test::make({3,2},{1,0,0,1,1,1}),head=tensor_test::make({2,2},{1,0,0,1}),bias=tensor_test::make({2},{0.5f,-0.5f});
    auto half=convert_float(embeddings.view(),DType::f16);REQUIRE(half);
    auto image=write_gguf("cxdenseembedding",{{"embedding",half->view()},{"head",head.view()},{"bias",bias.view()}});REQUIRE(image);
    DenseModelNames names;names.embeddings="embedding";names.output="head";names.bias="bias";
    // Encoded f16 embeddings use 12 bytes but canonical f32 weights count 24.
    // Exact aggregate canonical budget is 24+16+8=48; reject one short.
    auto exact=plain;exact.max_weight_bytes=48;
    auto loaded=DenseEmbeddingModel::from_gguf(image->bytes(),names,exact);REQUIRE(loaded);
    auto short_budget=exact;--short_budget.max_weight_bytes;
    auto truncated_budget=DenseEmbeddingModel::from_gguf(image->bytes(),names,short_budget);
    REQUIRE(!truncated_budget&&truncated_budget.error().code==ErrorCode::allocation);
    REQUIRE(truncated_budget.error().message.find("Dense bias")!=std::string::npos);
    auto f16_budget=plain;f16_budget.max_weight_bytes=23;
    auto too_small=DenseEmbeddingModel::from_gguf(image->bytes(),names,f16_budget);
    REQUIRE(!too_small&&too_small.error().code==ErrorCode::allocation);
    REQUIRE(too_small.error().message.find("Embedding weights")!=std::string::npos);
    auto normalized_gguf=normalized;normalized_gguf.max_weight_bytes=48;
    auto loaded_rms=DenseEmbeddingModel::from_gguf(image->bytes(),names,normalized_gguf);
    REQUIRE(loaded_rms);
    auto missing=DenseEmbeddingModel::from_gguf(image->bytes(),{},plain);REQUIRE(!missing);REQUIRE(missing.error().code==ErrorCode::index);REQUIRE(missing.error().message.find("token_embd.weight")!=std::string::npos);
    auto bad_names=names;bad_names.bias="absent";REQUIRE(!DenseEmbeddingModel::from_gguf(image->bytes(),bad_names,plain));bad_names=names;bad_names.embeddings="";REQUIRE(!DenseEmbeddingModel::from_gguf(image->bytes(),bad_names,plain));
    auto tied_names=names;tied_names.output=tied_names.embeddings;tied_names.bias.reset();auto tied=DenseEmbeddingModel::from_gguf(image->bytes(),tied_names,plain);REQUIRE(tied);auto tied_output=tied->infer_tokens(Shape{2});REQUIRE(tied_output);REQUIRE(tied_output->logits.shape()==Shape({1,3}));REQUIRE(tensor_test::at(tied_output->logits.view(),{0,2})==2);
    image->clear();
    auto rms_batch=loaded_rms->infer_tokens(Shape{0,1});REQUIRE(rms_batch);
    REQUIRE(rms_batch->logits.shape()==Shape({2,2}));
    const float root2=std::sqrt(2.f);
    REQUIRE(tensor_test::near(tensor_test::at(rms_batch->logits.view(),{0,0}),root2+.5f));
    REQUIRE(tensor_test::near(tensor_test::at(rms_batch->logits.view(),{1,1}),root2-.5f));
    for(std::size_t r=0;r<2;++r)REQUIRE(tensor_test::near(tensor_test::at(rms_batch->probabilities.view(),{r,0})+tensor_test::at(rms_batch->probabilities.view(),{r,1}),1));
    REQUIRE(write_f32(rms_batch->logits.view(),Shape{0,0},999));
    auto reread=loaded_rms->infer_tokens(Shape{0});REQUIRE(reread);
    REQUIRE(tensor_test::near(tensor_test::at(reread->logits.view(),{0,0}),root2+.5f));
    auto after_release=loaded->infer_tokens(Shape{0});REQUIRE(after_release);REQUIRE(tensor_test::at(after_release->logits.view(),{0,0})==1.5f);
    // Typed input, naming, dimension and resource errors.
    auto bad_id=model->infer_tokens(Shape{3});REQUIRE(!bad_id);REQUIRE(bad_id.error().code==ErrorCode::index);
    auto wrong_width=tensor_test::make({1,3},{1,2,3});auto wrong=model->infer_dense(wrong_width.view());REQUIRE(!wrong);REQUIRE(wrong.error().code==ErrorCode::incompatible_shape);
    auto non_f32=Tensor::allocate(DType::i32,{1,2});REQUIRE(non_f32);auto dtype=model->infer_dense(non_f32->view());REQUIRE(!dtype);REQUIRE(dtype.error().code==ErrorCode::dtype);
    REQUIRE(!DenseEmbeddingModel::from_weights(tensor_test::make({3,2},{1,0,0,1,1,1}),tensor_test::make({2,3},{1,2,3,4,5,6}),{},plain));
    REQUIRE(!DenseEmbeddingModel::from_weights(tensor_test::make({3,2},{1,0,0,1,1,1}),tensor_test::make({2,2},{1,0,0,1}),std::optional<Tensor>{tensor_test::make({3},{1,2,3})},plain));
    auto small_weights=plain;small_weights.max_weight_bytes=47;auto weight_budget=classifier(small_weights);REQUIRE(!weight_budget);REQUIRE(weight_budget.error().code==ErrorCode::allocation);
    auto small_batch=plain;small_batch.max_batch=1;auto one=classifier(small_batch);REQUIRE(one);auto large_batch=one->infer_tokens(Shape{0,1});REQUIRE(!large_batch);REQUIRE(large_batch.error().code==ErrorCode::bounds);
    auto small_work=plain;small_work.max_working_bytes=16;auto bounded=classifier(small_work);REQUIRE(bounded);auto token_budget=bounded->infer_tokens(Shape{0});REQUIRE(!token_budget);REQUIRE(token_budget.error().code==ErrorCode::allocation);
    auto borrowed_row=tensor_test::make({1,2},{1,0});REQUIRE(bounded->infer_dense(borrowed_row.view()));
    auto bad_epsilon=normalized;bad_epsilon.epsilon=std::numeric_limits<float>::quiet_NaN();REQUIRE(!classifier(bad_epsilon));
}
