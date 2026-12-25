// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ggml_quant.hpp>
#include <cx/tensor/ops.hpp>
#include <cassert>
#include <cmath>
#include <limits>
using namespace cx::tensor;
int main() {
    for(const bool q4:{true,false}) {
        auto encode=[&](TensorView view) {return q4?quantize_q4_0(view):quantize_q8_0(view);};
        auto decode=[&](const QuantizedRows &rows) {
            return q4?dequantize_q4_0(rows.shape,rows.bytes):dequantize_q8_0(rows.shape,rows.bytes);
        };
        const auto min_scale=std::ldexp(1.0f,-24); // minimum nonzero binary16
        for(const float value:{0.0f,min_scale*(q4?8.0f:127.0f),-min_scale*(q4?8.0f:127.0f)}) {
            auto input=full({1,32},value);
            assert(input);
            const auto encoded=encode(input->view());
            assert(encoded);
            const auto restored=decode(*encoded);
            assert(restored && *read_f32(restored->view(),Shape{0,0})==value);
        }
        for(const float value:{1e-12f,-1e-12f,std::numeric_limits<float>::denorm_min()}) {
            auto input=full({1,32},value);
            assert(input);
            const auto rejected=encode(input->view());
            assert(!rejected && rejected.error().code==ErrorCode::invalid_data);
            assert(rejected.error().message=="GGML nonzero row scale underflows binary16");
        }
        auto mixed=full({2,32},1.0f);
        assert(mixed);
        for(std::size_t i=0;i<32;++i)
            assert(write_f32(mixed->view(),Shape{1,i},1e-12f));
        const auto rejected=encode(mixed->view());
        assert(!rejected && rejected.error().code==ErrorCode::invalid_data);
        assert(rejected.error().message=="GGML nonzero row scale underflows binary16");
    }
}
