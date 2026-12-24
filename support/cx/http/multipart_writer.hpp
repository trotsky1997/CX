#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/multipart.hpp"
#endif

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

struct MultipartWritePart {
    std::string name;
    std::optional<std::string> filename;
    std::optional<std::string> content_type;
    std::span<const std::byte> body;
};

struct MultipartMessage {
    std::string content_type;
    std::vector<std::byte> body;
};

struct MultipartWriteOptions {
    std::size_t max_output_bytes = 16u * 1024u * 1024u;
};

struct MultipartWriteError {
    enum class Code {
        invalid_boundary,
        invalid_content_disposition,
        invalid_content_type,
        output_too_large,
        boundary_collision,
        too_many_parts,
        serialization_error,
    } code = Code::serialization_error;

    std::optional<MultipartError> multipart_error;
};

[[nodiscard]] Result<MultipartMessage, MultipartWriteError> write_multipart(
    std::span<const MultipartWritePart> parts,
    std::string_view boundary,
    MultipartWriteOptions options = {});

} // namespace cx::http
