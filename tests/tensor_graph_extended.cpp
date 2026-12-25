#include <cx/tensor.hpp>
#include <cassert>
#include <cmath>
#include <array>
#include <limits>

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

    // Actual seeded graph bias VJP, independently checking accumulation.
    Graph bg;
    auto bx=bg.input(DType::f32,{1,1,1,3}),bw=bg.input(DType::f32,{1,1,1,1}),bb=bg.input(DType::f32,{1});
    assert(bx&&bw&&bb);
    auto bz=bg.operation(GraphOp::conv_transpose2d,std::array<NodeId,3>{*bx,*bw,*bb});assert(bz);
    auto bv=full({1,1,1,3},0), bweight=full({1,1,1,1},0), bias=full({1},0);
    auto bs=full({1,1,1,3},1);assert(bv&&bweight&&bias&&bs);
    assert(write_f32(bs->view(),Shape{0,0,0,0},1e10f));
    assert(write_f32(bs->view(),Shape{0,0,0,2},-1e10f));
    const std::array bbind{InputBinding{*bx,bv->view()},InputBinding{*bw,bweight->view()},InputBinding{*bb,bias->view()}};
    auto bgrad=differentiate_seeded(bg,bbind,*bz,bs->view(),std::array{*bx,*bw,*bb});
    assert(bgrad && *read_f32((*bgrad)[2].view(),Shape{0})==1);

    Graph gn;
    auto gx=gn.input(DType::f32,{1,1,1,2}), gs=gn.input(DType::f32,{1}), gb=gn.input(DType::f32,{1});
    assert(gx&&gs&&gb);
    GraphParameters gp;gp.groups=1;gp.epsilon=1;
    auto gy=gn.operation(GraphOp::group_norm,std::array{*gx,*gs,*gb},gp);assert(gy);
    auto gxs=full({1,1,1,2},1), gscale=full({1},2), gbias=full({1},0), gu=full({1,1,1,2},0);
    assert(gxs&&gscale&&gbias&&gu);
    assert(write_f32(gxs->view(),Shape{0,0,0,0},-1));
    assert(write_f32(gu->view(),Shape{0,0,0,0},3));
    assert(write_f32(gu->view(),Shape{0,0,0,1},-1));
    const std::array gbind{InputBinding{*gx,gxs->view()},InputBinding{*gs,gscale->view()},InputBinding{*gb,gbias->view()}};
    auto gg=differentiate_seeded(gn,gbind,*gy,gu->view(),std::array{*gx,*gs,*gb});assert(gg);
    assert(std::abs(*read_f32((*gg)[1].view(),Shape{0})+std::sqrt(8.0))<1e-5);
    assert(*read_f32((*gg)[2].view(),Shape{0})==2);
    assert(std::abs(*read_f32((*gg)[0].view(),Shape{0,0,0,0})-std::sqrt(2.0))<1e-5);
    assert(std::abs(*read_f32((*gg)[0].view(),Shape{0,0,0,1})+std::sqrt(2.0))<1e-5);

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

    params.training=true;
    auto active=dropout_graph.operation(GraphOp::dropout,std::array{*d},params);assert(active);
    auto both=dropout_graph.operation(GraphOp::add,std::array{*active,*active});assert(both);
    auto active_out=dropout_graph.execute(dropout_bindings,std::array{*active});assert(active_out);
    auto du=full({2},3);assert(du);
    auto dg=differentiate_seeded(dropout_graph,dropout_bindings,*both,du->view(),std::array{*d});assert(dg);
    for(std::size_t i=0;i<2;++i) {
        auto y=read_f32(active_out->front().view(),Shape{i});
        auto g=read_f32(dg->front().view(),Shape{i});
        assert(y&&g&&(*y==0||*y==8)&&*g==(*y==0?0:12));
    }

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

    Graph bn;
    auto nx=bn.input(DType::f32,{2,1}),ns=bn.input(DType::f32,{1}),nb=bn.input(DType::f32,{1});
    auto nm=bn.input(DType::f32,{1}),nv=bn.input(DType::f32,{1});assert(nx&&ns&&nb&&nm&&nv);
    GraphParameters np;np.epsilon=0;
    auto ny=bn.operation(GraphOp::batch_norm,std::array{*nx,*ns,*nb,*nm,*nv},np);assert(ny);
    auto in=full({2,1},1),scale2=full({1},2),bias2=full({1},0),mean2=full({1},1),var2=full({1},4),seed=full({2,1},2);
    assert(in&&scale2&&bias2&&mean2&&var2&&seed);
    assert(write_f32(in->view(),Shape{1,0},3));assert(write_f32(seed->view(),Shape{1,0},3));
    const std::array nbind{InputBinding{*nx,in->view()},InputBinding{*ns,scale2->view()},InputBinding{*nb,bias2->view()},InputBinding{*nm,mean2->view()},InputBinding{*nv,var2->view()}};
    auto ng=differentiate_seeded(bn,nbind,*ny,seed->view(),std::array{*nx,*ns,*nb,*nm,*nv});assert(ng);
    assert(*read_f32((*ng)[0].view(),Shape{0,0})==2&&*read_f32((*ng)[0].view(),Shape{1,0})==3);
    assert(*read_f32((*ng)[1].view(),Shape{0})==3&&*read_f32((*ng)[2].view(),Shape{0})==5);
    assert(*read_f32((*ng)[3].view(),Shape{0})==-5&&*read_f32((*ng)[4].view(),Shape{0})==-.75f);
    // Confirm failure with actual graph VJP even when dx itself remains finite.
    assert(write_f32(scale2->view(),Shape{0},0));
    assert(write_f32(seed->view(),Shape{0,0},std::numeric_limits<float>::max()));
    assert(write_f32(seed->view(),Shape{1,0},std::numeric_limits<float>::max()));
    auto overflow=differentiate_seeded(bn,nbind,*ny,seed->view(),std::array{*nb});
    assert(!overflow&&overflow.error().code==ErrorCode::overflow);

    Graph resize_graph;
    auto pixel=resize_graph.input(DType::f32,{1,1,1,1});assert(pixel);
    GraphParameters resize_params;resize_params.resize.output_h=2;resize_params.resize.output_w=3;
    auto enlarged=resize_graph.operation(GraphOp::resize_bilinear,std::array<NodeId,1>{*pixel},resize_params);
    assert(enlarged);
    auto nearest=resize_graph.operation(GraphOp::resize_nearest,std::array<NodeId,1>{*pixel},resize_params);assert(nearest);
    auto nearest_sum=resize_graph.operation(GraphOp::sum,std::array<NodeId,1>{*nearest});assert(nearest_sum);
    auto resize_sum=resize_graph.operation(GraphOp::sum,std::array<NodeId,1>{*enlarged});assert(resize_sum);
    auto initial=full({1,1,1,1},1);assert(initial);
    std::array<InputBinding,1> resize_bindings{{{*pixel,initial->view()}}};
    auto resized_grad=differentiate(resize_graph,resize_bindings,*resize_sum,std::array<NodeId,1>{*pixel});
    assert(resized_grad);
    assert(*read_f32(resized_grad->front().view(),Shape{0,0,0,0})==6);
    auto nearest_grad=differentiate(resize_graph,resize_bindings,*nearest_sum,std::array<NodeId,1>{*pixel});assert(nearest_grad);
    assert(*read_f32(nearest_grad->front().view(),Shape{0,0,0,0})==6);
}
