#include "cross_entropy_backward.hpp"

#include <cmath>
namespace cx::tensor {
// Internal implementation shared with loss.cpp; applies the seed before f32 rounding.
Result<LossResult> cross_entropy_scaled(TensorView,std::span<const std::size_t>,CrossEntropyOptions,float);
Result<Tensor> cross_entropy_backward(TensorView logits,std::span<const std::size_t> labels,float upstream,CrossEntropyOptions options){
    if(!std::isfinite(upstream))return std::unexpected(Error{ErrorCode::invalid_data,"Nonfinite upstream cross-entropy gradient"});
    auto result=cross_entropy_scaled(logits,labels,options,upstream);
    if(!result)return std::unexpected(result.error());
    return std::move(result->gradient);
}
}
