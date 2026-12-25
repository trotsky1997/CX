// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_backend.hpp>
#include <cx/tensor/ggml_quant_bridge.hpp>
struct ggml_cgraph; struct ggml_tensor; struct ggml_context;
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace cx::tensor;
static unsigned builds=0,frees=0;
extern "C" void __real_ggml_build_forward_expand(ggml_cgraph*,ggml_tensor*);
extern "C" void __wrap_ggml_build_forward_expand(ggml_cgraph* g,ggml_tensor* t) {
    ++builds;__real_ggml_build_forward_expand(g,t);
}
extern "C" void __real_ggml_free(ggml_context*);
extern "C" void __wrap_ggml_free(ggml_context* c) { ++frees;__real_ggml_free(c); }
int main() {
    std::array<float,6> backing{90,1,2,80,3,4};
    TensorView a{{DType::f32,{2,2},{12,4},4},std::as_bytes(std::span(backing))};
    auto square=ggml_matmul(a,a,1);
    assert(square && builds==1 && frees==1);backing.fill(0);
    std::array<float,4> expected{7,10,15,22};
    for(std::size_t i=0;i<4;++i) assert(*read_f32(square->view(),Shape{i/2,i%2})==expected[i]);
    const TensorView empty{{DType::f32,{2,0},{0,4},0},{}};
    assert(ggml_matmul(a,empty,1,0)); auto bad=a;bad.storage=bad.storage.first(1);
    assert(!ggml_matmul(bad,empty));assert(builds==1 && frees==1);
    constexpr std::size_t m=512,k=32; std::array<float,k> ones;ones.fill(1);
    const TensorView repeated{{DType::f32,{m,k},{0,sizeof(float)},0},std::as_bytes(std::span(ones))};
    for(auto fmt:{GgmlRowFormat::q4_0,GgmlRowFormat::q8_0}){
        bool q4=fmt==GgmlRowFormat::q4_0;
        QuantizedRows w{{1,k},std::vector<std::uint8_t>(q4?18:34,q4?0x99:1)};
        w.bytes[0]=0;w.bytes[1]=0x3c;
        unsigned before=builds;
        auto y=ggml_quantized_rows_matmul(repeated,w,fmt);
        assert(y && builds==before+1 && frees==builds);
        for(std::size_t r=0;r<m;++r) assert(std::abs(*read_f32(y->view(),Shape{r,0})-32)<0.1f);
        w.bytes[1]=0x7c;assert(!ggml_quantized_rows_matmul(repeated,w,fmt));
        assert(builds==before+1 && frees==builds);
    }
    std::printf("ggml trace: prepared-graphs=%u freed-contexts=%u retained-f32=4 empty-dispatch=0\n",builds,frees);
}
