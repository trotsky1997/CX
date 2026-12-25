#include "recurrent.hpp"
#include "cpu_detail.hpp"
#include <span>
#include <vector>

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
                          std::span<const float> reset = {}) {
    double total=0, correction=0;
    auto add=[&](double term) {
        const double next=total+term;
        if(std::isfinite(total)&&std::isfinite(term))
            correction+=std::abs(total)>=std::abs(term)?(total-next)+term:(term-next)+total;
        else correction=0;
        total=next;
    };
    for (std::size_t j = 0; j < input_size; ++j) {
        auto x = value(input, batch_row, j); if (!x) return std::unexpected(x.error());
        auto w = value(wi, gate_row, j); if (!w) return std::unexpected(w.error());
        add(static_cast<double>(*x)* *w);
    }
    for (std::size_t j = 0; j < hidden_size; ++j) {
        auto h = value(hidden, batch_row, j); if (!h) return std::unexpected(h.error());
        auto w = value(wh, gate_row, j); if (!w) return std::unexpected(w.error());
        add(static_cast<double>(reset.empty() ? *h : reset[j] * *h) * *w);
    }
    auto a = vector_value(bi, gate_row); if (!a) return std::unexpected(a.error());
    auto b = vector_value(bh, gate_row); if (!b) return std::unexpected(b.error());
    add(*a);add(*b);return static_cast<float>(total+correction);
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

    // Both tensors belong to the returned state, so their combined logical
    // bytes must fit the caller's output budget before either allocation.
    const auto count = elements(Shape{batch, hidden_size});
    if (!count) return std::unexpected(count.error());
    if (*count > max_output_bytes / sizeof(float) / 2)
        return std::unexpected(error(ErrorCode::allocation, "LSTM hidden and cell outputs exceed combined byte limit"));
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

Result<LstmCellBackwardResult> lstm_cell_backward(TensorView input,
    TensorView previous_hidden, TensorView previous_cell, const LstmWeights& weights,
    TensorView upstream, LstmOutput output, std::stop_token stop) {
    return detail::guard([&]() -> Result<LstmCellBackwardResult> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "LSTM differentiation cancelled");
        if (output != LstmOutput::hidden && output != LstmOutput::cell)
            return detail::fail(ErrorCode::invalid_data, "Unknown LSTM output selector");
        std::size_t batch=0,in_size=0,h_size=0;
        auto valid=validate_common(input,previous_hidden,weights.input,weights.recurrent,
            weights.input_bias,weights.recurrent_bias,4,batch,in_size,h_size);
        if (!valid) return std::unexpected(valid.error());
        for (auto view : {input,previous_hidden,previous_cell,weights.input,weights.recurrent,upstream}) {
            auto status=detail::f32_view(view);
            if (!status) return std::unexpected(status.error());
        }
        for (auto bias : {weights.input_bias,weights.recurrent_bias}) {
            if (bias) { auto status=detail::f32_view(*bias); if (!status) return std::unexpected(status.error()); }
        }
        auto shape=Shape{batch,h_size};
        auto status=require_shape(previous_cell,shape,"previous cell");
        if (!status) return std::unexpected(status.error());
        status=require_shape(upstream,shape,"LSTM upstream");
        if (!status) return std::unexpected(status.error());
        auto dx=Tensor::zeros(DType::f32,input.shape());if(!dx)return std::unexpected(dx.error());
        auto dh=Tensor::zeros(DType::f32,previous_hidden.shape());if(!dh)return std::unexpected(dh.error());
        auto dc=Tensor::zeros(DType::f32,previous_cell.shape());if(!dc)return std::unexpected(dc.error());
        auto dwi=Tensor::zeros(DType::f32,weights.input.shape());if(!dwi)return std::unexpected(dwi.error());
        auto dwh=Tensor::zeros(DType::f32,weights.recurrent.shape());if(!dwh)return std::unexpected(dwh.error());
        LstmCellBackwardResult result{std::move(*dx),std::move(*dh),std::move(*dc),std::move(*dwi),std::move(*dwh),{},{}};
        if(weights.input_bias) {
            auto t=Tensor::zeros(DType::f32,weights.input_bias->shape());if(!t)return std::unexpected(t.error());
            result.input_bias=std::move(*t);
        }
        if(weights.recurrent_bias) {
            auto t=Tensor::zeros(DType::f32,weights.recurrent_bias->shape());if(!t)return std::unexpected(t.error());
            result.recurrent_bias=std::move(*t);
        }
        const auto add=[](MutableTensorView view,const Shape& index,float delta)->Result<void>{
            auto old=read_f32(view,index);if(!old)return std::unexpected(old.error());
            return write_f32(view,index,*old+delta);
        };
        for(std::size_t b=0;b<batch;++b) for(std::size_t j=0;j<h_size;++j) {
            if(stop.stop_requested()) return detail::fail(ErrorCode::cancelled,"LSTM differentiation cancelled");
            float gates[4]{};
            for(std::size_t g=0;g<4;++g) {
                auto a=gate_affine(input,previous_hidden,weights.input,weights.recurrent,
                    weights.input_bias,weights.recurrent_bias,b,g*h_size+j,in_size,h_size);
                if(!a)return std::unexpected(a.error());
                gates[g]=*a;
            }
            const float f=sigmoid(gates[0]), i=sigmoid(gates[1]), candidate=std::tanh(gates[2]), o=sigmoid(gates[3]);
            auto old=value(previous_cell,b,j);if(!old)return std::unexpected(old.error());
            auto grad=value(upstream,b,j);if(!grad)return std::unexpected(grad.error());
            const float c=f* *old+i*candidate, tanh_c=std::tanh(c);
            // Evaluate the analytic derivatives from the preactivations.
            // Rounded F32 sigmoid/tanh values can already equal +/-1 even
            // though a weighted derivative is still representable as F32.
            const auto sigmoid_slope=[](float x) {
                const double t=std::exp(-std::abs(static_cast<double>(x)));
                return t/((1+t)*(1+t));
            };
            const auto tanh_slope=[](float x) {
                const double t=std::exp(-2*std::abs(static_cast<double>(x)));
                return 4*t/((1+t)*(1+t));
            };
            const double dc_new=output==LstmOutput::hidden
                ? static_cast<double>(*grad)*o*tanh_slope(c) : *grad;
            const double dg[4]{dc_new* *old*sigmoid_slope(gates[0]),
                dc_new*candidate*sigmoid_slope(gates[1]),
                dc_new*i*tanh_slope(gates[2]),
                output==LstmOutput::hidden ? static_cast<double>(*grad)*tanh_c*sigmoid_slope(gates[3]) : 0.0};
            status=write_f32(result.previous_cell.view(),Shape{b,j},dc_new*f);
            if(!status)return std::unexpected(status.error());
            for(std::size_t g=0;g<4;++g) {
                // Cell output has no path through the output gate.
                if(output==LstmOutput::cell && g==3)continue;
                const auto row=g*h_size+j;const auto delta=dg[g];
                if(result.input_bias) {status=add(result.input_bias->view(),Shape{row},delta);if(!status)return std::unexpected(status.error());}
                if(result.recurrent_bias) {status=add(result.recurrent_bias->view(),Shape{row},delta);if(!status)return std::unexpected(status.error());}
                for(std::size_t k=0;k<in_size;++k) {
                    auto x=value(input,b,k);if(!x)return std::unexpected(x.error());
                    auto w=value(weights.input,row,k);if(!w)return std::unexpected(w.error());
                    status=add(result.input_weights.view(),Shape{row,k},delta* *x);if(!status)return std::unexpected(status.error());
                    status=add(result.input.view(),Shape{b,k},delta* *w);if(!status)return std::unexpected(status.error());
                }
                for(std::size_t k=0;k<h_size;++k) {
                    auto h=value(previous_hidden,b,k);if(!h)return std::unexpected(h.error());
                    auto w=value(weights.recurrent,row,k);if(!w)return std::unexpected(w.error());
                    status=add(result.recurrent_weights.view(),Shape{row,k},delta* *h);if(!status)return std::unexpected(status.error());
                    status=add(result.previous_hidden.view(),Shape{b,k},delta* *w);if(!status)return std::unexpected(status.error());
                }
            }
        }
        return result;
    });
}

