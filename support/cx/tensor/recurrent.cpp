#include "recurrent.hpp"

#include <cmath>
#include <limits>
#include <string>

namespace cx::tensor {
namespace {

Error error(ErrorCode code, std::string message) {
    return Error{code, std::move(message)};
}

Result<void> require_f32(TensorView view, const char* name) {
    if (view.dtype() != DType::f32)
        return std::unexpected(error(ErrorCode::dtype, std::string(name) + " must have dtype F32"));
    return {};
}

Result<void> require_shape(TensorView view, const Shape& expected, const char* name) {
    if (view.shape() != expected)
        return std::unexpected(error(ErrorCode::incompatible_shape,
                                     std::string(name) + " has an incompatible shape"));
    return {};
}

Result<std::size_t> checked_gate_rows(std::size_t hidden, std::size_t gates) {
    if (hidden == 0)
        return std::unexpected(error(ErrorCode::invalid_shape, "hidden size must be positive"));
    if (hidden > std::numeric_limits<std::size_t>::max() / gates)
        return std::unexpected(error(ErrorCode::overflow, "gate dimension overflows size_t"));
    return hidden * gates;
}

Result<float> value(TensorView view, std::size_t row, std::size_t col) {
    const std::size_t index[] = {row, col};
    return read_f32(view, index);
}

Result<float> vector_value(const std::optional<TensorView>& bias,
                           std::size_t index) {
    if (!bias) return 0.0f;
    const std::size_t ix[] = {index};
    return read_f32(*bias, ix);
}

float sigmoid(float x) {
    if (x >= 0.0f) {
        const float z = std::exp(-x);
        return 1.0f / (1.0f + z);
    }
    const float z = std::exp(x);
    return z / (1.0f + z);
}

Result<void> validate_common(TensorView input, TensorView hidden,
                             TensorView input_weights, TensorView recurrent_weights,
                             const std::optional<TensorView>& input_bias,
                             const std::optional<TensorView>& recurrent_bias,
                             std::size_t gates, std::size_t& batch,
                             std::size_t& input_size, std::size_t& hidden_size) {
    if (input.shape().size() != 2 || hidden.shape().size() != 2 ||
        input_weights.shape().size() != 2 || recurrent_weights.shape().size() != 2)
        return std::unexpected(error(ErrorCode::invalid_shape, "recurrent tensors must have rank two"));
    batch = input.shape()[0];
    input_size = input.shape()[1];
    hidden_size = hidden.shape()[1];
    if (batch == 0 || input_size == 0 || hidden_size == 0 || hidden.shape()[0] != batch)
        return std::unexpected(error(ErrorCode::invalid_shape,
                                     "batch and feature dimensions must be positive and batch sizes must match"));

    auto rows_result = checked_gate_rows(hidden_size, gates);
    if (!rows_result) return std::unexpected(rows_result.error());
    const auto rows = *rows_result;
    auto s = require_shape(hidden, Shape{batch, hidden_size}, "previous hidden");
    if (!s) return s;
    s = require_shape(input_weights, Shape{rows, input_size}, "input weights");
    if (!s) return s;
    s = require_shape(recurrent_weights, Shape{rows, hidden_size}, "recurrent weights");
    if (!s) return s;
    if (input_bias) {
        if (input_bias->shape() != Shape{rows})
            return std::unexpected(error(ErrorCode::incompatible_shape, "input bias must have shape [gate_rows]"));
    }
    if (recurrent_bias) {
        if (recurrent_bias->shape() != Shape{rows})
            return std::unexpected(error(ErrorCode::incompatible_shape, "recurrent bias must have shape [gate_rows]"));
    }

    for (const auto& item : {input, hidden, input_weights, recurrent_weights}) {
        auto r = require_f32(item, "recurrent input");
        if (!r) return r;
    }
    if (input_bias) { auto r = require_f32(*input_bias, "input bias"); if (!r) return r; }
    if (recurrent_bias) { auto r = require_f32(*recurrent_bias, "recurrent bias"); if (!r) return r; }
    return {};
}

Result<float> gate_affine(TensorView input, TensorView hidden,
                          const TensorView& wi, const TensorView& wh,
                          const std::optional<TensorView>& bi,
                          const std::optional<TensorView>& bh,
                          std::size_t batch_row, std::size_t gate_row,
                          std::size_t input_size, std::size_t hidden_size,
                          bool reset_recurrent = false, float reset = 1.0f) {
    float total = 0.0f;
    for (std::size_t j = 0; j < input_size; ++j) {
        auto x = value(input, batch_row, j); if (!x) return std::unexpected(x.error());
        auto w = value(wi, gate_row, j); if (!w) return std::unexpected(w.error());
        total += *x * *w;
    }
    for (std::size_t j = 0; j < hidden_size; ++j) {
        auto h = value(hidden, batch_row, j); if (!h) return std::unexpected(h.error());
        auto w = value(wh, gate_row, j); if (!w) return std::unexpected(w.error());
        total += (reset_recurrent ? reset * *h : *h) * *w;
    }
    auto a = vector_value(bi, gate_row); if (!a) return std::unexpected(a.error());
    auto b = vector_value(bh, gate_row); if (!b) return std::unexpected(b.error());
    return total + *a + *b;
}

} // namespace

Result<LstmState> lstm_cell(TensorView input, TensorView previous_hidden,
                            TensorView previous_cell, const LstmWeights& weights,
                            std::size_t max_output_bytes) {
    std::size_t batch = 0, input_size = 0, hidden_size = 0;
    auto valid = validate_common(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 4, batch, input_size, hidden_size);
    if (!valid) return std::unexpected(valid.error());
    auto r = require_f32(previous_cell, "previous cell");
    if (!r) return std::unexpected(r.error());
    r = require_shape(previous_cell, Shape{batch, hidden_size}, "previous cell");
    if (!r) return std::unexpected(r.error());

    auto out_h = Tensor::zeros(DType::f32, Shape{batch, hidden_size}, max_output_bytes);
    if (!out_h) return std::unexpected(out_h.error());
    auto out_c = Tensor::zeros(DType::f32, Shape{batch, hidden_size}, max_output_bytes);
    if (!out_c) return std::unexpected(out_c.error());
    auto hv = out_h->view();
    auto cv = out_c->view();
    for (std::size_t b = 0; b < batch; ++b) {
        for (std::size_t j = 0; j < hidden_size; ++j) {
            float gates[4]{};
            for (std::size_t g = 0; g < 4; ++g) {
                auto affine = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                          weights.input_bias, weights.recurrent_bias,
                                          b, g * hidden_size + j, input_size, hidden_size);
                if (!affine) return std::unexpected(affine.error());
                gates[g] = *affine;
            }
            const std::size_t ci[] = {b, j};
            auto old_cell = read_f32(previous_cell, ci);
            if (!old_cell) return std::unexpected(old_cell.error());
            const float forget = sigmoid(gates[static_cast<std::size_t>(LstmGate::forget)]);
            const float in = sigmoid(gates[static_cast<std::size_t>(LstmGate::input)]);
            const float candidate = std::tanh(gates[static_cast<std::size_t>(LstmGate::candidate)]);
            const float output = sigmoid(gates[static_cast<std::size_t>(LstmGate::output)]);
            const float cell = forget * *old_cell + in * candidate;
            auto wr = write_f32(cv, ci, cell); if (!wr) return std::unexpected(wr.error());
            wr = write_f32(hv, ci, output * std::tanh(cell));
            if (!wr) return std::unexpected(wr.error());
        }
    }
    return LstmState{std::move(*out_h), std::move(*out_c)};
}

