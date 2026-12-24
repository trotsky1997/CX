// SPDX-License-Identifier: Apache-2.0
#include "gguf_tensor_view_info.hpp"

namespace cx::tensor {

GgufTensorViewInfo gguf_tensor_view_info(
    const gguf::TensorInfo& info, std::size_t encoded_byte_count) {
    return {info.name, info.type, info.dimensions, encoded_byte_count, info.offset};
}

GgufTensorViewInfo gguf_tensor_view_info(
    const GgufModelParameter& parameter, std::size_t encoded_byte_count) {
    const auto& descriptor = parameter.descriptor;
    return {descriptor.name, descriptor.type, descriptor.dimensions,
            encoded_byte_count, descriptor.offset};
}

Result<GgufTensorViewInfo> gguf_tensor_view_info(
    const Result<GgufModelParameter>& loaded, std::size_t encoded_byte_count) {
    if (!loaded) return std::unexpected(loaded.error());
    return gguf_tensor_view_info(*loaded, encoded_byte_count);
}

} // namespace cx::tensor
