// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_materials.hpp"
#include "cxdbg_line_table.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::editor {

// Explicit lexical mapping from an adapter's source prefix to a local prefix.
struct DapSourcePathMapping {
    std::string source_prefix;
    std::string local_prefix;
};

enum class SourceMappingError {
    none,
    invalid_path,
    duplicate_prefix,
    unknown_source,
    unknown_reference,
    unmapped_source,
    unmapped_local,
    ambiguous_mapping,
    reference_mismatch,
    reference_exhausted
};

struct MappedDapSource {
    std::string source_path;
    std::string local_path;
    std::int64_t source_reference = 0;
};

struct SourceMappingResult {
    SourceMappingError error = SourceMappingError::none;
    std::optional<MappedDapSource> source;
    explicit operator bool() const noexcept { return source.has_value(); }
};

// Snapshot of source identities supplied by the owner. No filesystem access.
// Paths are case-sensitive, with both slash styles accepted. Parent components
// are rejected. References are positive and scoped to this snapshot.
class DapSourceMapping {
public:
    DapSourceMapping(const debug::DebugMaterials& materials,
                     const std::vector<DapSourcePathMapping>& mappings);
    DapSourceMapping(const debug::LineTable& table,
                     const std::vector<DapSourcePathMapping>& mappings);

    SourceMappingError configuration_error() const noexcept { return error_; }

    // A positive reference must identify the same source as a supplied path.
    // An empty path is permitted when a positive reference is supplied.
    SourceMappingResult from_source(std::string_view path,
                                    std::int64_t source_reference = 0) const;
    SourceMappingResult from_local(std::string_view path) const;

private:
    struct Rule {
        std::string source;
        std::string local;
    };
    std::vector<Rule> rules_;
    std::vector<MappedDapSource> sources_;
    SourceMappingError error_ = SourceMappingError::none;

    void initialize(std::vector<std::string> paths,
                    const std::vector<DapSourcePathMapping>& mappings);
    SourceMappingResult resolve(const MappedDapSource& source) const;
};

} // namespace cx::editor
