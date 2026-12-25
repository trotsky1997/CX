#include <cx/tensor/cross_entropy_backward.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
using namespace cx::tensor;
int main(){
    auto logits=full({1,2},0);assert(logits);
    const std::array<std::size_t,1> label{0};auto gradient=cross_entropy_backward(logits->view(),label,2);
    assert(gradient&&std::abs(*read_f32(gradient->view(),Shape{0,0})+1)<1e-6);
    assert(std::abs(*read_f32(gradient->view(),Shape{0,1})-1)<1e-6);
    // Unscaled exp(-110) cannot be represented as f32, but the seeded VJP can.
    assert(write_f32(logits->view(),Shape{0,1},-110));
    auto unscaled=cross_entropy(logits->view(),label);assert(unscaled);
    assert(*read_f32(unscaled->gradient.view(),Shape{0,1})==0);
    const float seed=1e38f;
    auto tiny=cross_entropy_backward(logits->view(),label,seed);assert(tiny);
    const double expected=std::exp(-110.)*seed;
    const float a=*read_f32(tiny->view(),Shape{0,0}), b=*read_f32(tiny->view(),Shape{0,1});
    assert(a<0 && b>0 && a==-b);
    assert(std::abs(b/expected-1)<1e-6);
    assert(!cross_entropy_backward(logits->view(),label,std::numeric_limits<float>::infinity()));
}
