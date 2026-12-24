#include <cx/tensor/ggml_quant_bridge.hpp>
#include <cx/tensor/ops.hpp>
#include <cassert>
#include <cmath>
using namespace cx::tensor;
int main(){
    auto w=full({2,32},1),x=full({1,32},2);assert(w&&x);
    auto q=quantize_q8_0(w->view());assert(q);
    GgmlGraphOptions options;options.fallback=GgmlFallback::cpu;
    auto out=ggml_quantized_rows_matmul(x->view(),*q,GgmlRowFormat::q8_0,options);
    assert(out&&out->shape()==Shape({1,2}));
    auto first=read_f32(out->view(),Shape{0,0});assert(first&&std::abs(*first-64)<1);
}
