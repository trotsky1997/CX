// SPDX-License-Identifier: Apache-2.0
#include "endpoint.hpp"

namespace cx::ipc {
namespace {
Error invalid(std::string message) {
    return {ErrorCode::invalid_endpoint, "endpoint", std::move(message)};
}
bool name_byte(char value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '_' || value == '-' || value == '.';
}
}

Result<Endpoint> Endpoint::unix_socket(std::string_view path) {
    if (path.empty() || path.front() != '/' || path.find('\0') != std::string_view::npos)
        return std::unexpected(invalid("Unix socket requires an absolute filesystem path"));
    if (path.size() > 4096)
        return std::unexpected(invalid("Unix socket path exceeds the endpoint input limit"));
    return Endpoint{EndpointKind::unix_socket, std::string(path)};
}

Result<Endpoint> Endpoint::named_pipe(std::string_view name) {
    if (name.empty() || name.size() > 128 || name == "." || name == "..")
        return std::unexpected(invalid("Pipe requires a non-empty local logical name up to 128 bytes"));
    for (char c : name)
        if (!name_byte(c))
            return std::unexpected(invalid("Pipe name accepts ASCII letters, digits, dot, dash and underscore"));
    return Endpoint{EndpointKind::named_pipe, std::string(name)};
}
} // namespace cx::ipc
