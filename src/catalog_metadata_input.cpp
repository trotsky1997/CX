// SPDX-License-Identifier: Apache-2.0
#include "catalog_metadata_input.hpp"
#include "native_catalog_extensions.hpp"

#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace cx::upstream_native {

CatalogMetadataInput read_catalog_metadata(const Path& file, string logical_name,
                                           const Bounds& bounds) {
    const auto error = [&](const string& reason) {
        return std::runtime_error("catalog metadata " + u8(file) + ": " + reason);
    };
    const auto spelling = u8(file);
    if (spelling.empty() || spelling.find('\0') != string::npos || spelling.find("://") != string::npos || spelling.starts_with("//") || spelling.starts_with("\\\\"))
        throw error("explicit local file required");
    std::error_code ec;
    const auto status = fs::symlink_status(file, ec);
    if (ec || !fs::is_regular_file(status))
        throw error("expected an ordinary local file");

    const bool gzip = logical_name.ends_with(".json.gz");
    const std::size_t disk_limit = gzip ? bounds.max_shard_bytes :
        (bounds.max_shard_bytes < bounds.max_expanded_bytes ?
         bounds.max_shard_bytes : bounds.max_expanded_bytes);
    const auto size = fs::file_size(file, ec);
    if (ec) throw error("cannot determine file size");
    if (size > disk_limit) throw error("input byte limit exceeded");

    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw error("cannot open file");
    string input;
    input.reserve(static_cast<std::size_t>(size));
    char buffer[64 * 1024];
    while (stream) {
        stream.read(buffer, sizeof(buffer));
        const auto count = static_cast<std::size_t>(stream.gcount());
        if (count > disk_limit - input.size())
            throw error("input byte limit exceeded");
        input.append(buffer, count);
    }
    if (stream.bad() || !stream.eof()) throw error("file read failed");

    if (!gzip) return {std::move(logical_name), std::move(input)};
    try {
        auto expanded = decode_catalog_gzip(input, bounds.max_expanded_bytes);
        if (expanded.size() > bounds.max_expanded_bytes)
            throw std::runtime_error("expanded byte limit exceeded");
        logical_name.resize(logical_name.size() - 3);
        return {std::move(logical_name), std::move(expanded)};
    } catch (const std::exception& e) {
        throw error(string("gzip decoding failed: ") + e.what());
    }
}

} // namespace cx::upstream_native
