// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

#include <expected>
#include <optional>
#include <string_view>

namespace cx::cps {

struct Error {
    string code;
    string message;
    Path source;
};
template<class T> using Result = std::expected<T, Error>;

struct Limits {
    std::size_t max_bytes = 16 * 1024 * 1024;
    std::size_t max_components = 4096;
    std::size_t max_packages = 256;
    std::size_t max_depth = 64;
    std::size_t max_nodes = 262144;
    std::size_t max_directory_entries = 65536;
    std::size_t max_edges = 65536;
};

struct ModelWork {
    std::size_t descriptor_files=0,descriptor_bytes=0,json_nodes=0,max_json_depth=0,directory_entries=0;
    std::size_t components=0,configurations=0,requirements=0,ignored_components=0;
    std::size_t component_selections=0,component_selection_reuses=0,platform_checks=0,platform_reuses=0;
    std::size_t reference_visits=0,dependency_edges=0;
};
Json model_work_json(const ModelWork&);

struct Package {
    Path descriptor;
    Path prefix;
    string name;
    string cps_version, version, compat_version, version_schema = "simple";
    Strings default_components, configurations;
    Json platform = Json::object();
    Json requirements = Json::object();
    Json components = Json::object();
    Json raw = Json::object();
    ModelWork work;
};

struct ComponentRef {
    string package;
    string component; // Empty means package default components.
    string configuration;
    bool same_configuration = false;
};
struct SelectedComponent {
    string name;
    string configuration;
    Json attributes = Json::object();
};

struct SearchOptions {
    std::vector<Path> environment_paths;
    std::vector<Path> prefixes;
    Strings libdirs{"lib", "lib64", "share"};
    bool windows = false;
};

struct Usage {
    Strings includes, embeds, definitions, compile_flags, compile_features;
    Strings link_libraries, link_flags, link_features, link_languages;
    Strings runtime_files, tools, module_metadata;
};

struct ResolveOptions {
    Strings preferences;
    string language = "cpp";
    Json target = Json::object(); // CPS platform vocabulary.
    Limits limits;
};

struct Resolution {
    Json selected = Json::array();
    Usage usage;
    ModelWork work;
};

Result<Path> package_prefix(const Path& descriptor, const Json& package);
Result<Path> expand_path(const Package&, std::string_view spelling);
Result<Package> parse_package(const Json&, const Path& descriptor, Limits = {});
Result<Package> load_package(const Path&, Limits = {});
Result<Json> load_document(const Path&, Limits = {});
Result<void> validate_package_document(const Json&, Limits = {});
Result<Json> merge_documents(const Json& base,
                             const std::vector<std::pair<Path, Json>>& supplements,
                             Limits = {});
Result<SelectedComponent> select_component(const Package&, const string& name,
                                           const Strings& preferences,
                                           const string& explicit_configuration = {});
Result<ComponentRef> parse_component(std::string_view spelling, std::string_view current_package = {},
                                     std::string_view current_configuration = {});
Result<int> compare_version(std::string_view lhs, std::string_view rhs,
                            std::string_view schema = "simple");
Result<bool> version_matches(const Package&, std::string_view requested, bool exact = false);
Result<bool> platform_matches(const Json& provided, const Json& target);
Result<std::vector<Path>> find_candidates(const string& name, const SearchOptions&,
                                          Limits = {});
Result<Usage> component_usage(const Package&, const SelectedComponent&, const string& language,
                                bool windows = false);
Result<Resolution> resolve(const std::vector<Package>&, const Strings& requested_components,
                            const ResolveOptions& = {});
Json usage_json(const Usage&);
Json package_json(const Package&);

// Creates CPS 0.15 package JSON from explicitly declared installed/artifact
// data. The caller provides relocatable paths, component usage and identity.
Result<Json> export_package(const Json& description);
Result<Json> registry_package(const Package&, const string& selected_component = {});
Result<Json> registry_package(const Package&, const string& selected_component, const string& configuration);
Result<Json> native_arguments(const Usage&, const string& backend);
Result<Json> artifact_export(const Json& report, const Json& description);

} // namespace cx::cps
