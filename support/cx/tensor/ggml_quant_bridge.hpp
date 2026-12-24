#pragma once
#include "ggml_graph_bridge.hpp"
#include "ggml_quant.hpp"
namespace cx::tensor {
enum class GgmlRowFormat { q4_0,q8_0 };
// Computes input[M,K] multiplied by transpose of weight rows[N,K].
Result<Tensor> ggml_quantized_rows_matmul(TensorView input,const QuantizedRows& weights,
    GgmlRowFormat format,GgmlGraphOptions options={},std::size_t max_bytes=default_max_bytes);
}
