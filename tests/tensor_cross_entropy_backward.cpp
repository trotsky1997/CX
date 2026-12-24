#include <cx/tensor/cross_entropy_backward.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cassert>
#include <cmath>
using namespace cx::tensor;
int main(){
    auto logits=full({1,2},0);assert(logits);
    const std::array<std::size_t,1> label{0};auto gradient=cross_entropy_backward(logits->view(),label,2);
    assert(gradient&&std::abs(*read_f32(gradient->view(),Shape{0,0})+1)<1e-6);
    assert(std::abs(*read_f32(gradient->view(),Shape{0,1})-1)<1e-6);
}
