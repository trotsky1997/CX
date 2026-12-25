// SPDX-License-Identifier: Apache-2.0
#include "tensordot_backward.hpp"
#include "cpu_detail.hpp"
#include <cmath>

namespace cx::tensor {

Result<std::pair<Tensor, Tensor>> tensordot_backward(
    TensorView a, TensorView b, TensorView output_gradient,
    std::span<const std::size_t> axes_a,
    std::span<const std::size_t> axes_b,
    std::size_t max_bytes) {
    return detail::guard([&]() -> Result<std::pair<Tensor, Tensor>> {
        auto status_a = detail::f32_view(a);
        if (!status_a) return std::unexpected(status_a.error());
        auto status_b = detail::f32_view(b);
        if (!status_b) return std::unexpected(status_b.error());
        auto status_gradient = detail::f32_view(output_gradient);
        if (!status_gradient) return std::unexpected(status_gradient.error());

        const auto rank_a = a.shape().size();
        const auto rank_b = b.shape().size();
        if (rank_a > max_rank || rank_b > max_rank)
            return detail::fail(ErrorCode::invalid_shape, "Input rank exceeds maximum");
        if (axes_a.size() != axes_b.size())
            return detail::fail(ErrorCode::invalid_axis, "Axis lists must have equal length");

        std::vector<bool> contracted_a(rank_a, false);
        std::vector<bool> contracted_b(rank_b, false);
        for (std::size_t i = 0; i < axes_a.size(); ++i) {
            const auto x = axes_a[i];
            const auto y = axes_b[i];
            if (x >= rank_a || y >= rank_b)
                return detail::fail(ErrorCode::invalid_axis, "Contraction axis out of range");
            if (contracted_a[x] || contracted_b[y])
                return detail::fail(ErrorCode::invalid_axis, "Repeated contraction axis");
            if (a.shape()[x] != b.shape()[y])
                return detail::fail(ErrorCode::incompatible_shape, "Contracted extents differ");
            contracted_a[x] = true;
            contracted_b[y] = true;
        }

        Shape output_shape;
        for (std::size_t i = 0; i < rank_a; ++i)
            if (!contracted_a[i]) output_shape.push_back(a.shape()[i]);
        for (std::size_t i = 0; i < rank_b; ++i)
            if (!contracted_b[i]) output_shape.push_back(b.shape()[i]);
        if (output_shape.size() > max_rank)
            return detail::fail(ErrorCode::invalid_shape, "Output rank exceeds maximum");
        if (output_gradient.shape() != output_shape)
            return detail::fail(ErrorCode::incompatible_shape,
                                "Output gradient shape does not match contraction output");

        auto gradient_a_result = Tensor::allocate(DType::f32, a.shape(), max_bytes);
        if (!gradient_a_result) return std::unexpected(gradient_a_result.error());
        auto gradient_b_result = Tensor::allocate(DType::f32, b.shape(), max_bytes);
        if (!gradient_b_result) return std::unexpected(gradient_b_result.error());
        Tensor gradient_a = std::move(*gradient_a_result);
        Tensor gradient_b = std::move(*gradient_b_result);

        // Each gradient element is a contraction over the opposite input's
        // free axes. Accumulate locally in F64 rather than repeatedly storing
        // F32 partial sums; no output-sized accumulation workspace is needed.
        auto accumulate = [&](bool left, MutableTensorView destination) -> Result<void> {
            auto target = left ? a : b;
            auto other = left ? b : a;
            const auto& target_axes = left ? axes_a : axes_b;
            const auto& other_axes = left ? axes_b : axes_a;
            const auto& target_contracted = left ? contracted_a : contracted_b;
            const auto& other_contracted = left ? contracted_b : contracted_a;
            Shape other_free;
            for (std::size_t d=0;d<other.shape().size();++d)
                if(!other_contracted[d])other_free.push_back(other.shape()[d]);
            auto count=elements(target.shape());
            if(!count)return std::unexpected(count.error());
            if(!*count)return {};
            auto contributions=elements(other_free);
            if(!contributions)return std::unexpected(contributions.error());
            for(std::size_t i=0;i<*count;++i) {
                auto ti=index_from_linear(target.shape(),i);
                Shape oi(other.shape().size(),0);
                for(std::size_t d=0;d<target_axes.size();++d)oi[other_axes[d]]=ti[target_axes[d]];
                double sum=0,correction=0;
                for(std::size_t j=0;j<*contributions;++j) {
                    const auto free_index=index_from_linear(other_free,j);
                    std::size_t k=0;
                    for(std::size_t d=0;d<other.shape().size();++d)
                        if(!other_contracted[d])oi[d]=free_index[k++];
                    Shape upstream_index;
                    auto append_free=[&](const Shape& index,const std::vector<bool>& contracted) {
                        for(std::size_t d=0;d<index.size();++d)
                            if(!contracted[d])upstream_index.push_back(index[d]);
                    };
                    if(left) {
                        append_free(ti,target_contracted);append_free(oi,other_contracted);
                    } else {
                        append_free(oi,other_contracted);append_free(ti,target_contracted);
                    }
                    auto upstream=read_f32(output_gradient,upstream_index);
                    if(!upstream)return std::unexpected(upstream.error());
                    auto value=read_f32(other,oi);
                    if(!value)return std::unexpected(value.error());
                    const double term=static_cast<double>(*upstream)*static_cast<double>(*value),next=sum+term;
                    if(std::isfinite(sum)&&std::isfinite(term))
                        correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                    else correction=0.0;
                    sum=next;
                }
                auto written=write_f32(destination,ti,static_cast<float>(sum+correction));
                if(!written)return std::unexpected(written.error());
            }
            return {};
        };
        auto left_status=accumulate(true,gradient_a.view());
        if(!left_status)return std::unexpected(left_status.error());
        auto right_status=accumulate(false,gradient_b.view());
        if(!right_status)return std::unexpected(right_status.error());
        return std::pair<Tensor, Tensor>{std::move(gradient_a), std::move(gradient_b)};
    });
}

} // namespace cx::tensor
