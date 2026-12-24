// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx {
struct AnalyzerProjectConfig {
    bool enabled = false, on_check = true, semantic = true, lowir = false, fail_on_error = false;
    string report = ".cx/analyzer.json", compiler, compile_device = "cpu";
    Strings facts, dependencies;
    Json diagnostics = Json::object();
    Json data() const;
};
AnalyzerProjectConfig analyzer_project_config(const Json& configuration);
Options analyzer_check_options(const Options&, const Json& configuration, const Path& package_directory,
                               const string& package, const string& target);
Json analyzer_collection_context(const Path& root, const Options&, const Json& summary);
Json analyzer_input_materials(const Path& root, const Strings& inputs);
Json analyzer_input_changes(const Path& root, const Json& materials);
Json analyzer_observed_inputs(const Path& root, const Json& report, const Path& directory);
Json read_analyzer_material(const Path&);
Json analyzer_project_analysis(const Path& root, const AnalyzerProjectConfig&, const Json& collection, const Json& query = nullptr);
Json refresh_analyzer_project_collection(const Path& root, const AnalyzerProjectConfig&, const Json& collection);
void publish_project_analyzer(const Path& root, const Options&, Json& summary, const Json& collection);
int analyzer_project_command(const Options&);
}
