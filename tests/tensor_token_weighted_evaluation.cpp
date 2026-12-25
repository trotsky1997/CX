// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_graph_training.hpp>
#include <array>
#include <limits>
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
    auto data1=tensor_test::make({2,1,2},{2,0,0,0}),data2=tensor_test::make({2,3,2},{2,0,2,0,2,0,2,0,0,0,0,0});
    const std::array n1{NamedParameterNode{"bias",b1}},n2{NamedParameterNode{"bias",b2}};
    const std::array i1{InputBinding{x1,data1.view()}},i2{InputBinding{x2,data2.view()}};
    const std::array batches{NamedSequenceMicrobatch{g1,n1,i1,l1},NamedSequenceMicrobatch{g2,n2,i2,l2}};
    REQUIRE(accumulate_named_sequence_graph(state,g1,n1,i1,l1));
    auto before=take(state.accumulator.mean());
    auto report=take(evaluate_named_sequence_batches(std::as_const(state),batches));
    const auto loss1=std::log1p(std::exp(-2.0)),loss2=std::log1p(std::exp(2.0)),mean=(loss1+3*loss2)/4;
    REQUIRE(report.batches.size()==2 && report.batches[0].supervised_positions==1 && report.batches[1].supervised_positions==3);
    REQUIRE(report.supervised_positions==4 && std::abs(report.total_nll-4*mean)<1e-6 && std::abs(report.mean_nll-mean)<1e-6);
    REQUIRE(report.exp_mean_nll && std::abs(*report.exp_mean_nll-std::exp(mean))<1e-5);
    REQUIRE(std::abs(report.mean_nll-(loss1+loss2)/2)>.4);
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==1);
    std::stop_source stop;stop.request_stop();REQUIRE(!evaluate_named_sequence_batches(state,batches,stop.get_token()));
    REQUIRE(!evaluate_named_sequence_batches(state,std::array{batches[0],NamedSequenceMicrobatch{g1,n1,i1,zero}}));
    auto invalid_data=tensor_test::make({2,1,2},{std::numeric_limits<float>::infinity(),0,0,0});
    REQUIRE(!evaluate_named_sequence_batches(state,std::array{NamedSequenceMicrobatch{g1,n1,std::array{InputBinding{x1,invalid_data.view()}},l1}}));
    auto unchanged=take(state.accumulator.mean());REQUIRE(at(before[0].view(),0)==at(unchanged[0].view(),0) && at(before[0].view(),1)==at(unchanged[0].view(),1));
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.total_weight()==1 && at(state.optimizer.optimizers()[0].velocity(),0)==0);
    auto extreme=tensor_test::make({2,1,2},{-1000,1000,0,0});const std::array ei{InputBinding{x1,extreme.view()}};
    auto huge=take(evaluate_named_sequence_batches(state,std::array{NamedSequenceMicrobatch{g1,n1,ei,l1}}));
    REQUIRE(huge.mean_nll==2000 && !huge.exp_mean_nll);
    auto trained=take(run_named_sequence_training_step(state,std::array{batches[1]}));REQUIRE(trained.completed_steps==1 && trained.total_weight==4);
    auto after=take(evaluate_named_sequence_batches(state,batches));REQUIRE(after.mean_nll<report.mean_nll && state.optimizer.step_count()==1 && state.accumulator.total_weight()==0);
}
