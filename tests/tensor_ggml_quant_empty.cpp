// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_quant_bridge.hpp>
#include <cx/tensor/ops.hpp>
#include <cassert>
#include <utility>
using namespace cx::tensor;
int main() {
    auto empty_m=Tensor::allocate(DType::f32,{0,32});
    auto input=full({2,32},1.0f);
    auto weights=full({2,32},1.0f);
    auto empty_n=Tensor::allocate(DType::f32,{0,32});
    assert(empty_m&&input&&weights&&empty_n);
    GgmlGraphOptions options;
    options.fallback=GgmlFallback::cpu;
    auto check_empty=[](const Result<Tensor> &result,const Shape &shape) {
        assert(result && result->dtype()==DType::f32 && result->shape()==shape);
        assert(result->view().storage.empty());
    };
    for(auto format:{GgmlRowFormat::q4_0,GgmlRowFormat::q8_0}) {
        auto rows=format==GgmlRowFormat::q4_0 ? quantize_q4_0(weights->view()) : quantize_q8_0(weights->view());
        auto no_rows=format==GgmlRowFormat::q4_0 ? quantize_q4_0(empty_n->view()) : quantize_q8_0(empty_n->view());
        assert(rows&&no_rows);
        const auto budget=rows->bytes.size();
        // The encoded weight budget is sufficient; decoding a full F32
        // weight matrix is not. An empty result allocates no weight matrix.
        assert(budget < 2*32*sizeof(float));
        check_empty(ggml_quantized_rows_matmul(empty_m->view(),*rows,format,options,budget),{0,2});
        check_empty(ggml_quantized_rows_matmul(input->view(),*no_rows,format,options,0),{2,0});
        const auto insufficient=ggml_quantized_rows_matmul(empty_m->view(),*rows,format,options,budget-1);
        assert(!insufficient && insufficient.error().code==ErrorCode::invalid_data);
        auto malformed=*rows;malformed.bytes.pop_back();
        const auto invalid=ggml_quantized_rows_matmul(empty_m->view(),malformed,format,options,budget);
        assert(!invalid && invalid.error().code==ErrorCode::invalid_data);
        if(!ggml_graph_bridge_available()) {
            auto strict=options; strict.fallback=GgmlFallback::disabled;
            const auto unavailable=ggml_quantized_rows_matmul(empty_m->view(),*rows,format,strict,budget);
            assert(!unavailable && unavailable.error().code==ErrorCode::unsupported);
        }
    }
}
