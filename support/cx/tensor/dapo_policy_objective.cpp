// SPDX-License-Identifier: Apache-2.0
#include "dapo_policy_objective.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace cx::tensor {
Result<DapoPolicyObjective> dapo_policy_objective(TensorView current,TensorView old,
    std::span<const double> advantages,std::span<const std::uint8_t> mask,DapoPolicyOptions options) {
    return detail::guard([&]() -> Result<DapoPolicyObjective> {
        if(auto status=detail::f32_view(current);!status) return std::unexpected(status.error());
        if(auto status=detail::f32_view(old);!status) return std::unexpected(status.error());
        const auto& shape=current.shape();
        if(shape.size()!=2 || old.shape()!=shape || advantages.size()!=shape[0])
            return detail::fail(ErrorCode::incompatible_shape,"DAPO requires [batch,time] and one advantage per row");
        auto count=elements(shape);
        if(!count) return std::unexpected(count.error());
        if(mask.size()!=*count || !(options.low>0 && options.low<1) || !(options.high>0 && options.high<=2))
            return detail::fail(ErrorCode::invalid_data,"DAPO mask or asymmetric clipping range is invalid");
        std::size_t active=0,clipped_count=0;
        for(auto byte:mask) {
            if(byte>1) return detail::fail(ErrorCode::invalid_data,"DAPO mask requires zero or one");
            active+=byte;
        }
        for(auto advantage:advantages)
            if(!std::isfinite(advantage)) return detail::fail(ErrorCode::invalid_data,"DAPO advantage is not finite");
        const auto tokens=options.normalization_tokens?options.normalization_tokens:active;
        if(tokens<active) return detail::fail(ErrorCode::invalid_data,"DAPO normalization is smaller than active response count");
        auto gradient=Tensor::zeros(DType::f32,shape);
        if(!gradient) return std::unexpected(gradient.error());
        if(!active) return DapoPolicyObjective{0,0,0,0,0,0,std::move(*gradient)};
        double loss=0,kl=0,min_ratio=std::numeric_limits<double>::infinity(),max_ratio=0;
        for(std::size_t b=0;b<shape[0];++b) for(std::size_t t=0;t<shape[1];++t) {
            if(!mask[b*shape[1]+t]) continue;
            const Shape index{b,t};
            auto now=read_f32(current,index),before=read_f32(old,index);
            if(!now) return std::unexpected(now.error());
            if(!before) return std::unexpected(before.error());
            if(!std::isfinite(*now)||!std::isfinite(*before))
                return detail::fail(ErrorCode::invalid_data,"DAPO selected log probability is not finite");
            const auto delta=double(*now)-double(*before);
            const auto ratio=std::exp(delta);
            if(!std::isfinite(ratio)) return detail::fail(ErrorCode::overflow,"DAPO policy ratio overflows");
            const auto direct=advantages[b]*ratio;
            const auto bounded=advantages[b]*std::clamp(ratio,1.0-options.low,1.0+options.high);
            if(!std::isfinite(direct)||!std::isfinite(bounded))
                return detail::fail(ErrorCode::overflow,"DAPO advantage-weighted ratio overflows");
            const bool clipped=direct>bounded;
            const double derivative=clipped?0:-direct/double(tokens);
            if(std::abs(derivative)>std::numeric_limits<float>::max())
                return detail::fail(ErrorCode::overflow,"DAPO log-probability gradient exceeds F32");
            auto written=write_f32(gradient->view(),index,static_cast<float>(derivative));
            if(!written) return std::unexpected(written.error());
            loss-=std::min(direct,bounded)/double(tokens);
            kl+=ratio-1.0-delta;
            min_ratio=std::min(min_ratio,ratio);
            max_ratio=std::max(max_ratio,ratio);
            clipped_count+=clipped;
        }
        if(!std::isfinite(loss)||!std::isfinite(kl))
            return detail::fail(ErrorCode::overflow,"DAPO accumulated objective overflows");
        return DapoPolicyObjective{loss,kl,min_ratio,max_ratio,active,clipped_count,std::move(*gradient)};
    });
}
} // namespace cx::tensor
