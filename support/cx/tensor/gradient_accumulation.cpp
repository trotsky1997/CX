#include "gradient_accumulation.hpp"
#include "ops.hpp"
#include "cpu_detail.hpp"
#include <limits>
#include <cmath>
#include <algorithm>
#include <cstring>
namespace cx::tensor {
Result<void> GradientAccumulator::accumulate(std::span<const TensorView> gradients) {
    return accumulate(gradients,std::stop_token{});
}
Result<void> GradientAccumulator::accumulate(std::span<const TensorView> gradients,std::stop_token stop) {
    return accumulated_.accumulate(gradients,1,stop);
}
Result<void> GradientAccumulator::accumulate_graph(const Graph& graph,std::span<const InputBinding> inputs,
    NodeId loss,std::span<const NodeId> parameters,std::stop_token stop) {
    return accumulated_.accumulate_graph(graph,inputs,loss,parameters,1,stop);
}
Result<void> GradientAccumulator::accumulate_graph_seeded(const Graph& graph,
    std::span<const InputBinding> inputs,NodeId output,TensorView seed,
    std::span<const NodeId> parameters,std::stop_token stop) {
    return accumulated_.accumulate_graph_seeded(graph,inputs,output,seed,parameters,1,stop);
}
Result<std::vector<Tensor>> GradientAccumulator::mean() const {
    return accumulated_.mean();
}

Result<void> WeightedGradientAccumulator::accumulate(std::span<const TensorView> gradients,
    std::size_t weight, std::stop_token stop) {
    return detail::guard([&]() -> Result<void> {
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient accumulation cancelled");
        if (!weight) return detail::fail(ErrorCode::invalid_data, "Microbatch weight must be positive");
        if (weight > std::numeric_limits<std::size_t>::max()-weight_)
            return detail::fail(ErrorCode::overflow, "Microbatch weight overflow");
        if (gradients.empty() || (count_ && sums_.size()!=gradients.size()))
            return detail::fail(ErrorCode::invalid_shape, "Wrong gradient count");
        std::vector<Accumulated> next;
        next.reserve(gradients.size());
        for (std::size_t i=0;i<gradients.size();++i) {
            const auto view=gradients[i];
            if (auto check=detail::f32_view(view); !check) return std::unexpected(check.error());
            if (count_ && sums_[i].shape!=view.shape())
                return detail::fail(ErrorCode::invalid_shape, "Gradient shape changed");
            auto n=elements(view.shape()); if (!n) return std::unexpected(n.error());
            Accumulated part{view.shape(),std::vector<double>(*n)};
            for (std::size_t k=0;k<*n;++k) {
                if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient accumulation cancelled");
                auto value=detail::linear(view,k); if (!value) return std::unexpected(value.error());
                if (!std::isfinite(*value)) return detail::fail(ErrorCode::invalid_data, "Weighted gradients must be finite");
                part.values[k]=(count_?sums_[i].values[k]:0.0)+static_cast<double>(*value)*static_cast<double>(weight);
            }
            next.push_back(std::move(part));
        }
        if (stop.stop_requested()) return detail::fail(ErrorCode::cancelled, "Gradient accumulation cancelled");
        sums_=std::move(next); weight_+=weight; ++count_;
        return {};
    });
}
Result<void> WeightedGradientAccumulator::accumulate_graph(const Graph& graph,
    std::span<const InputBinding> inputs, NodeId loss, std::span<const NodeId> parameters,
    std::size_t weight, std::stop_token stop) {
    return detail::guard([&]() -> Result<void> {
        auto gradients=differentiate(graph,inputs,loss,parameters,stop);
        if (!gradients) return std::unexpected(gradients.error());
        std::vector<TensorView> views; views.reserve(gradients->size());
        for (const auto& gradient:*gradients) views.push_back(gradient.view());
        return accumulate(views,weight,stop);
    });
}
Result<void> WeightedGradientAccumulator::accumulate_graph_seeded(const Graph& graph,
    std::span<const InputBinding> inputs, NodeId output, TensorView seed,
    std::span<const NodeId> parameters, std::size_t weight, std::stop_token stop) {
    return detail::guard([&]() -> Result<void> {
        auto gradients=differentiate_seeded(graph,inputs,output,seed,parameters,stop);
        if (!gradients) return std::unexpected(gradients.error());
        std::vector<TensorView> views; views.reserve(gradients->size());
        for (const auto& gradient:*gradients) views.push_back(gradient.view());
        return accumulate(views,weight,stop);
    });
}
Result<std::vector<Tensor>> WeightedGradientAccumulator::mean() const {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        if (!weight_) return detail::fail(ErrorCode::invalid_data, "No accumulated gradients");
        std::vector<Tensor> result; result.reserve(sums_.size());
        for (const auto& part:sums_) {
            auto tensor=Tensor::allocate(DType::f32,part.shape); if (!tensor) return std::unexpected(tensor.error());
            for (std::size_t k=0;k<part.values.size();++k) {
                const double mean=part.values[k]/static_cast<double>(weight_);
                // The mathematical weighted mean is bounded by finite F32
                // inputs. Clamp only a possible double-rounding excursion.
                const double limit=std::numeric_limits<float>::max();
                auto status=detail::linear(tensor->view(),k,static_cast<float>(std::max(-limit,std::min(limit,mean))));
                if (!status) return std::unexpected(status.error());
            }
            result.push_back(std::move(*tensor));
        }
        return result;
    });
}

