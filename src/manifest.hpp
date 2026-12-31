#pragma once
#include "cx.hpp"

namespace cx {
inline constexpr char manifest_parser_name[] = "CX native TOML";
struct ManifestProblem : internal::Failure {
    Json diagnostic;
    ManifestProblem(const string &reason, Json location, Json related = Json::array());
};
// Source locations are recovered lazily, only for rejected manifests.
Json manifest_location(const Path &file, const string &field, bool key);

Json parse_toml(const string &text, const string &origin);
string emit_toml(const Json &document);
string format_toml(const string &text, const string &origin);
Json check_manifest(const Json &raw, const Path &source, bool workspace);
Json manifest_document(const Json &config, bool workspace = false);
Json read_manifest(const Path &folder);
// Actual bounded regular file read used also on diagnostic paths.
string read_manifest_text(const Path &file);
std::vector<Path> manifest_files(const Path &folder);
Json toml_locations(const Path &file, const Path &root);
int config_command(const Options &);
string toml_key(const string &name);
string edit_toml(const string &text, const string &section, const string &key, const Json &value);
const Json &manifest_schema();
} // namespace cx
