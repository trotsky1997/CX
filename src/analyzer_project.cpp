// SPDX-License-Identifier: Apache-2.0
#include "analyzer_project.hpp"
#include <iostream>
#include "cpp2_compile_material.hpp"
#include "analyzer_project_invalidation.hpp"
#include "analyzer_compiler.hpp"
#include "manifest.hpp"
#include "output.hpp"
#include "build_state.hpp"
#include <cx/analyzer/context.hpp>
#include <cx/analyzer/diagnostic_policy.hpp>
#include <fstream>
#include <sstream>
namespace cx {
namespace {
bool local_path(const Path& file) { const auto value = u8(file); return value.find('\0') == string::npos && value.find("://") == string::npos && !value.starts_with("//") && !value.starts_with("\\\\"); }
Path absolute(const Path& file, const Path& directory) { return (file.is_absolute() ? file : directory / file).lexically_normal(); }
bool flag(const Json& table, const char* canonical, const char* spelling, bool fallback) {
    const auto field = table.contains(canonical) ? canonical : spelling;
    if (!table.contains(field)) return fallback;
    if (!table.at(field).is_boolean()) fail("analyzer_config", string("analyzer.") + spelling + " must be a boolean");
    return table.at(field).get<bool>();
}
Strings paths(const Json& table, const char* field) {
    if (!table.contains(field)) return {};
    if (!table.at(field).is_array() || table.at(field).size() > 128) fail("analyzer_config", string("analyzer.") + field + " must be a bounded path list");
    Strings result;
    for (const auto& value : table.at(field)) {
        if (!value.is_string() || value.get_ref<const string&>().empty() || !local_path(path(value.get<string>()))) fail("analyzer_config", string("analyzer.") + field + " requires explicit local paths");
        result.push_back(value.get<string>());
    }
    return result;
}
Path compiler_source(const Json& unit, const Path& root) {
    auto directory = path(unit.value("directory", u8(root))); if (directory.is_relative()) directory = root / directory;
    const auto value = unit.value("compilerSource", unit.value("generatedSource", unit.value("source", string{})));
    return absolute(path(value), directory);
}
Json diagnostic_policy(Json report, const AnalyzerProjectConfig& configuration) {
    const bool underlying_errors = report.value("status", string{}) == "reported-errors";
    for (auto& diagnostic : report["diagnostics"]) if (!diagnostic.contains("code") && diagnostic.contains("rule")) diagnostic["code"] = diagnostic.at("rule");
    report = analyzer::apply_diagnostic_policy(std::move(report), analyzer::policy_from_json(configuration.diagnostics));
    bool errors = underlying_errors;
    for (const auto& diagnostic : report.at("diagnostics")) errors = errors || diagnostic.at("severity") == "error" || diagnostic.at("severity") == "fatal";
    report["status"] = errors ? "reported-errors" : report.value("status", string{}) == "reported-errors" ? "observed-subset" : report.value("status", string("unknown"));
    return report;
}
}
Json AnalyzerProjectConfig::data() const {
    return {{"enabled", enabled}, {"onCheck", on_check}, {"semantic", semantic}, {"lowir", lowir}, {"failOnError", fail_on_error},
        {"report", report}, {"compiler", compiler}, {"compileDevice", compile_device}, {"facts", facts}, {"dependencies", dependencies}, {"diagnostics", diagnostics}};
}
AnalyzerProjectConfig analyzer_project_config(const Json& configuration) {
    AnalyzerProjectConfig result;
    if (!configuration.is_object() || !configuration.contains("analyzer")) return result;
    const auto& table = configuration.at("analyzer");
    if (!table.is_object()) fail("analyzer_config", "[analyzer] must be a table");
    result.enabled = flag(table, "enabled", "enabled", false); result.on_check = flag(table, "onCheck", "on-check", true);
    result.semantic = flag(table, "semantic", "semantic", true); result.lowir = flag(table, "lowir", "lowir", false);
    result.fail_on_error = flag(table, "failOnError", "fail-on-error", false);
    for (const char* field : {"report", "compiler"}) if (table.contains(field) && !table.at(field).is_string()) fail("analyzer_config", string("analyzer.") + field + " must be a path string");
    result.report = table.value("report", result.report); result.compiler = table.value("compiler", string{});
    const auto device = table.find(table.contains("compileDevice") ? "compileDevice" : "compile-device");
    if (device != table.end()) {
        if (!device->is_string() || (*device != "cpu" && *device != "gpu" && *device != "auto"))
            fail("analyzer_config", "analyzer.compile-device must be cpu, gpu or auto");
        result.compile_device = device->get<string>();
    }
    if (result.report.empty() || !local_path(path(result.report)) || (!result.compiler.empty() && !local_path(path(result.compiler)))) fail("analyzer_config", "Analyzer output/compiler paths must be local");
    result.facts = paths(table, "facts"); result.dependencies = paths(table, "dependencies");
    if (table.contains("diagnostics")) result.diagnostics = table.at("diagnostics");
    try { (void)analyzer::policy_from_json(result.diagnostics); }
    catch (const analyzer::Error& error) { fail("analyzer_config", error.what()); }
    return result;
}
Options analyzer_check_options(const Options& input, const Json& configuration, const Path& directory, const string& package, const string& target) {
    auto options = input; if (options.command != "check") return options;
    options.analyzer_project_context = {{"directory", u8(directory)}, {"package", package}, {"target", target}};
    auto config = analyzer_project_config(configuration);
    if (options.analyzer_project) { config.enabled = true; config.on_check = true; }
    if (!config.enabled || !config.on_check) return options;
    options.project_analyzer = config.data(); options.project_analyzer["directory"] = u8(directory);
    options.project_analyzer["package"] = package; options.project_analyzer["target"] = target;
    options.analyzer_collect_semantic = config.semantic;
    options.compile_facts = input.compile_facts || config.lowir;
    return options;
}
Json analyzer_input_materials(const Path& root, const Strings& inputs) {
    Json materials = Json::array(); std::set<Path> seen; std::size_t bytes = 0;
    for (const auto& value : inputs) {
        const auto file = absolute(path(value), root);
        if (!local_path(file) || !inside(root, file) || !seen.insert(file).second) continue;
        Json item{{"path", u8(file)}, {"binding", "observed-local-project-input"}};
        if (!fs::exists(file)) item["state"] = "missing";
        else if (materials.size() >= 256 || !fs::is_regular_file(file) || fs::file_size(file) > 16u * 1024u * 1024u - bytes) item["state"] = "unavailable";
        else { item["state"] = "file"; item["text"] = read(file); bytes += item.at("text").get_ref<const string&>().size(); }
        materials.push_back(std::move(item)); if (materials.size() >= 256) break;
    }
    return materials;
}
Json analyzer_input_changes(const Path& root, const Json& materials) {
    Json changed = Json::array(); if (!materials.is_array()) return Json::array({{{"reason", "input-materials-are-unavailable"}}});
    for (const auto& item : materials) {
        if (!item.is_object() || !item.contains("path") || !item.at("path").is_string()) { changed.push_back({{"reason", "input-identity-is-unavailable"}}); continue; }
        const auto file = absolute(path(item.at("path").get<string>()), root);
        if (!local_path(file) || !inside(root, file)) { changed.push_back({{"path", u8(file)}, {"reason", "input-is-outside-the-local-project"}}); continue; }
        const auto state = item.value("state", string{});
        if (state == "missing") { if (fs::exists(file)) changed.push_back({{"path", u8(file)}, {"reason", "input-created"}}); }
        else if (state == "file") {
            if (!item.contains("text") || !item.at("text").is_string() || !fs::is_regular_file(file) || fs::file_size(file) > 16u * 1024u * 1024u || read(file) != item.at("text").get_ref<const string&>())
                changed.push_back({{"path", u8(file)}, {"reason", "input-content-changed-or-unavailable"}});
        } else changed.push_back({{"path", u8(file)}, {"reason", "input-currentness-is-unknown"}});
    }
    return changed;
}
Json analyzer_observed_inputs(const Path& root, const Json& report, const Path& directory) {
    Strings files;
    if (report.is_object() && report.contains("observations") && report.at("observations").is_array()) for (const auto& observation : report.at("observations")) {
        if (!observation.is_object() || !observation.contains("file") || !observation.at("file").is_string()) continue;
        const auto file = absolute(path(observation.at("file").get<string>()), directory);
        if (inside(root, file)) files.push_back(u8(file));
    }
    return analyzer_input_materials(root, files);
}
Json analyzer_collection_context(const Path& root, const Options& options, const Json& summary) {
    const auto plan = summary.value("plan", Json::object());
    Json context{{"target", plan.value("target", options.target)}, {"profile", options.profile.empty() ? options.release ? "release" : "debug" : options.profile},
        {"package", options.project_analyzer.value("package", options.analyzer_project_context.value("package", options.selector))}, {"scope", "translation-unit"}};
    if (summary.contains("compiler") && summary.at("compiler").is_object()) {
        context["compiler"] = Json::object();
        for (const char* key : {"path", "executable", "family", "version", "target", "triple", "runtime"}) if (summary.at("compiler").contains(key)) context["compiler"][key] = summary.at("compiler").at(key);
    }
    Strings inputs{u8(root / "cx.toml"), u8(root / "cx.lock")};
    const auto directory = path(options.project_analyzer.value("directory", options.analyzer_project_context.value("directory", u8(root))));
    inputs.push_back(u8(directory / "cx.toml"));
    for (const char* field : {"facts", "dependencies"}) if (options.project_analyzer.contains(field))
        for (const auto& file : options.project_analyzer.at(field)) if (file.is_string()) inputs.push_back(u8(absolute(path(file.get<string>()), directory)));
    context["inputMaterials"] = analyzer_input_materials(root, inputs);
    context["dependencyCoverage"] = "manifest-declared-and-compiler-observed-project-inputs";
    context["completeCompilerInputInventory"] = false;
    return context;
}
Json read_analyzer_material(const Path& file) {
    if (!local_path(file) || !fs::is_regular_file(file) || fs::file_size(file) > 32u * 1024u * 1024u) fail("analyzer_input", "Explicit local analyzer material is missing or exceeds 32 MiB: " + u8(file));
    const auto text = read(file); auto parsed = Json::parse(text, nullptr, false);
    if (!parsed.is_discarded()) return parsed;
    Json records = Json::array(); std::istringstream input(text); string line;
    while (std::getline(input, line)) {
        if (line.find_first_not_of(" \r\t") == string::npos) continue;
        if (records.size() >= 16384) fail("analyzer_input", "Analyzer JSONL record budget exceeded");
        auto row = Json::parse(line, nullptr, false); if (!row.is_object()) fail("analyzer_input", "Expected structured analyzer JSON/JSONL material");
        records.push_back(std::move(row));
    }
    if (records.empty()) fail("analyzer_input", "Analyzer material is empty"); return records;
}
Json analyzer_project_analysis(const Path& root, const AnalyzerProjectConfig& configuration, const Json& collection, const Json& query) {
    if (!collection.is_object() || collection.value("format", string{}) != "cx-compile-facts/1" || !collection.contains("units") || !collection.at("units").is_array()) fail("analyzer_input", "Project analysis requires actual cx-compile-facts/1 material");
    Json result{{"format", "cx-analyzer-project-report/1"}, {"engine", "CxAanalyzer"}, {"scope", "translation-unit"}, {"fullCppChecker", false},
        {"status", "unknown"}, {"context", collection.value("context", Json{})}, {"configuration", configuration.data()}, {"units", Json::array()}, {"diagnostics", Json::array()}, {"limitations", Json::array()}};
    if (query.is_object() && query.value("kind", string{}) == "projectInvalidation") {
        result["invalidationPlan"] = analyzer_project_invalidation(root, collection, query.value("changedInputs", Json{}));
        result["status"] = result.at("invalidationPlan").at("fullRefresh") == true ? "partial" : "observed-subset";
        return result;
    }
    Json accumulated_changes = Json::array();
    Json external = Json::array(); for (const auto& file : configuration.facts) external.push_back({{"path", file}, {"report", read_analyzer_material(absolute(path(file), root))}});
    bool observed = false, errors = false;
    if (collection.contains("context") && collection.at("context").is_object() && collection.at("context").contains("inputMaterials")) {
        const auto changes = analyzer_input_changes(root, collection.at("context").at("inputMaterials"));
        if (!changes.empty()) { result["status"] = "stale"; result["inputChanges"] = changes; result["invalidationPlan"] = analyzer_project_invalidation(root, collection, changes); return result; }
    } else result["limitations"].push_back({{"code", "unstamped-context"}, {"message", "This legacy collection has no project input binding"}});
    for (const auto& unit : collection.at("units")) {
        if (!unit.is_object()) continue;
        const auto source = compiler_source(unit, root);
        Json output{{"source", u8(source)}, {"package", unit.value("package", string{})}, {"status", unit.value("status", string("unsupported"))}};
        if (unit.contains("inputMaterials")) {
            const auto changes = analyzer_input_changes(root, unit.at("inputMaterials"));
            if (!changes.empty()) { for (const auto& change : changes) accumulated_changes.push_back(change); output["status"] = "stale"; output["inputChanges"] = changes; result["units"].push_back(std::move(output)); continue; }
        }
        const auto semantic_material = unit.find("semantic");
        const bool has_semantic = semantic_material != unit.end() && semantic_material->is_object();
        if (has_semantic && semantic_material->value("status", string{}) != "collected")
            output["semanticAvailability"] = *semantic_material;
        if (!inside(root, source) || !local_path(source) || !unit.contains("sourceText") || !unit.at("sourceText").is_string() ||
            !fs::is_regular_file(source) || fs::file_size(source) > 16u * 1024u * 1024u || read(source) != unit.at("sourceText").get_ref<const string&>()) {
            output["status"] = "stale-or-unbound"; output["reason"] = "Source material is not an exact current local project input"; result["units"].push_back(std::move(output)); continue;
        }
        analyzer::Snapshot snapshot{0, root, {{u8(source), unit.at("sourceText").get<string>(), 0, "cpp"}}};
        std::set<Path> bound{source};
        if (unit.contains("inputMaterials") && unit.at("inputMaterials").is_array()) for (const auto& input : unit.at("inputMaterials")) {
            if (!input.is_object() || input.value("state", string{}) != "file" || !input.contains("path") || !input.at("path").is_string() || !input.contains("text") || !input.at("text").is_string()) continue;
            const auto file = absolute(path(input.at("path").get<string>()), root);
            if (!inside(root, file) || file.extension() == ".cpp2" || !bound.insert(file).second) continue;
            snapshot.documents.push_back({u8(file), input.at("text").get<string>(), 0, "cpp"});
        }
        auto directory = path(unit.value("directory", u8(root))); if (directory.is_relative()) directory = root / directory;
        try {
            analyzer::Context context(std::move(snapshot));
            const Json* semantic = has_semantic && semantic_material->value("status", string{}) == "collected" &&
                semantic_material->contains("report") && semantic_material->at("report").is_object()
                ? &semantic_material->at("report") : nullptr;
            if (unit.value("status", string{}) == "collected" && unit.contains("report") && (!semantic || unit.at("report").value("format", string{}) != "cxc.editor-facts.v1")) context.import_report(unit.at("report"), "normal-check-material", directory);
            if (semantic) {
                context.import_report(*semantic, "normal-check-native-semantics", directory);
                for (const char* stage : {"lexicalAnalysis", "scopeLookups", "typeShapeQueries"}) {
                    const auto facts = semantic->find(stage);
                    if (facts == semantic->end() || !facts->is_object()) continue;
                    Json execution = Json::object();
                    for (const char* key : {"requested", "device", "status", "error", "cpuFiles", "gpuFiles"})
                        if (facts->contains(key)) execution[key] = facts->at(key);
                    if (!execution.empty()) output["semanticExecution"][stage] = std::move(execution);
                }
            }
            for (const auto& material : external) context.import_report(material.at("report"), material.at("path").get<string>(), root);
            auto report = diagnostic_policy(context.analyze(), configuration);
            output["analysis"] = report; output["status"] = report.at("status");
            if (!query.is_null()) output["query"] = context.query(query);
            observed = observed || report.at("status") != "unknown";
            errors = errors || report.at("status") == "reported-errors";
            for (auto diagnostic : report.at("diagnostics")) { diagnostic["translationUnit"] = u8(source); result["diagnostics"].push_back(std::move(diagnostic)); }
        } catch (const analyzer::Error& error) { output["status"] = "unavailable"; output["reason"] = error.what(); output["code"] = error.code; }
          catch (const std::exception& error) { output["status"] = "unavailable"; output["reason"] = error.what(); output["code"] = "analyzer_material"; }
        result["units"].push_back(std::move(output));
    }
    if (!accumulated_changes.empty()) result["invalidationPlan"] = analyzer_project_invalidation(root, collection, accumulated_changes);
    result["status"] = errors ? "reported-errors" : observed ? "observed-subset" : "unknown";
    return result;
}
Json refresh_analyzer_project_collection(const Path& root, const AnalyzerProjectConfig& configuration, const Json& collection) {
    if (!collection.is_object() || collection.value("format", string{}) != "cx-compile-facts/1" || !collection.contains("units") || !collection.at("units").is_array()) fail("analyzer_context", "Refresh requires an existing explicit CX compile-facts context");
    if (!collection.contains("context") || !collection.at("context").is_object() || !collection.at("context").contains("inputMaterials")) fail("analyzer_context", "Refresh requires the recorded CX project input binding");
    if (!analyzer_input_changes(root, collection.at("context").at("inputMaterials")).empty()) fail("analyzer_context", "Project configuration or declared dependencies changed; regenerate the actual compile context before refresh");
    Json refreshed{{"format", "cx-compile-facts/1"}, {"context", collection.value("context", Json{})}, {"units", Json::array()}};
    for (const auto& unit : collection.at("units")) {
        auto output = unit; output.erase("report"); output.erase("sourceText"); output.erase("semantic"); output["status"] = "unsupported";
        const auto source = compiler_source(unit, root);
        bool cpp2_current = unit.value("language", string{}) != "cpp2";
        if (!cpp2_current && unit.contains("inputMaterials") && unit.at("inputMaterials").is_array()) for (const auto& input : unit.at("inputMaterials"))
            if (input.is_object() && input.value("role", string{}) == "original-Cpp2-input") cpp2_current = analyzer_input_changes(root, Json::array({input})).empty();
        if (!cpp2_current) { output["reason"] = "Cpp2 source binding is absent or changed; regenerate its normal C++ input before semantic refresh"; refreshed["units"].push_back(std::move(output)); continue; }
        if (!inside(root, source) || !unit.contains("arguments") || !unit.at("arguments").is_array()) { output["reason"] = "Refresh requires a local project source and recorded argument vector"; refreshed["units"].push_back(std::move(output)); continue; }
        auto arguments = unit.at("arguments").get<Strings>();
        if (arguments.empty()) { output["reason"] = "Recorded compiler argv is empty"; refreshed["units"].push_back(std::move(output)); continue; }
        auto directory = path(unit.value("directory", u8(root))); if (directory.is_relative()) directory = root / directory;
        auto executable = path(arguments.front()); arguments.erase(arguments.begin());
        if (!configuration.compiler.empty()) executable = absolute(path(configuration.compiler), root);
        const auto semantic = collect_analyzer_semantics(analyzer_semantic_invocation(executable, arguments, directory, source, configuration.compile_device));
        output["semantic"] = semantic; output["compilerSource"] = u8(source);
        if (semantic.at("status") == "collected") { output["status"] = "collected"; output["sourceText"] = semantic.at("sourceText"); output["report"] = semantic.at("report"); output["inputMaterials"] = refreshed_cpp2_compile_materials(root, unit, semantic.at("sourceText"), analyzer_observed_inputs(root, semantic.at("report"), directory)); }
        refreshed["units"].push_back(std::move(output));
    }
    return refreshed;
}
void publish_project_analyzer(const Path& root, const Options& options, Json& summary, const Json& collection) {
    if (options.project_analyzer.empty()) return;
    auto configuration = analyzer_project_config({{"analyzer", options.project_analyzer}});
    if (!configuration.enabled) return;
    const auto base = path(options.project_analyzer.value("directory", u8(root)));
    for (auto& file : configuration.facts) file = u8(absolute(path(file), base));
    auto report = analyzer_project_analysis(root, configuration, collection);
    const auto output = configuration.report == ".cx/analyzer.json" ? artifact_root(root) / "analyzer.json" : local(root, configuration.report, "analyzer.report");
    write(output, report.dump(2) + "\n");
    summary["analyzer"] = report; summary["analyzerReportFile"] = u8(output);
    if (configuration.fail_on_error && report.at("status") == "reported-errors") {
        internal::Failure failure("analyzer", "CxAanalyzer reported errors in explicitly enabled project analysis");
        failure.evidence = {{"analyzerReportFile", u8(output)}, {"scope", "translation-unit"}};
        failure.diagnostics = report.at("diagnostics");
        for (auto& diagnostic : failure.diagnostics) if (diagnostic.contains("location")) for (const char* field : {"line", "column", "columnUnit"}) if (diagnostic.at("location").contains(field)) diagnostic[field] = diagnostic.at("location").at(field);
        throw failure;
    }
}
int analyzer_project_command(const Options& options) {
    const auto directory = options.analyzer_directory.empty() ? fs::current_path() : fs::absolute(path(options.analyzer_directory));
    if (!local_path(directory)) fail("analyzer_project", "Analyzer project directory must be local");
    Project project(directory, false);
    const auto alias = options.selector.empty() ? project.current : options.selector;
    if (!project.dirs.contains(alias)) fail("analyzer_project", "Unknown explicitly selected project package");
    const auto target = options.target.empty() ? host() : machine(options.target);
    const auto configuration = project.package(alias, target, options.cpp, options.experiment, options.features);
    auto analyzer = analyzer_project_config(configuration);
    const auto package_root = project.dirs.at(alias);
    for (auto& file : analyzer.facts) file = u8(absolute(path(file), package_root));
    if (!analyzer.compiler.empty()) analyzer.compiler = u8(absolute(path(analyzer.compiler), package_root));
    for (const auto& file : options.analyzer_facts) analyzer.facts.push_back(u8(absolute(path(file), directory)));
    const auto input = options.analyzer_input.empty() ? artifact_root(project.root) / "compile_facts.json" : absolute(path(options.analyzer_input), directory);
    auto collection = read_analyzer_material(input);
    if (collection.contains("context") && collection.at("context").is_object()) {
        const auto& context = collection.at("context");
        const auto profile = options.profile.empty() ? options.release ? "release" : "debug" : options.profile;
        if ((context.contains("target") && context.at("target") != target.id) || (context.contains("profile") && context.at("profile") != profile) ||
            (context.contains("package") && !context.at("package").get<string>().empty() && context.at("package") != alias)) fail("analyzer_context", "The existing facts belong to another selected target/profile/package");
    } else if (options.analyzer_refresh) fail("analyzer_context", "Refresh requires CX-stamped target/profile/package context");
    if (options.analyzer_refresh) collection = refresh_analyzer_project_collection(project.root, analyzer, collection);
    const auto query = options.analyzer_query.empty() ? Json(nullptr) : read_analyzer_material(absolute(path(options.analyzer_query), directory));
    if (options.analyzer_operation == "query" && query.is_null()) fail("analyzer_query", "Project query requires --query");
    auto report = analyzer_project_analysis(project.root, analyzer, collection, query);
    bool invoked = false;
    if (options.analyzer_refresh) for (const auto& unit : collection.at("units")) if (unit.is_object() && unit.contains("semantic") && unit.at("semantic").is_object()) invoked = invoked || unit.at("semantic").value("compilerExecuted", false);
    report["compilerExecuted"] = invoked;
    if (options.json) std::cout << json_text(report);
    else { std::cout << "CxAanalyzer project: " << report.at("status").get<string>() << " (translation-unit facts)\n"; for (const auto& unit : report.at("units")) std::cout << "  " << unit.at("source").get<string>() << ": " << unit.at("status").get<string>() << '\n'; }
    return report.at("status") == "reported-errors" ? 1 : report.at("status") == "stale" || (options.analyzer_operation == "typecheck" && report.at("status") == "unknown") ? 2 : 0;
}
}
