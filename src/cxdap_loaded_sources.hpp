// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxdbg_materials.hpp"
#include "editor_dap_source_mapping.hpp"
#include <map>
#include <optional>
#include <vector>

namespace cx::debug {

// Paths and content are supplied by the session after explicit local selection.
// A content value registers an in-memory source, including an empty source.
struct DapSourceFile {
    string path;
    std::optional<string> content;
    string mime_type;
};

// Prefixes use slash-separated components. local_prefix is relative to the
// selected root or is an absolute path within that root.
struct DapSourceMap {
    string recorded_prefix;
    string local_prefix;
};
struct DapSourceIdentity {
    std::vector<string> recorded_paths;
    string error;
    explicit operator bool() const noexcept { return error.empty(); }
};

// Builds DAP bodies entirely from supplied metadata. No filesystem access is
// performed. Recorded paths are never opened or treated as authorization.
class DapLoadedSources {
public:
    DapLoadedSources(const DebugMaterials& materials, const string& selected_root,
                     const std::vector<DapSourceFile>& files,
                     const std::vector<DapSourceMap>& maps = {});

    Json loaded_sources_body() const;
    [[nodiscard]] bool has_content() const noexcept { return !bodies_.empty(); }
    // Nullopt denotes an unknown or nonpositive reference.
    std::optional<Json> source_body(std::int64_t reference) const;
    // Resolve a recorded line path to the same DAP Source used by the list.
    std::optional<Json> source_for_path(const string& recorded_path) const;
    // A local path or registered content reference resolves back to the actual
    // recorded identities. Mixed references/paths must name the same source.
    DapSourceIdentity resolve_request(const Json& source) const;

private:
    Json sources_ = Json::array();
    std::map<std::int64_t, Json> bodies_;
    std::map<string, Json> recorded_;
    std::optional<editor::DapSourceMapping> mapping_;
    std::map<string,std::vector<string>> local_records_;
    std::map<std::int64_t,Json> reference_sources_;
};

} // namespace cx::debug
