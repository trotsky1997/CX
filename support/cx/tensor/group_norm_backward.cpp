// SPDX-License-Identifier: Apache-2.0
#include "group_norm_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>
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

Result<void> validate_channels(TensorView view, std::size_t channels) {
    if (auto r = detail::f32_view(view); !r) return std::unexpected(r.error());
    if (view.shape().size() != 1 || view.shape()[0] != channels)
        return detail::fail(ErrorCode::invalid_shape, "Expected a vector of length C");
    return {};
}

Result<double> finite_value(TensorView view, const Shape& index) {
    auto value = read_f32(view, index);
    if (!value) return std::unexpected(value.error());
    if (!std::isfinite(*value))
        return detail::fail(ErrorCode::invalid_data, "Normalization values must be finite");
    return static_cast<double>(*value);
}

Result<void> check_stop(std::stop_token stop) {
    if (stop.stop_requested())
        return detail::fail(ErrorCode::invalid_data, "Group normalization backward cancelled");
    return {};
}

} // namespace

Result<GroupNormBackwardResult> group_norm_backward(
    TensorView input, TensorView output_gradient, std::size_t groups,
    TensorView scale, TensorView bias, float epsilon, std::stop_token stop) {
    return detail::guard([&]() -> Result<GroupNormBackwardResult> {
        if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(output_gradient); !r) return std::unexpected(r.error());
        const auto& shape = input.shape();
        if (shape.size() != 4 || shape[1] == 0)
            return detail::fail(ErrorCode::invalid_shape, "Normalization requires NCHW with positive C");
        if (output_gradient.shape() != shape)
            return detail::fail(ErrorCode::invalid_shape, "Output gradient must match input shape");
        const auto channels = shape[1];
        if (!groups || channels % groups != 0)
            return detail::fail(ErrorCode::invalid_shape, "Groups must be positive and divide C");
        if (!std::isfinite(epsilon) || epsilon < 0)
            return detail::fail(ErrorCode::invalid_data, "Epsilon must be finite and nonnegative");
        if (auto r = validate_channels(scale, channels); !r) return std::unexpected(r.error());
        if (auto r = validate_channels(bias, channels); !r) return std::unexpected(r.error());
        if (auto r = check_stop(stop); !r) return std::unexpected(r.error());

        std::vector<double> scales(channels);
        std::vector<Sum> dscale(channels), dbias(channels);
        for (std::size_t c = 0; c < channels; ++c) {
            if (auto r = check_stop(stop); !r) return std::unexpected(r.error());
            auto s = finite_value(scale, Shape{c});
            if (!s) return std::unexpected(s.error());
            auto b = finite_value(bias, Shape{c});
            if (!b) return std::unexpected(b.error());
            scales[c] = *s;
        }

        auto dx = Tensor::allocate(DType::f32, shape);
        if (!dx) return std::unexpected(dx.error());
        auto ds = Tensor::allocate(DType::f32, Shape{channels});
        if (!ds) return std::unexpected(ds.error());
        auto db = Tensor::allocate(DType::f32, Shape{channels});
        if (!db) return std::unexpected(db.error());
        auto dx_view = dx->view();
        auto ds_view = ds->view();
        auto db_view = db->view();
        const auto width = channels / groups;

        // Avoid multiplying dimensions for the count. Empty dimensions require
        // no statistics or input writes, but parameter gradients are still zero.
        if (shape[0] && shape[2] && shape[3]) {
            for (std::size_t n = 0; n < shape[0]; ++n) {
                for (std::size_t g = 0; g < groups; ++g) {
                    const auto begin = g * width;
                    const auto end = begin + width;
                    Sum total;
                    double m2 = 0, count = 0;
                    // Match the forward compensated mean and centered variance.
                    for (std::size_t c = begin; c < end; ++c)
                        for (std::size_t h = 0; h < shape[2]; ++h) {
                            if (auto r = check_stop(stop); !r) return std::unexpected(r.error());
                            for (std::size_t w = 0; w < shape[3]; ++w) {
                                auto x = finite_value(input, Shape{n, c, h, w});
                                if (!x) return std::unexpected(x.error());
                                ++count;
                                total.add(*x);
                            }
                        }
                    const double mean=total.result()/count;
                    for (std::size_t c=begin;c<end;++c)
                        for (std::size_t h=0;h<shape[2];++h) {
                            if (auto r=check_stop(stop);!r)return std::unexpected(r.error());
                            for (std::size_t w=0;w<shape[3];++w) {
                                auto x=finite_value(input,Shape{n,c,h,w});
                                if(!x)return std::unexpected(x.error());
                                const double delta=*x-mean;
                                m2+=delta*delta;
                            }
                        }
                    const double denominator = std::sqrt(m2 / count + static_cast<double>(epsilon));
                    if (!(denominator > 0))
                        return detail::fail(ErrorCode::invalid_data, "Normalization denominator is zero");
                    const double inv_std = 1.0 / denominator;
                    Sum sum_dhat, sum_dhat_xhat;
                    for (std::size_t c = begin; c < end; ++c)
                        for (std::size_t h = 0; h < shape[2]; ++h) {
                            if (auto r = check_stop(stop); !r) return std::unexpected(r.error());
                            for (std::size_t w = 0; w < shape[3]; ++w) {
                                const Shape index{n, c, h, w};
                                auto x = finite_value(input, index);
                                if (!x) return std::unexpected(x.error());
                                auto dy = finite_value(output_gradient, index);
                                if (!dy) return std::unexpected(dy.error());
                                const double xhat = (*x - mean) * inv_std;
                                const double dhat = *dy * scales[c];
                                sum_dhat.add(dhat);
                                sum_dhat_xhat.add(dhat * xhat);
                                dscale[c].add(*dy * xhat);
                                dbias[c].add(*dy);
                            }
                        }
                    const double avg_dhat = sum_dhat.result() / count;
                    const double avg_dhat_xhat = sum_dhat_xhat.result() / count;
                    for (std::size_t c = begin; c < end; ++c)
                        for (std::size_t h = 0; h < shape[2]; ++h) {
                            if (auto r = check_stop(stop); !r) return std::unexpected(r.error());
                            for (std::size_t w = 0; w < shape[3]; ++w) {
                                const Shape index{n, c, h, w};
                                auto x = finite_value(input, index);
                                if (!x) return std::unexpected(x.error());
                                auto dy = finite_value(output_gradient, index);
                                if (!dy) return std::unexpected(dy.error());
                                const double xhat = (*x - mean) * inv_std;
                                const double dhat = *dy * scales[c];
                                const double value = inv_std * (dhat - avg_dhat - xhat * avg_dhat_xhat);
                                auto r = write_f32(dx_view, index, static_cast<float>(value));
                                if (!r) return std::unexpected(r.error());
                            }
                        }
                }
            }
        }
        for (std::size_t c = 0; c < channels; ++c) {
            if (auto r = check_stop(stop); !r) return std::unexpected(r.error());
            const Shape index{c};
            auto s = write_f32(ds_view, index, static_cast<float>(dscale[c].result()));
            if (!s) return std::unexpected(s.error());
            auto b = write_f32(db_view, index, static_cast<float>(dbias[c].result()));
            if (!b) return std::unexpected(b.error());
        }
        return GroupNormBackwardResult{std::move(*dx), std::move(*ds), std::move(*db)};
    });
}

} // namespace cx::tensor
