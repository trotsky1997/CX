// SPDX-License-Identifier: Apache-2.0

#include "cx/http/multipart_writer.hpp"

#include <utility>

namespace cx::http {
namespace {

MultipartWriteError write_error(MultipartWriteError::Code code) {
    return MultipartWriteError{code, std::nullopt};
}

MultipartWriteError multipart_error(MultipartError error) {
    MultipartWriteError::Code code = MultipartWriteError::Code::serialization_error;
    switch (error) {
    case MultipartError::invalid_boundary:
        code = MultipartWriteError::Code::invalid_boundary;
        break;
    case MultipartError::invalid_content_disposition:
        code = MultipartWriteError::Code::invalid_content_disposition;
        break;
    case MultipartError::invalid_content_type:
        code = MultipartWriteError::Code::invalid_content_type;
        break;
    case MultipartError::output_too_large:
        code = MultipartWriteError::Code::output_too_large;
        break;
    case MultipartError::boundary_collision:
        code = MultipartWriteError::Code::boundary_collision;
        break;
    case MultipartError::too_many_parts:
        code = MultipartWriteError::Code::too_many_parts;
        break;
    default:
        break;
    }
    return MultipartWriteError{code, error};
}

} // namespace

Result<MultipartMessage, MultipartWriteError> write_multipart(
    std::span<const MultipartWritePart> input_parts,
    std::string_view boundary,
    MultipartWriteOptions options) {
    if (const auto valid = validate_boundary(boundary); !valid) {
        return std::unexpected(multipart_error(valid.error()));
    }

    auto content_type = format_content_type(boundary);
    if (!content_type) {
        return std::unexpected(multipart_error(content_type.error()));
    }

    std::vector<Part> parts;
    parts.reserve(input_parts.size());
    for (const auto& input : input_parts) {
        Part part;
        MultipartContentDisposition disposition;
        disposition.type = "form-data";
        disposition.name = input.name;
        disposition.filename = input.filename;
        auto set_disposition = set_content_disposition(part, disposition);
        if (!set_disposition) {
            return std::unexpected(multipart_error(set_disposition.error()));
        }

        if (input.content_type) {
            if (!part.headers.append("Content-Type", *input.content_type)) {
                return std::unexpected(write_error(MultipartWriteError::Code::invalid_content_type));
            }
        }

        part.body.assign(input.body.begin(), input.body.end());
        parts.push_back(std::move(part));
    }

    MultipartOptions parser_options;
    parser_options.max_total_bytes = options.max_output_bytes;
    auto serialized = serialize_multipart(parts, boundary, parser_options);
    if (!serialized) {
        return std::unexpected(multipart_error(serialized.error()));
    }

    MultipartMessage message;
    message.content_type = std::move(*content_type);
    message.body = std::move(*serialized);
    return message;
}

} // namespace cx::http
