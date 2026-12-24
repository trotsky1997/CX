#include <cx/tensor.hpp>
#include <cassert>
#include <cmath>
#include <array>

using namespace cx::tensor;
int main() {
    Graph graph;
    auto x=graph.input(DType::f32,{1,1,2,2});
    auto w=graph.input(DType::f32,{1,1,1,1});
    assert(x&&w);
    GraphParameters conv;
    auto z=graph.operation(GraphOp::conv_transpose2d,std::array<NodeId,2>{*x,*w},conv);
    assert(z);
    auto loss=graph.operation(GraphOp::sum,std::array<NodeId,1>{*z});assert(loss);
    auto input=full({1,1,2,2},3),weights=full({1,1,1,1},2);assert(input&&weights);
    std::array<InputBinding,2> bindings{{{*x,input->view()},{*w,weights->view()}}};
    auto forward=graph.execute(bindings,std::array<NodeId,1>{*z});assert(forward);
    const std::array<std::size_t,4> index{0,0,1,1};
    auto value=read_f32(forward->front().view(),index);assert(value&&*value==6);
    auto grads=differentiate(graph,bindings,*loss,std::array<NodeId,2>{*x,*w});assert(grads);
    auto input_grad=read_f32((*grads)[0].view(),index);
    auto weight_grad=read_f32((*grads)[1].view(),std::array<std::size_t,4>{0,0,0,0});
    assert(input_grad&&*input_grad==2 && weight_grad&&*weight_grad==12);

    Graph dropout_graph;
    auto d=dropout_graph.input(DType::f32,{2});assert(d);
    GraphParameters params;params.dropout_rate=0.5;params.training=false;params.seed=42;
    auto dropped=dropout_graph.operation(GraphOp::dropout,std::array<NodeId,1>{*d},params);assert(dropped);
    auto sum=dropout_graph.operation(GraphOp::sum,std::array<NodeId,1>{*dropped});assert(sum);
    auto values=full({2},4);assert(values);
    std::array<InputBinding,1> dropout_bindings{{{*d,values->view()}}};
    auto result=dropout_graph.execute(dropout_bindings,std::array<NodeId,1>{*sum});assert(result);
    auto scalar=read_f32(result->front().view(),{});assert(scalar&&*scalar==8);
    auto gradient=differentiate(dropout_graph,dropout_bindings,*sum,std::array<NodeId,1>{*d});
    assert(gradient);
    auto first=read_f32(gradient->front().view(),std::array<std::size_t,1>{0});
    assert(first&&*first==1);

    Graph contraction;
    auto a=contraction.input(DType::f32,{2,3});
    auto b=contraction.input(DType::f32,{3,1});
    assert(a&&b);
    GraphParameters dot_params;dot_params.axes_a={1};dot_params.axes_b={0};
    auto dot=contraction.operation(GraphOp::tensordot,std::array<NodeId,2>{*a,*b},dot_params);
    assert(dot);
    auto dot_sum=contraction.operation(GraphOp::sum,std::array<NodeId,1>{*dot});assert(dot_sum);
    auto ta=full({2,3},2),tb=full({3,1},4);assert(ta&&tb);
    std::array<InputBinding,2> dot_bindings{{{*a,ta->view()},{*b,tb->view()}}};
    auto dot_grad=differentiate(contraction,dot_bindings,*dot_sum,std::array<NodeId,2>{*a,*b});
    assert(dot_grad);
    assert(*read_f32((*dot_grad)[0].view(),Shape{1,2})==4);
    assert(*read_f32((*dot_grad)[1].view(),Shape{2,0})==4);

    Graph resize_graph;
    auto pixel=resize_graph.input(DType::f32,{1,1,1,1});assert(pixel);
    GraphParameters resize_params;resize_params.resize.output_h=2;resize_params.resize.output_w=3;
    auto enlarged=resize_graph.operation(GraphOp::resize_bilinear,std::array<NodeId,1>{*pixel},resize_params);
    assert(enlarged);
    auto resize_sum=resize_graph.operation(GraphOp::sum,std::array<NodeId,1>{*enlarged});assert(resize_sum);
    auto initial=full({1,1,1,1},1);assert(initial);
    std::array<InputBinding,1> resize_bindings{{{*pixel,initial->view()}}};
    auto resized_grad=differentiate(resize_graph,resize_bindings,*resize_sum,std::array<NodeId,1>{*pixel});
    assert(resized_grad);
    assert(*read_f32(resized_grad->front().view(),Shape{0,0,0,0})==6);
}
