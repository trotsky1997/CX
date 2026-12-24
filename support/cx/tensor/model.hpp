// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "gguf.hpp"
#include "tensor.hpp"
#include <optional>
#include <span>
#include <string>
namespace cx::tensor {

// GGUF output.weight normally has CPU shape [classes, hidden]. Callers with
// a native [hidden, classes] matrix must select hidden_rows explicitly.
enum class DenseWeightLayout { output_rows, hidden_rows };
struct DenseModelNames {
    std::string embeddings="token_embd.weight";
    std::string output="output.weight";
    // When supplied, this name is required. An absent mapping means no bias.
    std::optional<std::string> bias;
};
struct DenseModelOptions {
    DenseWeightLayout output_layout=DenseWeightLayout::output_rows;
    bool rms_normalize=true;
    float epsilon=1e-5f;
    std::size_t max_weight_bytes=default_max_bytes; // Aggregate canonical f32 weights.
    std::size_t max_working_bytes=default_max_bytes; // Owned intermediates + outputs.
    std::size_t max_batch=65536;
};
struct DenseModelOutput {
    Tensor logits;
    Tensor probabilities;
};

// An independently evaluated embedding + optional RMS + dense + softmax model.
// It has no attention/context, generation cache, or Transformer architecture.
// All weights are owned f32 tensors; GGUF file bytes may be released after load.
class DenseEmbeddingModel {
    Tensor embeddings_;
    Tensor output_;
    std::optional<Tensor> bias_;
    DenseModelOptions options_;
    DenseEmbeddingModel(Tensor embeddings,Tensor output,std::optional<Tensor> bias,DenseModelOptions options)
        :embeddings_(std::move(embeddings)),output_(std::move(output)),bias_(std::move(bias)),options_(options){}
    Result<void> batch_budget(std::size_t batch,bool owns_embeddings)const;
    Result<DenseModelOutput> forward_rows(TensorView rows)const;
public:
    DenseEmbeddingModel(const DenseEmbeddingModel&)=delete;
    DenseEmbeddingModel& operator=(const DenseEmbeddingModel&)=delete;
    DenseEmbeddingModel(DenseEmbeddingModel&&)noexcept=default;
    DenseEmbeddingModel& operator=(DenseEmbeddingModel&&)noexcept=default;
    static Result<DenseEmbeddingModel> from_weights(Tensor embeddings,Tensor output,
        std::optional<Tensor> bias=std::nullopt,DenseModelOptions options={});
    static Result<DenseEmbeddingModel> from_gguf(cx::Bytes image,const DenseModelNames& names={},
        DenseModelOptions options={},gguf::Limits limits={});
    std::size_t vocabulary_size()const noexcept;
    std::size_t hidden_size()const noexcept;
    std::size_t output_size()const noexcept;
    const DenseModelOptions& options()const noexcept{return options_;}
    // One independent row per token ID; duplicate IDs are allowed.
    Result<DenseModelOutput> infer_tokens(std::span<const std::size_t> ids)const;
    // Input is borrowed [batch, hidden] f32 and may be transposed or sliced.
    Result<DenseModelOutput> infer_dense(TensorView rows)const;
};
} // namespace cx::tensor
