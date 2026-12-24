#include <cx/tensor/gradient_accumulation.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cassert>
using namespace cx::tensor;
int main(){
    auto one=full({2},1),three=full({2},3),wrong=full({1},2);assert(one&&three&&wrong);
    GradientAccumulator accumulator;
    const std::array<TensorView,1> a{one->view()},b{three->view()},bad{wrong->view()};
    assert(accumulator.accumulate(a)&&accumulator.accumulate(b));
    assert(!accumulator.accumulate(bad)&&accumulator.microbatches()==2);
    auto mean=accumulator.mean();assert(mean&&*read_f32((*mean)[0].view(),Shape{0})==2);
    accumulator.clear();assert(!accumulator.mean());
}