Result<void> WeightedGradientAccumulator::merge(const WeightedGradientAccumulator& source,std::stop_token stop) {
    return detail::guard([&]() -> Result<void> {
        if (stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Gradient merge cancelled");
        if (this==&source)return detail::fail(ErrorCode::invalid_data,"Cannot merge accumulator into itself");
        if (!source.count_)return {};
        if (source.count_>std::numeric_limits<std::size_t>::max()-count_ ||
            source.weight_>std::numeric_limits<std::size_t>::max()-weight_)
            return detail::fail(ErrorCode::overflow,"Gradient merge counter overflow");
        if (count_ && sums_.size()!=source.sums_.size())
            return detail::fail(ErrorCode::invalid_shape,"Gradient merge member count differs");
        std::vector<Accumulated> next;next.reserve(source.sums_.size());
        for(std::size_t i=0;i<source.sums_.size();++i) {
            const auto& part=source.sums_[i];
            if (count_ && sums_[i].shape!=part.shape)
                return detail::fail(ErrorCode::invalid_shape,"Gradient merge shape differs");
            Accumulated combined{part.shape,std::vector<double>(part.values.size())};
            for(std::size_t j=0;j<part.values.size();++j) {
                if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Gradient merge cancelled");
                combined.values[j]=(count_?sums_[i].values[j]:0.0)+part.values[j];
                if(!std::isfinite(combined.values[j]))return detail::fail(ErrorCode::overflow,"Gradient merge sum overflow");
            }
            next.push_back(std::move(combined));
        }
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Gradient merge cancelled");
        sums_=std::move(next);count_+=source.count_;weight_+=source.weight_;
        return {};
    });
}
Result<std::vector<Tensor>> WeightedGradientAccumulator::weighted_sums() const {
    return detail::guard([&]() -> Result<std::vector<Tensor>> {
        std::vector<Tensor> result;result.reserve(sums_.size());
        for (const auto& part:sums_) {
            auto tensor=Tensor::from_bytes(DType::f64,part.shape,
                std::as_bytes(std::span<const double>(part.values)));
            if (!tensor) return std::unexpected(tensor.error());
            result.push_back(std::move(*tensor));
        }
        return result;
    });
}
Result<WeightedGradientAccumulator> WeightedGradientAccumulator::from_sums(
    std::span<const TensorView> sums,std::size_t microbatches,std::size_t total_weight) {
    return detail::guard([&]() -> Result<WeightedGradientAccumulator> {
        if ((!microbatches && (total_weight || !sums.empty())) ||
            (microbatches && (total_weight<microbatches || sums.empty())))
            return detail::fail(ErrorCode::invalid_data,"Invalid weighted gradient snapshot counts");
        WeightedGradientAccumulator result;
        result.sums_.reserve(sums.size());
        for (auto sum:sums) {
            if (sum.dtype()!=DType::f64) return detail::fail(ErrorCode::dtype,"Weighted snapshot sums must be F64");
            auto packed=pack(sum);if(!packed)return std::unexpected(packed.error());
            auto count=elements(sum.shape());if(!count)return std::unexpected(count.error());
            Accumulated part{sum.shape(),std::vector<double>(*count)};
            if (*count) std::memcpy(part.values.data(),packed->view().storage.data(),part.values.size()*sizeof(double));
            for (auto value:part.values)
                if (!std::isfinite(value))
                    return detail::fail(ErrorCode::invalid_data,"Invalid weighted snapshot sum");
            result.sums_.push_back(std::move(part));
        }
        result.count_=microbatches;result.weight_=total_weight;
        return result;
    });
}

}
