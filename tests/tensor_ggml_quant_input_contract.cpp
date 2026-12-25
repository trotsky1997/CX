// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_quant_bridge.hpp>
#include <cx/tensor/ops.hpp>
#include <cassert>
#include <cmath>
#include <utility>
using namespace cx::tensor;
int main() {
    auto x=full({1,32},2.0f), w=full({1,32},1.0f);
    assert(x&&w);
    const auto input=std::as_const(*x).view();
    const TensorView truncated{input.layout,input.storage.first(1)};
    const auto q4=quantize_q4_0(w->view());
    const auto q8=quantize_q8_0(w->view());
    assert(q4&&q8);
    GgmlGraphOptions options;
    options.fallback=GgmlFallback::cpu;
    for(auto format:{GgmlRowFormat::q4_0,GgmlRowFormat::q8_0}) {
        const auto &rows=format==GgmlRowFormat::q4_0?*q4:*q8;
        auto result=ggml_quantized_rows_matmul(input,rows,format,options);
        assert(result && result->shape()==Shape({1,1}));
        const auto value=read_f32(std::as_const(*result).view(),Shape{0,0});
        assert(value && std::abs(*value-64.0f)<0.1f);
    }
    for(auto policy:{GgmlFallback::disabled,GgmlFallback::cpu}) {
        options.fallback=policy;
        // This byte count would be accepted if an unknown enum silently
        // fell through the old q8_0 branch.
        const auto invalid=ggml_quantized_rows_matmul(input,*q8,static_cast<GgmlRowFormat>(99),options);
        assert(!invalid && invalid.error().code==ErrorCode::invalid_data);
        assert(invalid.error().message=="Unknown ggml quantized row format");
        const auto bad_view=ggml_quantized_rows_matmul(truncated,*q8,GgmlRowFormat::q8_0,options);
        assert(!bad_view && bad_view.error().code==ErrorCode::bounds);
        assert(bad_view.error().message=="Tensor layout exceeds borrowed storage");
        auto short_rows=*q8;short_rows.bytes.pop_back();
        const auto bad_rows=ggml_quantized_rows_matmul(input,short_rows,GgmlRowFormat::q8_0,options);
        assert(!bad_rows && bad_rows.error().code==ErrorCode::invalid_data);
        assert(bad_rows.error().message=="Invalid ggml quantized row byte count");
    }
    if(!ggml_graph_bridge_available()) {
        options.fallback=GgmlFallback::disabled;
        const auto off=ggml_quantized_rows_matmul(input,*q8,GgmlRowFormat::q8_0,options);
        assert(!off && off.error().code==ErrorCode::unsupported);
    }
}
