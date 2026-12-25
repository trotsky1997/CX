// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float at(TensorView t,std::size_t i){return take(read_f32(t,Shape{i}));}
std::vector<checkpoint::NamedTensor> params(){std::vector<checkpoint::NamedTensor> p;p.emplace_back("bias",tensor_test::make({2},{0,0}));return p;}
int main(){
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0}};
    const auto schedule=OptimizerSchedule::step(.1f,1,.5f);
    auto state=take(create_named_momentum_training(params(),cfg,schedule)),continuous=take(create_named_momentum_training(params(),cfg,schedule));
    const std::array<std::int64_t,2> short1{0,0},short2{0,1};const std::array<std::int64_t,1> empty{0};const std::array<std::int64_t,4> longrow{0,1,0,1};
    const std::array<std::span<const std::int64_t>,2> seq1{short1,empty},seq2{longrow,short2};
    TrainingBatchOptions opts;opts.vocab_size=2;
    auto batch1=make_training_batch(seq1,opts),batch2=make_training_batch(seq2,opts);
    Graph g1,g2;auto b1=take(g1.input(DType::f32,{2})),x1=take(g1.input(DType::f32,{2,1,2}));auto b2=take(g2.input(DType::f32,{2})),x2=take(g2.input(DType::f32,{2,3,2}));
    auto logits1=take(g1.operation(GraphOp::add,std::array{b1,x1})),logits2=take(g2.operation(GraphOp::add,std::array{b2,x2}));
    CrossEntropyOptions ignored;ignored.ignored_id=0;
    auto l1=take(g1.training_batch_cross_entropy(logits1,batch1)),l2=take(g2.training_batch_cross_entropy(logits2,batch2,ignored));
    auto zero=take(g1.training_batch_cross_entropy(logits1,batch1,ignored));
    auto data1=take(Tensor::zeros(DType::f32,{2,1,2})),data2=take(Tensor::zeros(DType::f32,{2,3,2}));
    const std::array n1{NamedParameterNode{"bias",b1}},n2{NamedParameterNode{"bias",b2}};
    const std::array i1{InputBinding{x1,data1.view()}},i2{InputBinding{x2,data2.view()}};
    const NamedSequenceMicrobatch a{g1,n1,i1,l1},b{g2,n2,i2,l2},bad{g1,n1,i1,zero};
    const std::array good{a,b,a},invalid{a,b,bad};
    REQUIRE(!run_named_sequence_epoch(state,good,0));
    std::stop_source stop;stop.request_stop();
    auto cancelled=take(run_named_sequence_epoch(state,good,2,{},stop.get_token()));
    REQUIRE(!cancelled.complete() && cancelled.next_microbatch==0 && cancelled.updates.empty() && cancelled.stopped && cancelled.stopped->code==ErrorCode::cancelled);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==0);
    auto interrupted=take(run_named_sequence_epoch(state,invalid,2));
    REQUIRE(!interrupted.complete() && interrupted.next_microbatch==2 && interrupted.input_microbatches==3 && interrupted.updates.size()==1 && interrupted.stopped);
    REQUIRE(interrupted.updates[0].completed_steps==1 && interrupted.updates[0].microbatches==2 && interrupted.updates[0].total_weight==4 && interrupted.updates[0].learning_rate==.1f);
    REQUIRE(state.optimizer.step_count()==1 && state.accumulator.microbatches()==0);
    REQUIRE(at(state.optimizer.optimizers()[0].velocity(),0)==.25f && at(state.parameters[0].tensor.view(),0)==-.025f);
    auto image=take(checkpoint_named_training(state));auto resumed=take(tc::load_accumulated_momentum_group(image.bytes(),cfg,schedule));
    auto tail=take(run_named_sequence_epoch(resumed,std::span<const NamedSequenceMicrobatch>(good).subspan(interrupted.next_microbatch),2));
    REQUIRE(tail.complete() && tail.next_microbatch==1 && tail.updates.size()==1 && tail.updates[0].completed_steps==2 && tail.updates[0].total_weight==1 && tail.updates[0].microbatches==1 && tail.updates[0].learning_rate==.05f);
    auto full=take(run_named_sequence_epoch(continuous,good,2));REQUIRE(full.complete() && full.next_microbatch==3 && full.updates.size()==2);
    REQUIRE(continuous.optimizer.step_count()==2 && resumed.optimizer.step_count()==2);
    for(std::size_t i=0;i<2;++i){REQUIRE(at(resumed.parameters[0].tensor.view(),i)==at(continuous.parameters[0].tensor.view(),i));REQUIRE(at(resumed.optimizer.optimizers()[0].velocity(),i)==at(continuous.optimizer.optimizers()[0].velocity(),i));}
    auto empty_report=take(run_named_sequence_epoch(resumed,std::span<const NamedSequenceMicrobatch>{},2));
    REQUIRE(empty_report.complete() && empty_report.updates.empty() && resumed.optimizer.step_count()==2);
}
