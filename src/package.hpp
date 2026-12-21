#pragma once
#include "cx.hpp"
namespace cx {
inline bool package_metadata(const string &name) {
    return name == "cx.toml" || (name.starts_with("cx.") && name.ends_with(".toml")) ||
           name == "LICENSE" || name == "LICENSE.md" || name == "LICENSE.txt" ||
           name == "COPYING" || name == "NOTICE";
}
// --index-dir can point at cx-index itself or at a parent of named snapshots.
Path native_snapshot(const Options &, bool requested = false);
Path native_source(const Path &, const Json &, bool, const Path &snapshot);
void export_bundle(const Plan &, const Options &);
Json import_bundle(const Path &, const Options &);
Json registry_record(const string &, const string &, const string &, const Path &);
Json origin_binding(const Json &, const string &);
int edit_index(const Options &);
int publish_index(const Options &, Json &);
} // namespace cx
