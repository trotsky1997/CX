// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/tensor.hpp>
#include <array>
#include <cassert>
#include <cmath>

int main() {
    using namespace cx::tensor;
    auto q=Tensor::allocate(DType::f32,{1,1,1,1});
    auto k=Tensor::allocate(DType::f32,{1,1,2,1});
    auto v=Tensor::allocate(DType::f32,{1,1,2,1});
    auto m=Tensor::allocate(DType::f32,{2});
    assert(q && k && v && m);
    assert(write_f32(q->view(),Shape{0,0,0,0},0));
    assert(write_f32(k->view(),Shape{0,0,0,0},1));
    assert(write_f32(k->view(),Shape{0,0,1,0},2));
    assert(write_f32(v->view(),Shape{0,0,0,0},3));
    assert(write_f32(v->view(),Shape{0,0,1,0},5));
    assert(write_f32(m->view(),Shape{0},0));
    assert(write_f32(m->view(),Shape{1},0));

    Graph graph;
    auto qid=graph.input(DType::f32,q->shape());
    auto kid=graph.input(DType::f32,k->shape());
    auto vid=graph.input(DType::f32,v->shape());
    auto mid=graph.input(DType::f32,m->shape());
    assert(qid && kid && vid && mid);
    const std::array ids{*qid,*kid,*vid,*mid};
    auto attention=graph.operation(GraphOp::multihead_attention,ids);
    assert(attention);
    auto loss=graph.operation(GraphOp::sum,std::array<NodeId,1>{*attention});
    assert(loss);
    const std::array bindings{InputBinding{*qid,q->view()},InputBinding{*kid,k->view()},
                              InputBinding{*vid,v->view()},InputBinding{*mid,m->view()}};
    auto gradients=differentiate(graph,bindings,*loss,ids);
    assert(gradients && gradients->size()==4);
    const auto dq=read_f32((*gradients)[0].view(),Shape{0,0,0,0});
    const auto dk=read_f32((*gradients)[1].view(),Shape{0,0,1,0});
    const auto dv=read_f32((*gradients)[2].view(),Shape{0,0,0,0});
    const auto dm0=read_f32((*gradients)[3].view(),Shape{0});
    const auto dm1=read_f32((*gradients)[3].view(),Shape{1});
    assert(dq && dk && dv && dm0 && dm1);
    assert(std::abs(*dq-0.5f)<1e-5f && std::abs(*dk)<1e-5f);
    assert(std::abs(*dv-0.5f)<1e-5f);
    assert(std::abs(*dm0+0.5f)<1e-5f && std::abs(*dm1-0.5f)<1e-5f);
}
