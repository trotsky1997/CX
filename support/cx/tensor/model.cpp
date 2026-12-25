// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
#include "cpu_detail.hpp"
#include "half.hpp"
#include "matmul.hpp"
#include "nn.hpp"
#include <array>
#include <cmath>
namespace cx::tensor {
namespace {
Result<Tensor> canonical_float(Tensor value,std::size_t limit){
    if(auto status=detail::view_status(value.view());!status)return std::unexpected(status.error());
    if(value.dtype()==DType::f32){if(value.view().storage.size()>limit)return detail::fail(ErrorCode::allocation,"Dense model weight exceeds its byte budget");return std::move(value);}
    if(value.dtype()!=DType::f16&&value.dtype()!=DType::bf16)return detail::fail(ErrorCode::dtype,"Dense model weights require f32, f16, bf16 or a supported GGUF quantized type");
    return convert_float(value.view(),DType::f32,limit);
}
Result<Tensor> canonical_budget(Tensor value,std::size_t& remaining){
    auto canonical=canonical_float(std::move(value),remaining);
    if(!canonical)return std::unexpected(canonical.error());
    const auto bytes=canonical->view().storage.size();
    if(bytes>remaining)return detail::fail(ErrorCode::allocation,"Dense model aggregate canonical weights exceed their byte budget");
    remaining-=bytes;
    return canonical;
}
Result<void> configuration(const DenseModelOptions& options){
    if(options.output_layout!=DenseWeightLayout::output_rows&&options.output_layout!=DenseWeightLayout::hidden_rows)return detail::fail(ErrorCode::unsupported,"Unknown dense output matrix layout");
    if(options.rms_normalize&&(!std::isfinite(options.epsilon)||options.epsilon<0))return detail::fail(ErrorCode::invalid_data,"Dense model RMS epsilon must be finite and nonnegative");return {};
}
Result<std::size_t> f32_bytes(Shape shape){auto layout=contiguous_layout(DType::f32,std::move(shape));if(!layout)return std::unexpected(layout.error());return required_bytes(*layout);}
}
std::size_t DenseEmbeddingModel::vocabulary_size()const noexcept{return embeddings_.shape().size()==2?embeddings_.shape()[0]:0;}
std::size_t DenseEmbeddingModel::hidden_size()const noexcept{return embeddings_.shape().size()==2?embeddings_.shape()[1]:0;}
std::size_t DenseEmbeddingModel::output_size()const noexcept{
    if(output_.shape().size()!=2)return 0;return options_.output_layout==DenseWeightLayout::output_rows?output_.shape()[0]:output_.shape()[1];
}
Result<DenseEmbeddingModel> DenseEmbeddingModel::from_weights(Tensor embeddings,Tensor output,std::optional<Tensor> bias,DenseModelOptions options){return detail::guard([&]()->Result<DenseEmbeddingModel>{
    if(auto status=configuration(options);!status)return std::unexpected(status.error());
    std::size_t remaining=options.max_weight_bytes;
    auto embedding_weight=canonical_budget(std::move(embeddings),remaining);if(!embedding_weight)return std::unexpected(embedding_weight.error());
    auto output_weight=canonical_budget(std::move(output),remaining);if(!output_weight)return std::unexpected(output_weight.error());
    std::optional<Tensor> bias_weight;if(bias){auto value=canonical_budget(std::move(*bias),remaining);if(!value)return std::unexpected(value.error());bias_weight.emplace(std::move(*value));}
    const auto& es=embedding_weight->shape();const auto& os=output_weight->shape();
    if(es.size()!=2||!es[0]||!es[1])return detail::fail(ErrorCode::invalid_shape,"Embedding weights must have positive [vocabulary, hidden] shape");
    if(os.size()!=2||!os[0]||!os[1])return detail::fail(ErrorCode::invalid_shape,"Dense output weights must be a positive rank-two matrix");
    const auto hidden=options.output_layout==DenseWeightLayout::output_rows?os[1]:os[0];
    const auto classes=options.output_layout==DenseWeightLayout::output_rows?os[0]:os[1];
    if(hidden!=es[1])return detail::fail(ErrorCode::incompatible_shape,"Embedding width and dense output hidden dimension differ");
    if(bias_weight&&(bias_weight->shape().size()!=1||bias_weight->shape()[0]!=classes))return detail::fail(ErrorCode::incompatible_shape,"Dense bias must have shape [classes]");
    return DenseEmbeddingModel(std::move(*embedding_weight),std::move(*output_weight),std::move(bias_weight),options);
});}
Result<DenseEmbeddingModel> DenseEmbeddingModel::from_gguf(cx::Bytes image,const DenseModelNames& names,DenseModelOptions options,gguf::Limits limits){return detail::guard([&]()->Result<DenseEmbeddingModel>{
    if(auto status=configuration(options);!status)return std::unexpected(status.error());
    if(names.embeddings.empty()||names.output.empty()||(names.bias&&names.bias->empty()))return detail::fail(ErrorCode::invalid_data,"GGUF dense model weight names must be explicit nonempty names");
    auto directory=gguf::read(image,limits);if(!directory)return std::unexpected(directory.error());
    // Decode/canonicalize each weight against the remaining aggregate
    // allowance before decoding subsequent weights. F16/BF16 expansion
    // consumes its canonical F32 size, not its encoded file size.
    std::size_t remaining=options.max_weight_bytes;
    auto load=[&](const std::string& name,const char* role)->Result<Tensor>{
        auto value=gguf::load_tensor(*directory,image,name,remaining);
        if(!value)return std::unexpected(Error{value.error().code,std::string(role)+" ("+name+"): "+value.error().message});
        auto canonical=canonical_budget(std::move(*value),remaining);
        if(!canonical)return std::unexpected(Error{canonical.error().code,std::string(role)+" ("+name+"): "+canonical.error().message});
        return canonical;
    };
    auto embeddings=load(names.embeddings,"Embedding weights");if(!embeddings)return std::unexpected(embeddings.error());auto output=load(names.output,"Dense output weights");if(!output)return std::unexpected(output.error());
    std::optional<Tensor> bias;if(names.bias){auto value=load(*names.bias,"Dense bias");if(!value)return std::unexpected(value.error());bias.emplace(std::move(*value));}
    return from_weights(std::move(*embeddings),std::move(*output),std::move(bias),options);
});}
Result<void> DenseEmbeddingModel::batch_budget(std::size_t batch,bool owns_embeddings)const{
    if(!vocabulary_size()||!hidden_size()||!output_size())return detail::fail(ErrorCode::invalid_data,"Dense model has no live initialized weights");
    if(batch>options_.max_batch)return detail::fail(ErrorCode::bounds,"Dense inference batch exceeds its configured limit");
    auto hidden=f32_bytes({batch,hidden_size()}),output=f32_bytes({batch,output_size()});if(!hidden)return std::unexpected(hidden.error());if(!output)return std::unexpected(output.error());
    if(*hidden>default_max_bytes||*output>default_max_bytes)return detail::fail(ErrorCode::allocation,"Dense intermediate exceeds the CPU per-tensor allocation limit");
    std::size_t bytes=0;auto consume=[&](std::size_t size){if(size>options_.max_working_bytes||bytes>options_.max_working_bytes-size)return false;bytes+=size;return true;};
    if((owns_embeddings&&!consume(*hidden))||(options_.rms_normalize&&!consume(*hidden))||!consume(*output)||!consume(*output))return detail::fail(ErrorCode::allocation,"Dense inference intermediates exceed the working byte budget");
    return {};
}
Result<DenseModelOutput> DenseEmbeddingModel::forward_rows(TensorView rows)const{
    std::optional<Tensor> normalized;if(options_.rms_normalize){auto value=rms_norm(rows,1,options_.epsilon);if(!value)return std::unexpected(value.error());normalized.emplace(std::move(*value));rows=normalized->view();}
    TensorView matrix=output_.view();if(options_.output_layout==DenseWeightLayout::output_rows){auto layout=transpose(matrix.layout,std::array<std::size_t,2>{1,0});if(!layout)return std::unexpected(layout.error());matrix.layout=std::move(*layout);}
    auto logits=matmul(rows,matrix,options_.max_working_bytes);if(!logits)return std::unexpected(logits.error());
    if(bias_){auto destination=logits->view();for(std::size_t row=0;row<rows.layout.shape[0];++row)for(std::size_t column=0;column<output_size();++column){const Shape at{row,column},bias_at{column};auto value=read_f32(destination,at);if(!value)return std::unexpected(value.error());auto bias=read_f32(bias_->view(),bias_at);if(!bias)return std::unexpected(bias.error());auto written=write_f32(destination,at,*value+*bias);if(!written)return std::unexpected(written.error());}}
    auto probabilities=softmax(logits->view(),1);if(!probabilities)return std::unexpected(probabilities.error());return DenseModelOutput{std::move(*logits),std::move(*probabilities)};
}
Result<DenseModelOutput> DenseEmbeddingModel::infer_tokens(std::span<const std::size_t> ids)const{return detail::guard([&]()->Result<DenseModelOutput>{
    if(auto budget=batch_budget(ids.size(),true);!budget)return std::unexpected(budget.error());auto rows=embedding(embeddings_.view(),ids);if(!rows)return std::unexpected(rows.error());return forward_rows(rows->view());
});}
Result<DenseModelOutput> DenseEmbeddingModel::infer_dense(TensorView rows)const{return detail::guard([&]()->Result<DenseModelOutput>{
    if(auto status=detail::f32_view(rows);!status)return std::unexpected(status.error());
    if(rows.layout.shape.size()!=2)return detail::fail(ErrorCode::invalid_shape,"Dense input must have [batch, hidden] rank-two shape");
    if(rows.layout.shape[1]!=hidden_size())return detail::fail(ErrorCode::incompatible_shape,"Dense input width differs from model hidden dimension");
    if(auto budget=batch_budget(rows.layout.shape[0],false);!budget)return std::unexpected(budget.error());return forward_rows(std::move(rows));
});}
} // namespace cx::tensor
