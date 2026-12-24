// SPDX-License-Identifier: Apache-2.0
#include "model_tensor_metadata.hpp"
#include <array>
#include <utility>
namespace cx::tensor {
namespace {
using MetadataError=ModelTensorMetadataError;
constexpr std::pair<DType,std::string_view> types[]{
    {DType::f32,"f32"},{DType::f64,"f64"},{DType::f16,"f16"},{DType::bf16,"bf16"},
    {DType::i32,"i32"},{DType::i64,"i64"},{DType::i8,"i8"},{DType::u8,"u8"}};
std::optional<MetadataError> problem(const ModelTensorMetadata& metadata) {
    const bool gguf=metadata.gguf_name && !metadata.gguf_name->empty();
    const bool parameter=metadata.parameter && !metadata.parameter->empty();
    if(gguf==parameter) return gguf?MetadataError::conflicting_identity:MetadataError::missing_identity;
    if(metadata.device!="cpu") return MetadataError::invalid_device;
    if(metadata.shape.size()!=metadata.strides.size() || metadata.shape.size()>max_rank)
        return MetadataError::incompatible_dimensionality;
    const auto& identity=gguf?*metadata.gguf_name:*metadata.parameter;
    if(identity.size()>4096 || !cx::TextView::check(identity)) return MetadataError::invalid_descriptor;
    if(!required_bytes(Layout{metadata.dtype,metadata.shape,metadata.strides,0}))
        return MetadataError::invalid_descriptor;
    return {};
}
}
ModelTensorMetadataResult model_tensor_metadata(const Tensor& tensor,
    std::optional<std::string_view> gguf,std::optional<std::string_view> parameter,std::string_view device) {
    ModelTensorMetadata result{tensor.shape(),tensor.layout().strides,tensor.dtype(),std::string(device),{},{}};
    if(gguf) result.gguf_name=std::string(*gguf);
    if(parameter) result.parameter=std::string(*parameter);
    if(auto error=problem(result)) return std::unexpected(*error);
    return result;
}
std::expected<ModelTensorDescriptor,MetadataError> to_model_descriptor(const ModelTensorMetadata& metadata) {
    if(auto error=problem(metadata)) return std::unexpected(*error);
    std::string dtype;
    for(const auto& type:types) if(type.first==metadata.dtype) dtype=type.second;
    if(dtype.empty()) return std::unexpected(MetadataError::invalid_descriptor);
    return ModelTensorDescriptor{metadata.shape,metadata.strides,std::move(dtype),metadata.device,
                                 metadata.gguf_name,metadata.parameter};
}
ModelTensorMetadataResult from_model_descriptor(const ModelTensorDescriptor& descriptor) {
    std::optional<DType> dtype;
    for(const auto& type:types) if(type.second==descriptor.dtype) dtype=type.first;
    if(!dtype) return std::unexpected(MetadataError::invalid_descriptor);
    ModelTensorMetadata result{descriptor.shape,descriptor.strides,*dtype,descriptor.device,
                                descriptor.gguf_name,descriptor.parameter};
    if(auto error=problem(result)) return std::unexpected(*error);
    return result;
}
std::expected<std::string,MetadataError> encode_model_tensor_metadata_json(const ModelTensorMetadata& metadata) {
    auto descriptor=to_model_descriptor(metadata);
    if(!descriptor) return std::unexpected(descriptor.error());
    cx::model::options options; options.max_bytes=32768; options.max_items=256; options.max_depth=8;
    auto result=cx::model::dump_json(*descriptor,options);
    if(!result) return std::unexpected(MetadataError::invalid_descriptor);
    return std::move(*result);
}
ModelTensorMetadataResult decode_model_tensor_metadata_json(std::string_view text) {
    cx::model::options options; options.max_bytes=32768; options.max_items=256; options.max_depth=8;
    auto descriptor=cx::model::validate_json<ModelTensorDescriptor>(text,options);
    if(!descriptor) return std::unexpected(MetadataError::invalid_descriptor);
    return from_model_descriptor(*descriptor);
}
}
