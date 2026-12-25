// SPDX-License-Identifier: Apache-2.0
#include "batch_norm_backward.hpp"

#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace cx::tensor {
namespace {
struct Sum {
    double value=0, correction=0;
    void add(double term) {
        const double next=value+term;
        correction+=std::abs(value)>=std::abs(term)?(value-next)+term:(term-next)+value;
        value=next;
    }
    double result()const{return value+correction;}
};

Error failure(ErrorCode code, const char* message) { return {code, message}; }

Result<void> validate_common(TensorView input, TensorView output_gradient,
                             TensorView scale, std::size_t axis,
                             float epsilon, std::size_t& channels,
                             std::size_t& count) {
    if (input.dtype() != DType::f32 || output_gradient.dtype() != DType::f32 ||
        scale.dtype() != DType::f32)
        return std::unexpected(failure(ErrorCode::dtype, "batch norm backward requires F32 tensors"));
    if (input.shape().size() < 2 || axis >= input.shape().size())
        return std::unexpected(failure(ErrorCode::invalid_axis, "channel axis is invalid for input rank"));
    if (input.shape() != output_gradient.shape())
        return std::unexpected(failure(ErrorCode::incompatible_shape, "input and output gradient shapes must match"));
    if (!std::isfinite(epsilon) || epsilon < 0.0f)
        return std::unexpected(failure(ErrorCode::invalid_data, "epsilon must be finite and nonnegative"));
    channels = input.shape()[axis];
    if (channels == 0)
        return std::unexpected(failure(ErrorCode::invalid_shape, "channel dimension must be positive"));
    if (scale.shape().size() != 1 || scale.shape()[0] != channels)
        return std::unexpected(failure(ErrorCode::incompatible_shape, "scale must be a rank-one vector matching the channel dimension"));
    auto input_count = elements(input.shape());
    if (!input_count) return std::unexpected(input_count.error());
    count = *input_count;
    return {};
}

Result<float> parameter(TensorView view, std::size_t channel) {
    const std::size_t index[] = {channel};
    return read_f32(view, index);
}

Result<BatchNormBackwardResult> compute_backward(
    TensorView input, TensorView output_gradient, TensorView scale,
    TensorView mean, TensorView variance, float epsilon, std::size_t axis,
    bool training, std::stop_token stop) {
    std::size_t channels = 0, count = 0;
    auto valid = validate_common(input, output_gradient, scale, axis, epsilon, channels, count);
    if (!valid) return std::unexpected(valid.error());
    if (!training && (mean.dtype() != DType::f32 || variance.dtype() != DType::f32))
        return std::unexpected(failure(ErrorCode::dtype, "mean and variance must be F32 tensors"));
    if (!training && (mean.shape().size() != 1 || variance.shape().size() != 1 ||
                      mean.shape()[0] != channels || variance.shape()[0] != channels))
        return std::unexpected(failure(ErrorCode::incompatible_shape, "mean and variance must be rank-one vectors matching the channel dimension"));

    auto dx_result = Tensor::allocate(DType::f32, input.shape());
    if (!dx_result) return std::unexpected(dx_result.error());
    auto ds_result = Tensor::zeros(DType::f32, Shape{channels});
    if (!ds_result) return std::unexpected(ds_result.error());
    auto db_result = Tensor::zeros(DType::f32, Shape{channels});
    if (!db_result) return std::unexpected(db_result.error());
    Tensor dx = std::move(*dx_result);
    Tensor ds = std::move(*ds_result);
    Tensor db = std::move(*db_result);

    std::vector<Sum> sum_dy(channels), sum_dyx(channels);
    std::vector<double> means(channels, 0.0), inverse(channels, 0.0), gammas(channels, 0.0);
    const std::size_t per_channel = count / channels;
    for (std::size_t c = 0; c < channels; ++c) {
        if (stop.stop_requested()) return std::unexpected(failure(ErrorCode::cancelled, "batch norm backward cancelled"));
        auto gamma = parameter(scale, c);
        if (!gamma) return std::unexpected(gamma.error());
        if (!std::isfinite(*gamma)) return std::unexpected(failure(ErrorCode::invalid_data, "scale contains a nonfinite value"));
        gammas[c] = *gamma;
        if (training) {
            if (per_channel != 0) {
                Sum total;
                for (std::size_t linear = 0; linear < count; ++linear) {
                    auto idx = index_from_linear(input.shape(), linear);
                    if (idx[axis] != c) continue;
                    auto x = read_f32(input, idx);
                    if (!x) return std::unexpected(x.error());
                    if (!std::isfinite(*x)) return std::unexpected(failure(ErrorCode::invalid_data, "input contains a nonfinite value"));
                    total.add(*x);
                }
                means[c] = total.result() / static_cast<double>(per_channel);
                double variance_sum = 0.0;
                for (std::size_t linear = 0; linear < count; ++linear) {
                    auto idx = index_from_linear(input.shape(), linear);
                    if (idx[axis] != c) continue;
                    auto x = read_f32(input, idx);
                    if (!x) return std::unexpected(x.error());
                    const double d = static_cast<double>(*x) - means[c];
                    variance_sum += d * d;
                }
                const double var = variance_sum / static_cast<double>(per_channel);
                const double denom = var + static_cast<double>(epsilon);
                if (!(denom > 0.0) || !std::isfinite(denom))
                    return std::unexpected(failure(ErrorCode::invalid_data, "normalization denominator must be finite and positive"));
                inverse[c] = 1.0 / std::sqrt(denom);
            }
        } else {
            auto m = parameter(mean, c);
            auto v = parameter(variance, c);
            if (!m) return std::unexpected(m.error());
            if (!v) return std::unexpected(v.error());
            if (!std::isfinite(*m) || !std::isfinite(*v) || *v < 0.0f)
                return std::unexpected(failure(ErrorCode::invalid_data, "mean and variance must be finite and variance nonnegative"));
            means[c] = *m;
            const double denom = static_cast<double>(*v) + static_cast<double>(epsilon);
            if (per_channel != 0 && (!(denom > 0.0) || !std::isfinite(denom)))
                return std::unexpected(failure(ErrorCode::invalid_data, "normalization denominator must be finite and positive"));
            if (denom > 0.0) inverse[c] = 1.0 / std::sqrt(denom);
        }
    }

    for (std::size_t linear = 0; linear < count; ++linear) {
        if ((linear & 1023u) == 0 && stop.stop_requested())
            return std::unexpected(failure(ErrorCode::cancelled, "batch norm backward cancelled"));
        auto idx = index_from_linear(input.shape(), linear);
        const std::size_t c = idx[axis];
        auto x = read_f32(input, idx);
        auto dy = read_f32(output_gradient, idx);
        if (!x) return std::unexpected(x.error());
        if (!dy) return std::unexpected(dy.error());
        if (!std::isfinite(*x) || !std::isfinite(*dy))
            return std::unexpected(failure(ErrorCode::invalid_data, "input or output gradient contains a nonfinite value"));
        const double xhat = (static_cast<double>(*x) - means[c]) * inverse[c];
        sum_dy[c].add(*dy);
        sum_dyx[c].add(static_cast<double>(*dy) * xhat);
    }
    for (std::size_t c = 0; c < channels; ++c) {
        if (!std::isfinite(sum_dyx[c].result()) || !std::isfinite(sum_dy[c].result()) ||
            std::abs(sum_dyx[c].result()) > std::numeric_limits<float>::max() ||
            std::abs(sum_dy[c].result()) > std::numeric_limits<float>::max())
            return std::unexpected(failure(ErrorCode::overflow, "batch norm parameter gradient is outside finite F32"));
        const std::size_t idx[] = {c};
        auto a = write_f32(ds.view(), idx, static_cast<float>(sum_dyx[c].result()));
        auto b = write_f32(db.view(), idx, static_cast<float>(sum_dy[c].result()));
        if (!a) return std::unexpected(a.error());
        if (!b) return std::unexpected(b.error());
    }
    for (std::size_t linear = 0; linear < count; ++linear) {
        if ((linear & 1023u) == 0 && stop.stop_requested())
            return std::unexpected(failure(ErrorCode::cancelled, "batch norm backward cancelled"));
        auto idx = index_from_linear(input.shape(), linear);
        const std::size_t c = idx[axis];
        auto x = read_f32(input, idx);
        auto dy = read_f32(output_gradient, idx);
        if (!x) return std::unexpected(x.error());
        if (!dy) return std::unexpected(dy.error());
        const double xhat = (static_cast<double>(*x) - means[c]) * inverse[c];
        double value;
        if (training) {
            value = per_channel == 0 ? 0.0 : gammas[c] * inverse[c] / static_cast<double>(per_channel) *
                (static_cast<double>(per_channel) * *dy - sum_dy[c].result() - xhat * sum_dyx[c].result());
        } else {
            value = gammas[c] * inverse[c] * *dy;
        }
        if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
            return std::unexpected(failure(ErrorCode::invalid_data, "gradient result is not representable as F32"));
        auto written = write_f32(dx.view(), idx, static_cast<float>(value));
        if (!written) return std::unexpected(written.error());
    }
    return BatchNormBackwardResult{std::move(dx), std::move(ds), std::move(db)};
}

TensorView unused_view() { return {}; }

} // namespace

Result<BatchNormBackwardResult> batch_norm_training_backward(
    TensorView input, TensorView output_gradient, TensorView scale,
    float epsilon, std::size_t channel_axis, std::stop_token stop) {
    return compute_backward(input, output_gradient, scale, unused_view(), unused_view(),
                            epsilon, channel_axis, true, stop);
}

Result<BatchNormBackwardResult> batch_norm_inference_backward(
    TensorView input, TensorView output_gradient, TensorView scale,
    TensorView mean, TensorView variance, float epsilon,
    std::size_t channel_axis, std::stop_token stop) {
    return compute_backward(input, output_gradient, scale, mean, variance,
                            epsilon, channel_axis, false, stop);
}

} // namespace cx::tensor
