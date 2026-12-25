// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_sequence_resume.hpp>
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
    Graph graph;auto b=take(graph.input(DType::f32,{2})),x=take(graph.input(DType::f32,{1,1,2}));
    auto logits=take(graph.operation(GraphOp::add,std::array{b,x}));
    const std::array<std::int64_t,2> seq0{0,0},seq1{0,1};const std::array<std::span<const std::int64_t>,1> s0{seq0},s1{seq1};
    TrainingBatchOptions options;options.vocab_size=2;
    auto batch0=make_training_batch(s0,options),batch1=make_training_batch(s1,options);
    auto l0=take(graph.training_batch_cross_entropy(logits,batch0)),l1=take(graph.training_batch_cross_entropy(logits,batch1));
    CrossEntropyOptions ignored;ignored.ignored_id=0;auto zero=take(graph.training_batch_cross_entropy(logits,batch0,ignored));
    auto data=take(Tensor::zeros(DType::f32,{1,1,2}));const std::array nodes{NamedParameterNode{"bias",b}};const std::array inputs{InputBinding{x,data.view()}};
    const NamedSequenceMicrobatch a{graph,nodes,inputs,l0},c{graph,nodes,inputs,l1},bad{graph,nodes,inputs,zero};
    const std::array good{a,c,c},invalid{a,c,bad};NamedSequenceCursor cursor{"ordered-data/v1",3,0,0,2};
    auto bad_dataset=run_named_sequence_epoch_from_cursor(state,cursor,"different",invalid);REQUIRE(!bad_dataset && cursor.next_microbatch==0 && state.optimizer.step_count()==0);
    auto stopped=take(run_named_sequence_epoch_from_cursor(state,cursor,cursor.dataset_id,invalid));
    REQUIRE(!stopped.complete() && cursor.next_microbatch==2 && cursor.completed_steps==1 && state.optimizer.step_count()==1);
    auto saved=take(checkpoint_named_sequence_cursor(state,cursor));
    REQUIRE(!read_named_sequence_cursor(saved.bytes(),"different",3));REQUIRE(!read_named_sequence_cursor(saved.bytes(),cursor.dataset_id,4));
    auto ordinary=take(checkpoint_named_training(state));REQUIRE(!read_named_sequence_cursor(ordinary.bytes(),cursor.dataset_id,3));
    auto stale=cursor;stale.completed_steps=0;REQUIRE(!checkpoint_named_sequence_cursor(state,stale));
    GgufWriteOptions injected;injected.string_metadata.push_back({"cx.training.sequence_cursor.next","0"});REQUIRE(!checkpoint_named_sequence_cursor(state,cursor,injected));
    auto recovered=take(read_named_sequence_cursor(saved.bytes(),cursor.dataset_id,3));
    auto restored=take(tc::load_accumulated_momentum_group(saved.bytes(),cfg,schedule));
    REQUIRE(recovered.next_microbatch==2 && recovered.completed_steps==1 && recovered.microbatches_per_update==2 && restored.optimizer.step_count()==1);
    auto report=take(run_named_sequence_epoch_from_cursor(restored,recovered,recovered.dataset_id,good));
    REQUIRE(report.complete() && report.updates.size()==1 && recovered.next_microbatch==3 && recovered.completed_steps==2 && report.updates[0].learning_rate==.05f);
    REQUIRE(take(run_named_sequence_epoch(continuous,good,2)).complete());
    for(std::size_t i=0;i<2;++i){REQUIRE(at(restored.parameters[0].tensor.view(),i)==at(continuous.parameters[0].tensor.view(),i));REQUIRE(at(restored.optimizer.optimizers()[0].velocity(),i)==at(continuous.optimizer.optimizers()[0].velocity(),i));}
    auto completed=take(checkpoint_named_sequence_cursor(restored,recovered));
    auto final_cursor=take(read_named_sequence_cursor(completed.bytes(),cursor.dataset_id,3));REQUIRE(final_cursor.next_microbatch==3 && final_cursor.completed_steps==2);
}