Result<Tensor> gru_cell(TensorView input, TensorView previous_hidden,
                        const GruWeights& weights, std::size_t max_output_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
    std::size_t batch = 0, input_size = 0, hidden_size = 0;
    auto valid = validate_common(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 3, batch, input_size, hidden_size);
    if (!valid) return std::unexpected(valid.error());
    auto output = Tensor::zeros(DType::f32, Shape{batch, hidden_size}, max_output_bytes);
    if (!output) return std::unexpected(output.error());
    auto out = output->view();
    std::vector<float> resets(hidden_size);
    for (std::size_t b = 0; b < batch; ++b) {
        // Reset-before-matrix means each previous-hidden coordinate has
        // its own reset gate, shared by every candidate output row.
        for (std::size_t k = 0; k < hidden_size; ++k) {
            const auto row = static_cast<std::size_t>(GruGate::reset) * hidden_size + k;
            auto reset = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                weights.input_bias, weights.recurrent_bias, b, row, input_size, hidden_size);
            if (!reset) return std::unexpected(reset.error());
            resets[k] = sigmoid(*reset);
        }
        for (std::size_t j = 0; j < hidden_size; ++j) {
            const std::size_t zrow = static_cast<std::size_t>(GruGate::update) * hidden_size + j;
            const std::size_t nrow = static_cast<std::size_t>(GruGate::candidate) * hidden_size + j;
            auto z = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 b, zrow, input_size, hidden_size);
            if (!z) return std::unexpected(z.error());
            auto n = gate_affine(input, previous_hidden, weights.input, weights.recurrent,
                                 weights.input_bias, weights.recurrent_bias,
                                 b, nrow, input_size, hidden_size, resets);
            if (!n) return std::unexpected(n.error());
            const std::size_t ix[] = {b, j};
            auto old = read_f32(previous_hidden, ix);
            if (!old) return std::unexpected(old.error());
            const double update = 1.0/(1.0+std::exp(-static_cast<double>(*z)));
            const double complement = 1.0/(1.0+std::exp(static_cast<double>(*z)));
            const float candidate = std::tanh(*n);
            // z is the retained previous-state fraction in this convention.
            auto wr = write_f32(out, ix, update * *old + complement * candidate);
            if (!wr) return std::unexpected(wr.error());
        }
    }
    return std::move(*output);
    });
}

} // namespace cx::tensor
