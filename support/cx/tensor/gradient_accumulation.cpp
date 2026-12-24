#include "gradient_accumulation.hpp"
#include "ops.hpp"
#include "cpu_detail.hpp"
#include <limits>
namespace cx::tensor {
Result<void> GradientAccumulator::accumulate(std::span<const TensorView> gradients){
    if(gradients.empty()||(count_&&sum_.size()!=gradients.size()))
        return std::unexpected(Error{ErrorCode::invalid_shape,"Wrong gradient count"});
    if(count_==std::numeric_limits<std::size_t>::max())return std::unexpected(Error{ErrorCode::overflow,"Microbatch count overflow"});
    std::vector<Tensor> next;next.reserve(gradients.size());
    for(std::size_t i=0;i<gradients.size();++i){
        if(auto check=detail::f32_view(gradients[i]);!check)return std::unexpected(check.error());
        if(count_&&sum_[i].shape()!=gradients[i].shape())return std::unexpected(Error{ErrorCode::invalid_shape,"Gradient shape changed"});
        auto tensor=count_?binary(BinaryOp::add,sum_[i].view(),gradients[i]):pack(gradients[i]);
        if(!tensor)return std::unexpected(tensor.error());next.push_back(std::move(*tensor));
    }
    sum_=std::move(next);++count_;return {};
}
Result<void> GradientAccumulator::accumulate_graph(const Graph& graph,std::span<const InputBinding> inputs,
    NodeId loss,std::span<const NodeId> parameters,std::stop_token stop){
    auto gradients=differentiate(graph,inputs,loss,parameters,stop);
    if(!gradients)return std::unexpected(gradients.error());
    std::vector<TensorView> views;views.reserve(gradients->size());
    for(const auto& gradient:*gradients)views.push_back(gradient.view());
    return accumulate(views);
}
Result<std::vector<Tensor>> GradientAccumulator::mean() const{
    if(!count_)return std::unexpected(Error{ErrorCode::invalid_data,"No accumulated gradients"});
    std::vector<Tensor> result;result.reserve(sum_.size());
    for(const auto& gradient:sum_){
        auto average=scale(gradient.view(),1.0f/static_cast<float>(count_));
        if(!average)return std::unexpected(average.error());result.push_back(std::move(*average));
    }
    return result;
}
}
