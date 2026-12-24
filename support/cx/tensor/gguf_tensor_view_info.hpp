// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "gguf_model_loader.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cx::tensor {

// Owns the description only. Dimensions retain GGML's fastest-first order.
struct GgufTensorViewInfo {
    std::string name;
    std::uint32_t type = 0; // GGML type identifier as declared in GGUF.
    std::vector<std::uint64_t> shape;
    std::size_t byte_count = 0;
    std::uint64_t storage_offset = 0; // Relative to the aligned GGUF data section.
};

// encoded_byte_count must be the exact encoded payload size supplied by the
// caller's native loader. It excludes alignment padding. TensorInfo does not
// contain a byte count, so it cannot be inferred from that record alone.
GgufTensorViewInfo gguf_tensor_view_info(
    const gguf::TensorInfo& info, std::size_t encoded_byte_count);

// Projects the original GGUF declaration, even if the loaded Tensor uses a
// different in-memory representation. The byte count refers to GGUF storage.
GgufTensorViewInfo gguf_tensor_view_info(
    const GgufModelParameter& parameter, std::size_t encoded_byte_count);

// Preserve the native loader's errors, including unsupported encodings.
Result<GgufTensorViewInfo> gguf_tensor_view_info(
    const Result<GgufModelParameter>& loaded, std::size_t encoded_byte_count);

} // namespace cx::tensor
