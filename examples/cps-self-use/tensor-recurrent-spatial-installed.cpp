// SPDX-License-Identifier: Apache-2.0
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>
#ifdef CX_TENSOR_MODULE_SIDE
import cx.tensor;
#else
#include <cx/tensor.hpp>
#endif

namespace {
using namespace cx::tensor;
void require(bool value, const char* context) {
    if (!value) { std::cerr << context << '\n'; std::exit(1); }
}
template<class T> T take(Result<T> value) {
    if (!value) { std::cerr << value.error().message << '\n'; std::exit(1); }
    return std::move(*value);
}
float at(const Tensor& t, Shape index) { return take(read_f32(t.view(),index)); }
void near(float a,float b) { require(std::abs(a-b)<1e-6f,"unexpected numeric result"); }
Tensor zero(Shape s) { return take(Tensor::zeros(DType::f32,std::move(s))); }
}

int main() {
    auto x=zero({1,1}),h=zero({1,1}),c=zero({1,1});
    require(bool(write_f32(h.view(),Shape{0,0},.4f)),"initial hidden");
    require(bool(write_f32(c.view(),Shape{0,0},.8f)),"initial cell");
    auto wi=zero({4,1}),wh=zero({4,1});
    LstmWeights lw{wi.view(),wh.view(),std::nullopt,std::nullopt};
    auto exhausted=lstm_cell(x.view(),h.view(),c.view(),lw,7);
    require(!exhausted&&exhausted.error().code==ErrorCode::allocation,"combined budget");
    auto l=take(lstm_cell(x.view(),h.view(),c.view(),lw,8));
    near(at(l.cell,{0,0}),.4f);
    near(at(l.hidden,{0,0}),.5f*std::tanh(.4f));
    require(bool(write_f32(l.hidden.view(),Shape{0,0},3)),"owned hidden");
    near(at(l.cell,{0,0}),.4f);
    auto gi=zero({3,1}),gh=zero({3,1});
    auto g=take(gru_cell(x.view(),h.view(),GruWeights{gi.view(),gh.view(),std::nullopt,std::nullopt},4));
    near(at(g,{0,0}),.2f);

    auto pixels=zero({1,4,1,1});
    for(std::size_t i=0;i<4;++i)
        require(bool(write_f32(pixels.view(),Shape{0,i,0,0},float(i+1))),"pixel input");
    auto spatial=take(pixel_shuffle(pixels.view(),2));
    require(spatial.shape()==Shape{1,1,2,2},"pixel shape");
    near(at(spatial,{0,0,1,0}),3);
    auto avg=take(average_adaptive_pool2d(spatial.view(),1,1));
    auto max=take(max_adaptive_pool2d(spatial.view(),1,1));
    near(at(avg,{0,0,0,0}),2.5f);
    near(at(max,{0,0,0,0}),4);
    auto inverse=take(pixel_unshuffle(spatial.view(),2));
    require(inverse.shape()==pixels.shape(),"pixel inverse shape");
    for(std::size_t i=0;i<4;++i) near(at(inverse,{0,i,0,0}),float(i+1));
    require(bool(write_f32(spatial.view(),Shape{0,0,0,0},99)),"owned spatial result");
    near(at(inverse,{0,0,0,0}),1);
    near(at(pixels,{0,0,0,0}),1);
    auto owner=zero({1,4,1,2});
    for(std::size_t i=0;i<4;++i) {
        require(bool(write_f32(owner.view(),Shape{0,i,0,0},float(i+1))),"stride pixel");
        require(bool(write_f32(owner.view(),Shape{0,i,0,1},99)),"stride sentinel");
    }
    TensorView view=owner.view();view.layout.shape[3]=1;
    auto small=pixel_shuffle(view,2,15);
    require(!small&&small.error().code==ErrorCode::allocation,"strided pixel budget");
    auto exact=take(pixel_shuffle(view,2,16));
    auto pooled=take(average_adaptive_pool2d(exact.view(),1,1));
    auto back=take(pixel_unshuffle(exact.view(),2,16));
    auto invalid=average_adaptive_pool2d(exact.view(),0,1);
    require(!invalid&&invalid.error().code==ErrorCode::invalid_shape,"adaptive zero extent");
    require(bool(write_f32(owner.view(),Shape{0,0,0,0},99)),"changed borrowed source");
    near(at(exact,{0,0,0,0}),1);
    near(at(pooled,{0,0,0,0}),2.5f);
    near(at(back,{0,0,0,0}),1);
    std::cout << "instrumentation: public recurrent/spatial consumer strided pixel order, adaptive pool, exact budget and independent owners\n";
#ifdef CX_TENSOR_DIRECT_SDK
    std::cout << "direct SDK cx-tensor recurrent/spatial consumer PASS\n";
#else
    std::cout << "installed cx-tensor recurrent/spatial consumer PASS\n";
#endif
}
