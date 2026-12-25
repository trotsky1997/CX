// SPDX-License-Identifier: Apache-2.0
#include "sequence_token_logprobs.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace cx::tensor {
Result<SequenceTokenLogProbabilities> sequence_token_log_probabilities(
    TensorView logits, std::span<const std::size_t> labels,
    std::span<const std::uint8_t> mask, std::span<const float> upstream_weights) {
    return detail::guard([&]() -> Result<SequenceTokenLogProbabilities> {
        if (auto status = detail::f32_view(logits); !status) return std::unexpected(status.error());
        const auto& shape = logits.shape();
        if (shape.size() != 3) return detail::fail(ErrorCode::invalid_shape, "Token logits require [batch,time,vocab]");
        auto count = elements({shape[0], shape[1]});
        if (!count) return std::unexpected(count.error());
        if (labels.size() != *count || (!mask.empty() && mask.size() != *count) ||
            (!upstream_weights.empty() && upstream_weights.size() != *count))
            return detail::fail(ErrorCode::invalid_shape, "One label, mask entry and optional weight are required per position");
        for (std::size_t p = 0; p < *count; ++p) {
            if (!mask.empty() && mask[p] > 1) return detail::fail(ErrorCode::invalid_data, "Token mask entries must be zero or one");
            if (!mask.empty() && !mask[p]) continue;
            if (labels[p] >= shape[2]) return detail::fail(ErrorCode::index, "Active token label is outside the vocabulary");
            if (!upstream_weights.empty() && !std::isfinite(upstream_weights[p]))
                return detail::fail(ErrorCode::invalid_data, "Active token weight must be finite");
        }
        auto normalized = log_softmax(logits, 2);
        if (!normalized) return std::unexpected(normalized.error());
        auto values = Tensor::allocate(DType::f32, {shape[0],shape[1]});
        if (!values) return std::unexpected(values.error());
        auto gradient = Tensor::allocate(DType::f32, shape);
        if (!gradient) return std::unexpected(gradient.error());
        for (std::size_t b=0; b<shape[0]; ++b) for (std::size_t t=0; t<shape[1]; ++t) {
            const auto p=b*shape[1]+t;
            if (!mask.empty() && !mask[p]) continue;
            auto selected=read_f32(normalized->view(),std::array<std::size_t,3>{b,t,labels[p]});
            if (!selected) return std::unexpected(selected.error());
            auto written=write_f32(values->view(),std::array<std::size_t,2>{b,t},*selected);
            if (!written) return std::unexpected(written.error());
            const float weight=upstream_weights.empty()?1.0f:upstream_weights[p];
            // Sum the non-selected probabilities directly rather than
            // subtracting a near-one rounded probability for the selected
            // class. Widen exp and multiply by the upstream before F32
            // conversion, retaining small but representable weighted tails.
            double other_probability=0.0;
            for (std::size_t c=0;c<shape[2];++c) {
                if(c==labels[p])continue;
                const std::array<std::size_t,3> index{b,t,c};
                auto lp=read_f32(normalized->view(),index);
                if (!lp) return std::unexpected(lp.error());
                const double probability=std::exp(static_cast<double>(*lp));
                other_probability+=probability;
                const float derivative=weight==0?0.0f:static_cast<float>(-static_cast<double>(weight)*probability);
                auto stored=write_f32(gradient->view(),index,derivative);
                if (!stored) return std::unexpected(stored.error());
            }
            if(std::isnan(*selected))other_probability=std::numeric_limits<double>::quiet_NaN();
            else if(std::isfinite(other_probability))other_probability=std::min(1.0,other_probability);
            const auto target_derivative=weight==0?0.0f:static_cast<float>(static_cast<double>(weight)*other_probability);
            auto target_written=write_f32(gradient->view(),std::array<std::size_t,3>{b,t,labels[p]},target_derivative);
            if(!target_written)return std::unexpected(target_written.error());
        }
        return SequenceTokenLogProbabilities{std::move(*values),std::move(*gradient)};
    });
}
} // namespace cx::tensor
