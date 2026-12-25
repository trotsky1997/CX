// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <vector>
#ifdef CX_TENSOR_MODULE_SIDE
import cx.tensor;
#else
#include <cx/tensor.hpp>
#endif
using namespace cx::tensor;
namespace {
Tensor make(Shape shape,std::initializer_list<float> values) {
    auto t=Tensor::zeros(DType::f32,shape);assert(t);
    std::size_t i=0;
    for(float v:values)assert(write_f32(t->view(),index_from_linear(shape,i++),v));
    return std::move(*t);
}
void expect(const Tensor& t,Shape shape,std::initializer_list<double> values) {
    assert(t.shape()==shape&&t.dtype()==DType::f32);
    std::size_t i=0;
    for(double v:values)assert(std::abs(*read_f32(t.view(),index_from_linear(shape,i++))-v)<1e-5);
}
}
int main() {
    auto x=make({1,1,1,4},{1,99,3,99}),dy=make({1,1,1,2},{1,-1});
    TensorView strided=x.view();strided.layout.shape[3]=2;strided.layout.strides[3]*=2;
    auto ln=layer_norm_backward(strided,dy.view(),3,1);
    auto rn=rms_norm_backward(strided,dy.view(),3,1);
    assert(ln&&rn);
    expect(*ln,{1,1,1,2},{.5/std::sqrt(2.),-.5/std::sqrt(2.)});
    expect(*rn,{1,1,1,2},{7./(6*std::sqrt(6.)),-.5/std::sqrt(6.)});
    auto gamma=make({1},{2}),bias=make({1},{0});
    auto gn=group_norm_backward(strided,dy.view(),1,gamma.view(),bias.view(),1);
    assert(gn);expect(gn->input_gradient,{1,1,1,2},{1/std::sqrt(2.),-1/std::sqrt(2.)});
    expect(gn->scale_gradient,{1},{-std::sqrt(2.)});expect(gn->bias_gradient,{1},{0});
    auto bn=batch_norm_training(strided,gamma.view(),bias.view(),0);assert(bn);
    expect(bn->mean,{1},{2});expect(bn->variance,{1},{1});expect(bn->output,{1,1,1,2},{-2,2});
    auto inf=batch_norm_inference(strided,gamma.view(),bias.view(),bn->mean.view(),bn->variance.view(),0);
    assert(inf);expect(*inf,{1,1,1,2},{-2,2});
    Resize2dOptions resize;resize.output_h=1;resize.output_w=3;resize.coordinates=Resize2dCoordinates::align_corners;
    auto resized=resize2d_bilinear(strided,resize,12);assert(resized);
    expect(*resized,{1,1,1,3},{1,2,3});
    auto too_small=resize2d_bilinear(strided,resize,11);
    assert(!too_small&&too_small.error().code==ErrorCode::allocation);
    assert(write_f32(x.view(),Shape{0,0,0,0},99));
    expect(*resized,{1,1,1,3},{1,2,3});expect(bn->mean,{1},{2});
    expect(gn->scale_gradient,{1},{-std::sqrt(2.)});

    auto ci=make({1,1,1,2},{1,2}),cw=make({1,1,1,2},{3,4}),cg=make({1,1,1,3},{1,2,3});
    auto grads=conv_transpose2d_backward(ci.view(),cw.view(),cg.view(),{},true);
    assert(grads&&grads->bias);
    expect(grads->input,{1,1,1,2},{11,18});
    expect(grads->weights,{1,1,1,2},{5,8});expect(*grads->bias,{1},{6});
    auto a=make({2},{1,2}),b=make({2},{3,4});
    const std::array<std::size_t,1> axes{0};
    auto dot=tensordot(a.view(),b.view(),axes,axes,4);assert(dot);expect(*dot,{}, {11});
    assert(!tensordot(a.view(),b.view(),axes,axes,3));
    auto base=make({2},{0,0}),updates=make({3},{2,4,6});
    auto reduced=scatter_reduce(base.view(),Indices{{3},{0,0,1}},updates.view(),ScatterReduceOp::mean,false,8);
    assert(reduced);expect(*reduced,{2},{3,6});

    auto d=make({8},{1,2,3,4,5,6,7,8});
    auto dropped=dropout(d.view(),.5f,123u,true);assert(dropped);
    RandomGenerator rng(123);
    bool keep=false,drop=false;
    for(std::size_t i=0;i<8;++i) {
        const bool expected=rng.uniform01()>=.5f;
        keep|=expected;drop|=!expected;
        assert(std::to_integer<unsigned>(dropped->mask.view().storage[i])==expected);
        assert(*read_f32(dropped->output.view(),Shape{i})==(expected?2.f*float(i+1):0.f));
    }
    assert(keep&&drop);
    auto db=dropout_backward(d.view(),dropped->mask.view(),.5f,DropoutOptions{});assert(db);
    for(std::size_t i=0;i<8;++i)assert(*read_f32(db->view(),Shape{i})==*read_f32(dropped->output.view(),Shape{i}));
    assert(write_f32(ci.view(),Shape{0,0,0,0},99));
    assert(write_f32(updates.view(),Shape{0},99));
    expect(grads->weights,{1,1,1,2},{5,8});
    expect(*reduced,{2},{3,6});
    std::puts("instrumentation: native extended CPU operator interfaces, strided normalization/resize, conv-transpose VJP, tensordot, scatter-reduce, seeded dropout and independent owners");
}
