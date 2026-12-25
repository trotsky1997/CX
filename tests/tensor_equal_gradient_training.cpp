// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/gradient_accumulation.hpp>
#include <cx/tensor/optimizer.hpp>
#include <cx/tensor/checkpoint.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
template<class T,class E> T take(std::expected<T,E> r){REQUIRE(r);return std::move(*r);}
int main(){
    // Real scalar loss = sum(matmul(x,w)+broadcast b) across microbatches.
    Graph graph;auto x=take(graph.input(DType::f32,{1,1})),w=take(graph.input(DType::f32,{1,1})),b=take(graph.input(DType::f32,{}));
    auto product=take(graph.operation(GraphOp::matmul,std::array{x,w})),prediction=take(graph.operation(GraphOp::add,std::array{product,b})),loss=take(graph.operation(GraphOp::sum,std::array{prediction}));
    auto p=tensor_test::make({1,1},{1}),bias=tensor_test::make({}, {0}),large=tensor_test::make({1,1},{1e10f}),small=tensor_test::make({1,1},{1}),negative=tensor_test::make({1,1},{-1e10f});
    const std::array targets{w,b};
    auto bindings=[&](const Tensor& data){return std::array{InputBinding{x,data.view()},InputBinding{w,p.view()},InputBinding{b,bias.view()}};};
    GradientAccumulator accumulator;
    REQUIRE(accumulator.accumulate_graph(graph,bindings(large),loss,targets));
    REQUIRE(accumulator.accumulate_graph(graph,bindings(small),loss,targets));
    auto before=take(accumulator.mean());REQUIRE(accumulator.microbatches()==2);
    auto inf=tensor_test::make({1,1},{std::numeric_limits<float>::infinity()});
    REQUIRE(!accumulator.accumulate_graph(graph,bindings(inf),loss,targets));
    std::stop_source stop;stop.request_stop();auto cancelled=accumulator.accumulate_graph(graph,bindings(negative),loss,targets,stop.get_token());
    REQUIRE(!cancelled && cancelled.error().code==ErrorCode::cancelled && accumulator.microbatches()==2);
    auto unchanged=take(accumulator.mean());REQUIRE(tensor_test::at(unchanged[0].view(),{0,0})==tensor_test::at(before[0].view(),{0,0}));
    REQUIRE(accumulator.accumulate_graph(graph,bindings(negative),loss,targets));
    auto means=take(accumulator.mean());REQUIRE(accumulator.microbatches()==3 && tensor_test::at(means[0].view(),{0,0})==1.f/3 && take(read_f32(means[1].view(),{}))==1);
    auto updated=take(sgd(p.view(),means[0].view(),.3f)),updated_bias=take(sgd(bias.view(),means[1].view(),.3f));
    REQUIRE(tensor_test::near(tensor_test::at(updated.view(),{0,0}),.9f) && take(read_f32(updated_bias.view(),{}))==-.3f);
    auto image=take(checkpoint::save("1",std::vector<checkpoint::NamedTensorView>{{"weight",updated.view()},{"bias",updated_bias.view()}}));
    auto restored=take(checkpoint::load(image.bytes()));REQUIRE(restored.step=="1" && restored.tensors.size()==2);
    for(const auto& t:restored.tensors) { if(t.name=="weight")REQUIRE(tensor_test::at(t.tensor.view(),{0,0})==tensor_test::at(updated.view(),{0,0}));else REQUIRE(t.tensor.shape().empty() && take(read_f32(t.tensor.view(),{}))==-.3f);}
    accumulator.clear();REQUIRE(!accumulator.mean() && accumulator.microbatches()==0);
    auto max=tensor_test::make({1},{std::numeric_limits<float>::max()});
    const std::array<TensorView,1> values{max.view()};REQUIRE(accumulator.accumulate(values) && accumulator.accumulate(values));
    REQUIRE(tensor_test::at(take(accumulator.mean())[0].view(),{0})==std::numeric_limits<float>::max());
    REQUIRE(!accumulator.accumulate(values,stop.get_token()) && accumulator.microbatches()==2);
}
