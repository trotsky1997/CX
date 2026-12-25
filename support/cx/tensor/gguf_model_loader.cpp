#include "gguf_model_loader.hpp"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <utility>

namespace cx::tensor {
namespace {

const gguf::MetadataEntry* find_metadata(const gguf::Document& document,
                                         std::string_view key) {
    const auto found = std::find_if(document.metadata.begin(), document.metadata.end(),
        [key](const gguf::MetadataEntry& entry) { return entry.key == key; });
    return found == document.metadata.end() ? nullptr : &*found;
}

const gguf::TensorInfo* find_tensor(const gguf::Document& document,
                                    std::string_view name) {
    const auto found = std::find_if(document.tensors.begin(), document.tensors.end(),
        [name](const gguf::TensorInfo& tensor) { return tensor.name == name; });
    return found == document.tensors.end() ? nullptr : &*found;
}

GgufTensorDescriptor describe(const gguf::TensorInfo& tensor) {
    return {tensor.name, tensor.dimensions, tensor.type, tensor.offset};
}

} // namespace

Result<GgufModelLoader> GgufModelLoader::from_image(
    cx::Bytes image, GgufModelLoaderOptions options, gguf::Limits limits) {
    if (image.size() > options.max_image_bytes)
        return std::unexpected(Error{ErrorCode::allocation, "GGUF image exceeds ownership byte budget"});
    auto parsed = gguf::read(image, limits);
    if (!parsed) return std::unexpected(parsed.error());
    try {
        return GgufModelLoader(std::move(*parsed), cx::Buffer::copy(image), options);
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "GGUF image allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation, "GGUF image exceeds container size limit"});
    }
}

Result<GgufArchitectureDescriptor> GgufModelLoader::architecture() const {
    const auto* entry = find_metadata(document_, "general.architecture");
    if (entry == nullptr) return std::unexpected(Error{ErrorCode::invalid_data, "GGUF metadata or tensor is missing"});

    const auto* architecture_name = std::get_if<std::string>(&entry->value);
    if (architecture_name == nullptr) return std::unexpected(Error{ErrorCode::unsupported, "GGUF architecture must be a string"});

    GgufArchitectureDescriptor result;
    result.architecture = *architecture_name;
    result.tensors.reserve(document_.tensors.size());
    for (const auto& tensor : document_.tensors) {
        result.tensors.push_back(describe(tensor));
    }
    return result;
}

Result<GgufTensorDescriptor> GgufModelLoader::tensor_descriptor(std::string_view name) const {
    const auto* info=find_tensor(document_,name);
    if(!info)return std::unexpected(Error{ErrorCode::invalid_data,"GGUF metadata or tensor is missing"});
    try { return describe(*info); }
    catch(const std::bad_alloc&) { return std::unexpected(Error{ErrorCode::allocation,"GGUF descriptor allocation failed"}); }
}

Result<GgufTensorDeclaration> GgufModelLoader::tensor_declaration(std::string_view name) const {
    const auto* info=find_tensor(document_,name);
    if(!info)return std::unexpected(Error{ErrorCode::invalid_data,"GGUF metadata or tensor is missing"});
    auto encoded=gguf::encoded_tensor_bytes(*info);
    if(!encoded)return std::unexpected(encoded.error());
    if(*encoded>options_.max_tensor_bytes ||
       document_.data_offset>image_.size() ||
       info->offset>image_.size()-document_.data_offset ||
       *encoded>image_.size()-document_.data_offset-info->offset)
        return std::unexpected(Error{ErrorCode::bounds,"GGUF tensor payload exceeds its range or byte budget"});
    auto descriptor=tensor_descriptor(name);
    if(!descriptor)return std::unexpected(descriptor.error());
    return GgufTensorDeclaration{std::move(*descriptor),*encoded};
}

Result<GgufModelParameter> GgufModelLoader::load_parameter(
    std::string_view name) const {
    const auto* info = find_tensor(document_, name);
    if (info == nullptr) return std::unexpected(Error{ErrorCode::invalid_data, "GGUF metadata or tensor is missing"});

    auto value = gguf::load_tensor(document_, image_.bytes(), name, options_.max_tensor_bytes);
    if (!value) return std::unexpected(value.error());
    return GgufModelParameter{describe(*info), std::move(value).value()};
}

} // namespace cx::tensor
