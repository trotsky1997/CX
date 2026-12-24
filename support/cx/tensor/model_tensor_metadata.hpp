// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tensor.hpp"
#include <cx/model.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::tensor {
struct ModelTensorMetadata {
    Shape shape;
    std::vector<std::size_t> strides;
    DType dtype{};
    std::string device="cpu";
    std::optional<std::string> gguf_name,parameter;
};
// The descriptor is tensor-owned; cx-model supplies its real owning JSON codec.
struct ModelTensorDescriptor {
    Shape shape;
    std::vector<std::size_t> strides;
    std::string dtype,device="cpu";
    std::optional<std::string> gguf_name,parameter;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&ModelTensorDescriptor::shape>("shape"),
            cx::model::field<&ModelTensorDescriptor::strides>("strides"),
            cx::model::field<&ModelTensorDescriptor::dtype>("dtype"),
            cx::model::field<&ModelTensorDescriptor::device>("device"),
            cx::model::field<&ModelTensorDescriptor::gguf_name>("ggufName"),
            cx::model::field<&ModelTensorDescriptor::parameter>("parameter"));
    }
};
enum class ModelTensorMetadataError {
    missing_identity,conflicting_identity,invalid_device,incompatible_dimensionality,invalid_descriptor
};
using ModelTensorMetadataResult=std::expected<ModelTensorMetadata,ModelTensorMetadataError>;
// Copies metadata only. This owning Tensor API describes actual CPU storage.
ModelTensorMetadataResult model_tensor_metadata(const Tensor&,
    std::optional<std::string_view> gguf_name=std::nullopt,
    std::optional<std::string_view> parameter=std::nullopt,std::string_view device="cpu");
std::expected<ModelTensorDescriptor,ModelTensorMetadataError> to_model_descriptor(const ModelTensorMetadata&);
ModelTensorMetadataResult from_model_descriptor(const ModelTensorDescriptor&);
std::expected<std::string,ModelTensorMetadataError> encode_model_tensor_metadata_json(const ModelTensorMetadata&);
ModelTensorMetadataResult decode_model_tensor_metadata_json(std::string_view);
}
