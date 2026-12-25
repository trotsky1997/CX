// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_sequence_resume_io.hpp>
#include <filesystem>
#include <array>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float at(TensorView t,std::size_t i){return take(read_f32(t,Shape{i}));}
std::vector<checkpoint::NamedTensor> params(){std::vector<checkpoint::NamedTensor> p;p.emplace_back("bias",tensor_test::make({2},{0,0}));return p;}
struct Root { std::filesystem::path p;Root(){for(unsigned i=0;;++i){p=std::filesystem::temp_directory_path()/("cx-sequence-resume-file-"+std::to_string(i));std::error_code ec;if(std::filesystem::create_directory(p,ec))break;REQUIRE(ec==std::errc::file_exists);}}~Root(){std::error_code ec;std::filesystem::remove_all(p,ec);}cx::Path path(std::string_view leaf)const{return take(cx::Path::native(p/std::string(leaf)));}};
int main(){
    Root root;auto target=root.path("cursor.gguf");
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
    auto saved=take(save_named_sequence_resume_file(target,state,cursor));
    REQUIRE(saved.committed() && saved.accepted_bytes()==std::filesystem::file_size(target.native()));
    NamedTrainingFileLoadOptions limit;limit.max_image_bytes=1;
    auto bounded=load_named_sequence_resume_file(target,cursor.dataset_id,3,cfg,schedule,limit);
    REQUIRE(!bounded && std::holds_alternative<cx::fs::ContentError>(bounded.error()));
    auto wrong_id=load_named_sequence_resume_file(target,"different",3,cfg,schedule);
    REQUIRE(!wrong_id && std::holds_alternative<checkpoint::Error>(wrong_id.error()));
    REQUIRE(!load_named_sequence_resume_file(target,cursor.dataset_id,4,cfg,schedule));
    auto stale=cursor;stale.completed_steps=0;
    auto failed=save_named_sequence_resume_file(target,state,stale);
    REQUIRE(!failed && std::holds_alternative<checkpoint::Error>(failed.error()));
    auto absent=save_named_sequence_resume_file(root.path("absent/cursor.gguf"),state,cursor);
    REQUIRE(!absent && std::holds_alternative<cx::fs::AtomicWriteError>(absent.error()));
    REQUIRE(state.optimizer.step_count()==1 && cursor.next_microbatch==2);
    auto recovered=take(load_named_sequence_resume_file(target,cursor.dataset_id,3,cfg,schedule));
    REQUIRE(recovered.cursor.next_microbatch==2 && recovered.cursor.completed_steps==1 && recovered.trainer.optimizer.step_count()==1);
    auto report=take(run_named_sequence_epoch_from_cursor(recovered.trainer,recovered.cursor,recovered.cursor.dataset_id,good));
    REQUIRE(report.complete() && report.updates.size()==1 && recovered.cursor.next_microbatch==3 && recovered.cursor.completed_steps==2 && report.updates[0].learning_rate==.05f);
    REQUIRE(take(run_named_sequence_epoch(continuous,good,2)).complete());
    for(std::size_t i=0;i<2;++i){REQUIRE(at(recovered.trainer.parameters[0].tensor.view(),i)==at(continuous.parameters[0].tensor.view(),i));REQUIRE(at(recovered.trainer.optimizer.optimizers()[0].velocity(),i)==at(continuous.optimizer.optimizers()[0].velocity(),i));}
    auto completed=take(save_named_sequence_resume_file(target,recovered.trainer,recovered.cursor));
    REQUIRE(completed.committed());
    auto final=take(load_named_sequence_resume_file(target,cursor.dataset_id,3,cfg,schedule));
    REQUIRE(final.cursor.next_microbatch==3 && final.cursor.completed_steps==2 && final.trainer.optimizer.step_count()==2);
    // A syntactically valid cursor changing the actual persisted trainer step
    // must fail at the combined loader, not at the next training invocation.
    GgufWriteOptions forged;
    forged.string_metadata={{"cx.training.sequence_cursor.format","cx.training.sequence_cursor/1"},
        {"cx.training.sequence_cursor.dataset_id",cursor.dataset_id},{"cx.training.sequence_cursor.total","3"},
        {"cx.training.sequence_cursor.next","0"},{"cx.training.sequence_cursor.step","0"},{"cx.training.sequence_cursor.window","2"}};
    auto inconsistent=take(checkpoint_named_training(final.trainer,forged));
    auto wrong=root.path("inconsistent.gguf");REQUIRE(take(cx::fs::write_atomic(wrong,inconsistent)).committed());
    auto mismatch=load_named_sequence_resume_file(wrong,cursor.dataset_id,3,cfg,schedule);
    REQUIRE(!mismatch && std::holds_alternative<checkpoint::Error>(mismatch.error()));
}