Result<Tensor> gru_cell(TensorView input, TensorView previous_hidden,
                        const GruWeights& weights, std::size_t max_output_bytes) {
    std::size_t batch = 0, input_size = 0, hidden_size = 0;
    auto valid = validate_common(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 3, batch, input_size, hidden_size);
    if (!valid) return std::unexpected(valid.error());
    auto output = Tensor::zeros(DType::f32, Shape{batch, hidden_size}, max_output_bytes);
    if (!output) return std::unexpected(output.error());
    auto out = output->view();
    for (std::size_t b = 0; b < batch; ++b) {
        for (std::size_t j = 0; j < hidden_size; ++j) {
            const std::size_t zrow = static_cast<std::size_t>(GruGate::update) * hidden_size + j;
            const std::size_t rrow = static_cast<std::size_t>(GruGate::reset) * hidden_size + j;
            const std::size_t nrow = static_cast<std::size_t>(GruGate::candidate) * hidden_size + j;
            auto z = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 b, zrow, input_size, hidden_size);
            if (!z) return std::unexpected(z.error());
            auto reset = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                     weights.input_bias, weights.recurrent_bias,
                                     b, rrow, input_size, hidden_size);
            if (!reset) return std::unexpected(reset.error());
            auto n = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 b, nrow, input_size, hidden_size, true, sigmoid(*reset));
            if (!n) return std::unexpected(n.error());
            const std::size_t ix[] = {b, j};
            auto old = read_f32(previous_hidden, ix);
            if (!old) return std::unexpected(old.error());
            const float update = sigmoid(*z);
            const float candidate = std::tanh(*n);
            // z is the retained previous-state fraction in this convention.
            auto wr = write_f32(out, ix, update * *old + (1.0f - update) * candidate);
            if (!wr) return std::unexpected(wr.error());
        }
    }
    return std::move(*output);
}

} // namespace cx::tensor
