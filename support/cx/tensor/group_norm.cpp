// SPDX-License-Identifier: Apache-2.0
#include "group_norm.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <vector>

namespace cx::tensor {
namespace {

Result<void> validate_input(TensorView input, float epsilon) {
    if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
    if (input.shape().size() != 4 || input.shape()[1] == 0)
        return detail::fail(ErrorCode::invalid_shape, "Normalization requires NCHW with positive C");
    if (!std::isfinite(epsilon) || epsilon < 0)
        return detail::fail(ErrorCode::invalid_data, "Epsilon must be finite and nonnegative");
    return {};
}

Result<std::vector<double>> read_channels(TensorView view, std::size_t channels,
                                          bool variance = false) {
    if (auto r = detail::f32_view(view); !r) return std::unexpected(r.error());
    if (view.shape().size() != 1 || view.shape()[0] != channels)
        return detail::fail(ErrorCode::invalid_shape, "Expected a vector of length C");
    std::vector<double> values(channels);
    for (std::size_t c = 0; c < channels; ++c) {
        const Shape index{c};
        auto value = read_f32(view, index);
        if (!value) return std::unexpected(value.error());
        if (!std::isfinite(*value) || (variance && *value < 0))
            return detail::fail(ErrorCode::invalid_data, "Invalid normalization parameter");
        values[c] = *value;
    }
    return values;
}

Result<void> normalize_element(TensorView input, MutableTensorView output,
                               const Shape& index, double mean, double denominator,
                               double scale, double bias) {
    auto value = read_f32(input, index);
    if (!value) return std::unexpected(value.error());
    if (!std::isfinite(*value))
        return detail::fail(ErrorCode::invalid_data, "Normalization input must be finite");
    const double result = (static_cast<double>(*value) - mean) / denominator * scale + bias;
    return write_f32(output, index, static_cast<float>(result));
}

} // namespace

Result<Tensor> group_norm(TensorView input, std::size_t groups,
                          TensorView scale, TensorView bias, float epsilon) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = validate_input(input, epsilon); !r) return std::unexpected(r.error());
        const auto& shape = input.shape();
        const auto channels = shape[1];
        if (!groups || channels % groups != 0)
            return detail::fail(ErrorCode::invalid_shape, "Groups must be positive and divide C");
        auto scales = read_channels(scale, channels);
        if (!scales) return std::unexpected(scales.error());
        auto biases = read_channels(bias, channels);
        if (!biases) return std::unexpected(biases.error());
        auto output = Tensor::allocate(DType::f32, shape);
        if (!output) return std::unexpected(output.error());
        if (!shape[0] || !shape[2] || !shape[3]) return std::move(*output);
        auto destination = output->view();
        const auto width = channels / groups;
        for (std::size_t n = 0; n < shape[0]; ++n) {
            for (std::size_t g = 0; g < groups; ++g) {
                const auto begin = g * width;
                const auto end = begin + width;
                double sum = 0, correction = 0, m2 = 0, count = 0;
                for (std::size_t c = begin; c < end; ++c)
                    for (std::size_t h = 0; h < shape[2]; ++h)
                        for (std::size_t w = 0; w < shape[3]; ++w) {
                            const Shape index{n, c, h, w};
                            auto value = read_f32(input, index);
                            if (!value) return std::unexpected(value.error());
                            if (!std::isfinite(*value))
                                return detail::fail(ErrorCode::invalid_data, "Normalization input must be finite");
                            ++count;
                            const double term=*value,next=sum+term;
                            correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                            sum=next;
                        }
                const double mean=(sum+correction)/count;
                for (std::size_t c=begin;c<end;++c)
                    for (std::size_t h=0;h<shape[2];++h)
                        for (std::size_t w=0;w<shape[3];++w) {
                            auto x=read_f32(input,Shape{n,c,h,w});
                            if(!x)return std::unexpected(x.error());
                            const double delta=static_cast<double>(*x)-mean;
                            m2+=delta*delta;
                        }
                const double denominator = std::sqrt(m2 / count + static_cast<double>(epsilon));
                if (!(denominator > 0))
                    return detail::fail(ErrorCode::invalid_data, "Normalization denominator is zero");
                for (std::size_t c = begin; c < end; ++c)
                    for (std::size_t h = 0; h < shape[2]; ++h)
                        for (std::size_t w = 0; w < shape[3]; ++w) {
                            const Shape index{n, c, h, w};
                            auto r = normalize_element(input, destination, index, mean, denominator,
                                                       (*scales)[c], (*biases)[c]);
                            if (!r) return std::unexpected(r.error());
                        }
            }
        }
        return std::move(*output);
    });
}

Result<Tensor> batch_norm(TensorView input, TensorView scale, TensorView bias,
                          TensorView mean, TensorView variance, float epsilon) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = validate_input(input, epsilon); !r) return std::unexpected(r.error());
        const auto& shape = input.shape();
        const auto channels = shape[1];
        auto scales = read_channels(scale, channels);
        if (!scales) return std::unexpected(scales.error());
        auto biases = read_channels(bias, channels);
        if (!biases) return std::unexpected(biases.error());
        auto means = read_channels(mean, channels);
        if (!means) return std::unexpected(means.error());
        auto variances = read_channels(variance, channels, true);
        if (!variances) return std::unexpected(variances.error());
        const bool empty = !shape[0] || !shape[2] || !shape[3];
        std::vector<double> denominators(channels);
        for (std::size_t c = 0; c < channels; ++c) {
            denominators[c] = std::sqrt((*variances)[c] + static_cast<double>(epsilon));
            if (!empty && !(denominators[c] > 0))
                return detail::fail(ErrorCode::invalid_data, "Normalization denominator is zero");
        }
        auto output = Tensor::allocate(DType::f32, shape);
        if (!output) return std::unexpected(output.error());
        if (empty) return std::move(*output);
        auto destination = output->view();
        for (std::size_t n = 0; n < shape[0]; ++n)
            for (std::size_t c = 0; c < channels; ++c)
                for (std::size_t h = 0; h < shape[2]; ++h)
                    for (std::size_t w = 0; w < shape[3]; ++w) {
                        const Shape index{n, c, h, w};
                        auto r = normalize_element(input, destination, index, (*means)[c],
                                                   denominators[c], (*scales)[c], (*biases)[c]);
                        if (!r) return std::unexpected(r.error());
                    }
        return std::move(*output);
    });
}

} // namespace cx::tensor
