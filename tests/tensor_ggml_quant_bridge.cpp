#include <cx/tensor/ggml_quant_bridge.hpp>
#include <cx/tensor/ops.hpp>
#include <cassert>
#include <cmath>
using namespace cx::tensor;
int main(){
    auto w=full({2,32},1),x=full({1,32},2);assert(w&&x);
    for (auto format : {GgmlRowFormat::q4_0,GgmlRowFormat::q8_0}) {
    auto q=format==GgmlRowFormat::q4_0?quantize_q4_0(w->view()):quantize_q8_0(w->view());assert(q);
    GgmlGraphOptions options;options.fallback=GgmlFallback::cpu;
    auto out=ggml_quantized_rows_matmul(x->view(),*q,format,options);
    assert(out&&out->shape()==Shape({1,2}));
    for (std::size_t i=0;i<2;++i) assert(std::abs(*read_f32(out->view(),Shape{0,i})-64)<0.1f);
    }
}
