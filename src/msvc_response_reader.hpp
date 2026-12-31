// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {

using Path = std::filesystem::path;

enum class ResponseErrorCode {
    encoding,
    syntax,
    io,
    path,
    depth,
    cycle,
    limit
};

class ResponseError : public std::runtime_error {
public:
    ResponseError(ResponseErrorCode code, const std::string& message);
    ResponseErrorCode code() const noexcept;
private:
    ResponseErrorCode code_;
};

struct ResponseLimits {
    std::size_t max_depth = 16;
    std::size_t max_file_bytes = 16u * 1024u * 1024u;
    std::size_t max_total_bytes = 64u * 1024u * 1024u;
    std::size_t max_files = 4096;
    std::size_t max_arguments = 1000000;
    std::size_t max_argument_bytes = 64u * 1024u * 1024u;
};

// The resolver receives the UTF-8 name after '@' and the containing file's
// absolute path. The containing path is empty for top-level arguments.
// Return an absolute path or a path relative to the process working directory.
using ResponsePathResolver = std::function<Path(std::string_view, const Path&)>;

// Decode and tokenize a complete response file. Strings own their UTF-8 data.
// UTF-8 with or without BOM and UTF-16LE with BOM are supported.
std::vector<std::string> parse_msvc_response(std::string_view bytes);

// Read and tokenize one file without expanding nested references.
std::vector<std::string> read_msvc_response(const Path& file,
                                            std::size_t max_bytes = 16u * 1024u * 1024u);

// Expand @file arguments in order. The input vector is never modified.
// The resolver is called for every reference, including repeated references.
std::vector<std::string> expand_msvc_responses(
    const std::vector<std::string>& arguments,
    const ResponsePathResolver& resolve,
    const ResponseLimits& limits = {});

} // namespace cx::msvc
