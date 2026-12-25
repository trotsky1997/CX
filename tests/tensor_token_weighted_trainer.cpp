// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float at(TensorView t,std::size_t i){return take(read_f32(t,Shape{i}));}
int main(){
    std::vector<checkpoint::NamedTensor> p;p.emplace_back("bias",tensor_test::make({2},{0,0}));
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0}};
    auto state=take(create_named_momentum_training(std::move(p),cfg,OptimizerSchedule::constant(.1f)));
    const std::array<std::int64_t,2> short1{0,0},short2{0,1};
    const std::array<std::int64_t,1> empty{0};
    const std::array<std::int64_t,4> longrow{0,1,0,1};
    const std::array<std::span<const std::int64_t>,2> seq1{short1,empty},seq2{longrow,short2};
    TrainingBatchOptions opts;opts.vocab_size=2;
    auto batch1=make_training_batch(seq1,opts),batch2=make_training_batch(seq2,opts);
    Graph g1,g2;auto b1=take(g1.input(DType::f32,{2})),x1=take(g1.input(DType::f32,{2,1,2}));auto b2=take(g2.input(DType::f32,{2})),x2=take(g2.input(DType::f32,{2,3,2}));
    auto logits1=take(g1.operation(GraphOp::add,std::array{b1,x1})),logits2=take(g2.operation(GraphOp::add,std::array{b2,x2}));
    CrossEntropyOptions ignored;ignored.ignored_id=0;
    auto l1=take(g1.training_batch_cross_entropy(logits1,batch1)),l2=take(g2.training_batch_cross_entropy(logits2,batch2,ignored));
    auto zero=take(g1.training_batch_cross_entropy(logits1,batch1,ignored));
    REQUIRE(take(named_sequence_supervised_count(g1,l1))==1 && take(named_sequence_supervised_count(g2,l2))==3 && take(named_sequence_supervised_count(g1,zero))==0);
    auto data1=tensor_test::make({2,1,2},{0,0,0,0}),data2=take(Tensor::zeros(DType::f32,{2,3,2}));
    const std::array n1{NamedParameterNode{"bias",b1}},n2{NamedParameterNode{"bias",b2}};
    const std::array i1{InputBinding{x1,data1.view()}},i2{InputBinding{x2,data2.view()}};
    REQUIRE(accumulate_named_sequence_graph(state,g1,n1,i1,l1));
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    const std::array invalid{NamedSequenceMicrobatch{g2,n2,i2,l2},NamedSequenceMicrobatch{g1,n1,i1,zero}};
    REQUIRE(!run_named_sequence_training_step(state,invalid));
    REQUIRE(state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1 && state.optimizer.step_count()==0);
    auto means=take(state.accumulator.mean());REQUIRE(at(means[0].view(),0)==-.5f && at(means[0].view(),1)==.5f);
    const std::array pending{NamedSequenceMicrobatch{g2,n2,i2,l2}};
    std::stop_source stop;stop.request_stop();REQUIRE(!run_named_sequence_training_step(state,pending,{},stop.get_token()));
    REQUIRE(!run_named_sequence_training_step(state,pending,-1.0));
    REQUIRE(state.accumulator.total_weight()==1 && state.optimizer.step_count()==0 && at(state.parameters[0].tensor.view(),0)==0);
    auto receipt=take(run_named_sequence_training_step(state,pending));
    REQUIRE(receipt.completed_steps==1 && receipt.microbatches==2 && receipt.total_weight==4 && state.accumulator.total_weight()==0);
    REQUIRE(at(state.optimizer.optimizers()[0].velocity(),0)==.25f && at(state.optimizer.optimizers()[0].velocity(),1)==-.25f);
    REQUIRE(at(state.parameters[0].tensor.view(),0)==-.025f && at(state.parameters[0].tensor.view(),1)==.025f);
    auto next=take(run_named_sequence_training_step(state,std::array{NamedSequenceMicrobatch{g1,n1,i1,l1},NamedSequenceMicrobatch{g2,n2,i2,l2}}));
    REQUIRE(next.completed_steps==2 && next.microbatches==2 && next.total_weight==4);
    auto mutable_mask=take(g1.input(DType::u8,{2,1}));GraphParameters pp;pp.sequence_labels=batch1.labels;
    auto dynamic_loss=take(g1.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits1,mutable_mask},pp));
    REQUIRE(!named_sequence_supervised_count(g1,dynamic_loss));
}
