// SPDX-License-Identifier: Apache-2.0
#if defined(CX_LFM2_NATIVE_TENSOR)
#include "tensor_training.hpp"
#include "rollout_tensor_batch.hpp"
#include <cx/tensor/dapo_policy_objective.hpp>
#include <array>
#include <stdexcept>

namespace dapo {
struct TensorRolloutBatch::Impl {
    RolloutTensorBatch batch;
    std::size_t max_bytes;
};
TensorRolloutBatch::TensorRolloutBatch(std::span<const Problem> problems,std::span<const Rollout> rollouts,
    std::span<const std::size_t> group_sizes,std::size_t vocabulary_size,std::size_t max_bytes) {
    cx::tensor::TrainingBatchOptions options;
    options.vocab_size=vocabulary_size;options.max_bytes=max_bytes;
    auto owned=make_rollout_tensor_batch(problems,rollouts,group_sizes,options);
    impl_=std::make_unique<Impl>(Impl{std::move(owned),max_bytes});
}
TensorRolloutBatch::~TensorRolloutBatch()=default;
TensorRolloutBatch::TensorRolloutBatch(TensorRolloutBatch&&) noexcept=default;
TensorRolloutBatch& TensorRolloutBatch::operator=(TensorRolloutBatch&&) noexcept=default;
std::size_t TensorRolloutBatch::rows() const noexcept{return impl_->batch.training.batch_size;}
std::size_t TensorRolloutBatch::time() const noexcept{return impl_->batch.training.time;}
TensorResponseObjective TensorRolloutBatch::objective(std::size_t row,std::span<const float> current,
    double low,double high,std::size_t update_tokens) const {
    using namespace cx::tensor;
    const auto& batch=impl_->batch;
    if(row>=rows()||!update_tokens)throw std::invalid_argument("invalid native Tensor objective row or update token count");
    auto current_tensor=Tensor::allocate(DType::f32,{1,time()},impl_->max_bytes);
    auto old_tensor=Tensor::allocate(DType::f32,{1,time()},impl_->max_bytes);
    if(!current_tensor)throw std::runtime_error(current_tensor.error().message);
    if(!old_tensor)throw std::runtime_error(old_tensor.error().message);
    const auto mask=std::span(batch.response_mask).subspan(row*time(),time());
    std::size_t position=0;
    for(std::size_t t=0;t<time();++t)if(mask[t]){
        if(position>=current.size())throw std::invalid_argument("current log probabilities do not cover response targets");
        const std::array<std::size_t,2> index{0,t};
        auto wrote=write_f32(current_tensor->view(),index,current[position++]);
        if(!wrote)throw std::runtime_error(wrote.error().message);
        wrote=write_f32(old_tensor->view(),index,batch.old_logp[row*time()+t]);
        if(!wrote)throw std::runtime_error(wrote.error().message);
    }
    if(position!=current.size())throw std::invalid_argument("extra current log probabilities after response targets");
    const std::array<double,1> advantage{batch.advantages[row]};
    auto result=dapo_policy_objective(current_tensor->view(),old_tensor->view(),advantage,mask,{low,high,update_tokens});
    if(!result)throw std::runtime_error(result.error().message);
    TensorResponseObjective output;
    output.loss=result->loss;output.kl_sum=result->kl_sum;output.min_ratio=result->min_ratio;output.max_ratio=result->max_ratio;
    output.active_tokens=result->active_tokens;output.clipped_tokens=result->clipped_tokens;
    output.gradient.reserve(position);
    for(std::size_t t=0;t<time();++t)if(mask[t]){
        auto value=read_f32(result->dlogp.view(),std::array<std::size_t,2>{0,t});
        if(!value)throw std::runtime_error(value.error().message);
        output.gradient.push_back(*value);
    }
    return output;
}
} // namespace dapo
#endif // CX_LFM2_NATIVE_TENSOR
