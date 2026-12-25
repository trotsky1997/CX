// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <expected>
#include <filesystem>
#include <string>

// Neutral translation-unit boundary. Do not include legacy cx.hpp or
// support/cx/core/path.hpp here: they intentionally have different Path types.
namespace cx_index_local {
enum class ReadError { snapshot_not_found, publication_unavailable, database_busy, invalid_database, invalid_query, cursor_conflict, unsupported_query };
struct LocalPublicationSnapshot {
    std::string id;
    std::string current_json;
    std::string manifest_json;
};
std::expected<LocalPublicationSnapshot,ReadError> read_local_publication_snapshot(
    const std::filesystem::path& root,const std::string& snapshot={});
}
