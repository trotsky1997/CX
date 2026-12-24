#include "cross_entropy_backward.hpp"
#include "ops.hpp"
#include <cmath>
namespace cx::tensor {
Result<Tensor> cross_entropy_backward(TensorView logits,std::span<const std::size_t> labels,float upstream,CrossEntropyOptions options){
    if(!std::isfinite(upstream))return std::unexpected(Error{ErrorCode::invalid_data,"Nonfinite upstream cross-entropy gradient"});
    auto result=cross_entropy(logits,labels,options);
    if(!result)return std::unexpected(result.error());
    return scale(result->gradient.view(),upstream);
}
}
