// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_quant_bridge.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <utility>
using namespace cx::tensor;
int main() {
    const auto x=full({1,32},1.0f);
    assert(x);
    GgmlGraphOptions options;
    options.fallback=GgmlFallback::cpu;
    for(auto format:{GgmlRowFormat::q4_0,GgmlRowFormat::q8_0}) {
        const bool q4=format==GgmlRowFormat::q4_0;
        const std::size_t width=q4?18:34;
        auto set_scale=[](std::vector<std::uint8_t>& bytes,std::size_t offset,std::uint16_t scale) {
            bytes[offset]=static_cast<std::uint8_t>(scale);
            bytes[offset+1]=static_cast<std::uint8_t>(scale>>8);
        };
        QuantizedRows rows{{2,32},std::vector<std::uint8_t>(2*width,q4?0x99:1)};
        auto decode=[&](const QuantizedRows &r) {
            return q4?dequantize_q4_0(r.shape,r.bytes):dequantize_q8_0(r.shape,r.bytes);
        };
        set_scale(rows.bytes,0,0x3c00); // +1
        set_scale(rows.bytes,width,0xbc00); // -1
        const auto finite=decode(rows);
        assert(finite);
        assert(*read_f32(finite->view(),Shape{0,0})==1.0f);
        assert(*read_f32(finite->view(),Shape{1,0})==-1.0f);
        auto zero=rows;set_scale(zero.bytes,width,0x8000); // -0 is finite
        const auto zeros=decode(zero);
        assert(zeros && *read_f32(zeros->view(),Shape{1,0})==0.0f);
        // Invalid second scale must not yield a partially decoded output.
        for(auto scale:{std::uint16_t{0x7c00},std::uint16_t{0xfc00},std::uint16_t{0x7e00}}) {
            auto bad=rows;set_scale(bad.bytes,width,scale);
            const auto direct=decode(bad);
            assert(!direct && direct.error().code==ErrorCode::invalid_data);
            assert(direct.error().message=="GGML row scale must be finite");
            for (auto policy : {GgmlFallback::cpu,GgmlFallback::disabled}) {
                options.fallback=policy;
                const auto fallback=ggml_quantized_rows_matmul(x->view(),bad,format,options);
                assert(!fallback && fallback.error().code==ErrorCode::invalid_data);
                assert(fallback.error().message=="GGML row scale must be finite");
            }
        }
    }
}
