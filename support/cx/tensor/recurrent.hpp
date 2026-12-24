#pragma once

#include "tensor.hpp"
#include <optional>

namespace cx::tensor {

// Gate rows are concatenated in these orders:
//   LSTM: forget, input, candidate, output (FICO)
//   GRU:  update, reset, candidate (ZRN)
// The candidate GRU gate uses reset_hidden = reset * hidden before its
// recurrent projection, following the common reset-before-matrix convention.
enum class LstmGate { forget = 0, input = 1, candidate = 2, output = 3 };
enum class GruGate { update = 0, reset = 1, candidate = 2 };

struct LstmWeights {
    TensorView input;       // [4 * hidden, input_size]
    TensorView recurrent;   // [4 * hidden, hidden]
    // Either or both biases may be supplied; each is [4 * hidden].
    std::optional<TensorView> input_bias;
    std::optional<TensorView> recurrent_bias;
};

struct GruWeights {
    TensorView input;       // [3 * hidden, input_size]
    TensorView recurrent;   // [3 * hidden, hidden]
    // Either or both biases may be supplied; each is [3 * hidden].
    std::optional<TensorView> input_bias;
    std::optional<TensorView> recurrent_bias;
};

struct LstmState {
    Tensor hidden;          // [batch, hidden]
    Tensor cell;            // [batch, hidden]
};

// All arguments are borrowed CPU F32 tensors. Input, previous hidden, and
// previous cell have shapes [batch,input_size], [batch,hidden], and
// [batch,hidden], respectively. Returned tensors own contiguous storage.
Result<LstmState> lstm_cell(TensorView input, TensorView previous_hidden,
                            TensorView previous_cell, const LstmWeights& weights,
                            std::size_t max_output_bytes = default_max_bytes);

// Input and previous hidden have shapes [batch,input_size] and [batch,hidden].
// Returned hidden state owns contiguous storage.
Result<Tensor> gru_cell(TensorView input, TensorView previous_hidden,
                        const GruWeights& weights,
                        std::size_t max_output_bytes = default_max_bytes);

} // namespace cx::tensor
