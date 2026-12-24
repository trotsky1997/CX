#pragma once
#include "batch_norm.hpp"
namespace cx::tensor {
Result<Tensor> cuda_batch_norm_inference(TensorView,TensorView scale,TensorView bias,
    TensorView mean,TensorView variance,float epsilon);
Result<BatchNormTrainingResult> cuda_batch_norm_training(TensorView,TensorView scale,TensorView bias,float epsilon);
}
