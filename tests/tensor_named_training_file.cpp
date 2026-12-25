// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/named_training_io.hpp>
#include <array>
#include <filesystem>
using namespace cx::tensor;
namespace tc=training_checkpoint;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
float scalar(TensorView t){return take(read_f32(t,{}));}
struct Root {
    std::filesystem::path p;
    Root(){for(unsigned i=0;;++i){p=std::filesystem::temp_directory_path()/("cx-named-training-file-"+std::to_string(i));std::error_code ec;if(std::filesystem::create_directory(p,ec))break;REQUIRE(ec==std::errc::file_exists);}}
    ~Root(){std::error_code ec;std::filesystem::remove_all(p,ec);}
    cx::Path path(std::string_view leaf)const{return take(cx::Path::native(p/std::string(leaf)));}
};
int main(){
    Root root;auto target=root.path("model.gguf");
    std::vector<checkpoint::NamedTensor> p;p.emplace_back("weight",tensor_test::make({}, {2}));p.emplace_back("bias",tensor_test::make({}, {1}));
    const std::array cfg{tc::MomentumGroupEntryConfig{"bias",.1f,0,0},tc::MomentumGroupEntryConfig{"weight",.1f,0,0}};
    const auto schedule=OptimizerSchedule::constant(.1f);
    auto state=take(create_named_momentum_training(std::move(p),cfg,schedule));
    Graph graph;auto w=take(graph.input(DType::f32,{})),b=take(graph.input(DType::f32,{})),x=take(graph.input(DType::f32,{}));
    auto prod=take(graph.operation(GraphOp::mul,std::array{w,x})),pred=take(graph.operation(GraphOp::add,std::array{prod,b})),loss=take(graph.operation(GraphOp::mul,std::array{pred,pred}));
    auto xv=tensor_test::make({}, {1});const std::array nodes{NamedParameterNode{"weight",w},NamedParameterNode{"bias",b}};
    REQUIRE(accumulate_named_graph(state,graph,nodes,std::array{InputBinding{x,xv.view()}},loss,3));
    auto report=take(save_named_training_file(target,state));REQUIRE(report.committed() && report.accepted_bytes()>0);
    REQUIRE(report.accepted_bytes()==std::filesystem::file_size(target.native()));
    auto restored=take(load_named_training_file(target,cfg,schedule));REQUIRE(restored.optimizer.step_count()==0 && restored.accumulator.microbatches()==1 && restored.accumulator.total_weight()==3);
    REQUIRE(scalar(take(restored.accumulator.mean())[0].view())==6);
    NamedTrainingFileLoadOptions limit;limit.max_image_bytes=1;auto bounded=load_named_training_file(target,cfg,schedule,limit);
    REQUIRE(!bounded && std::holds_alternative<cx::fs::ContentError>(bounded.error()));
    limit={};limit.tensor_limits.max_entries=1;auto parsed=load_named_training_file(target,cfg,schedule,limit);
    REQUIRE(!parsed && std::holds_alternative<checkpoint::Error>(parsed.error()));
    auto missing=load_named_training_file(root.path("missing"),cfg,schedule);REQUIRE(!missing && std::holds_alternative<cx::fs::ContentError>(missing.error()));
    // Serialization failure does not touch the earlier committed file.
    const auto name=state.parameters[1].name;state.parameters[1].name=state.parameters[0].name;
    auto rejected=save_named_training_file(target,state);REQUIRE(!rejected && std::holds_alternative<checkpoint::Error>(rejected.error()));
    state.parameters[1].name=name;
    auto old=take(load_named_training_file(target,cfg,schedule));REQUIRE(old.accumulator.total_weight()==3 && old.optimizer.step_count()==0);
    auto fs_failure=save_named_training_file(root.path("not-created/sub.gguf"),state);
    REQUIRE(!fs_failure && std::holds_alternative<cx::fs::AtomicWriteError>(fs_failure.error()));
    REQUIRE(state.optimizer.step_count()==0 && state.accumulator.microbatches()==1 && state.accumulator.total_weight()==3);
    auto step=take(apply_named_accumulated_gradients(state));auto resumed=take(apply_named_accumulated_gradients(restored));
    REQUIRE(step.completed_steps==1 && resumed.completed_steps==1 && scalar(state.parameters[0].tensor.view())==scalar(restored.parameters[0].tensor.view()));
    auto second=take(save_named_training_file(target,state));REQUIRE(second.committed() && second.accepted_bytes()==std::filesystem::file_size(target.native()));
    auto latest=take(load_named_training_file(target,cfg,schedule));REQUIRE(latest.optimizer.step_count()==1 && latest.accumulator.microbatches()==0);
}
