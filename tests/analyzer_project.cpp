// SPDX-License-Identifier: Apache-2.0
// Handwritten compiler-material contract fixture; no compiler is invoked.
#include "../src/analyzer_project.hpp"
#include "../src/manifest.hpp"
#include <cassert>
using namespace cx;
int main() {
    Temp directory;
    const auto root = directory.dir;
    const auto source = root / "main.cpp";
    const string text = "int value;\n";
    write(source, text);
    const string manifest = "[package]\nname='analyzer-project-fixture'\nversion='0.1.0'\ncpp=23\n[analyzer]\nenabled=true\non-check=true\nsemantic=true\ncompile-device='gpu'\nlowir=false\nfail-on-error=true\n[analyzer.diagnostics.severity-overrides]\n'CxAanalyzer.uninitialized-local'='error'\n";
    write(root / "cx.toml", manifest);
    const auto cfg = check_manifest(parse_toml(manifest, u8(root / "cx.toml")), root / "cx.toml", false);
    assert(cfg.at("analyzer").at("onCheck") == true && cfg.at("analyzer").at("failOnError") == true);
    const auto policy = analyzer_project_config(cfg);
    assert(policy.enabled && policy.semantic && !policy.lowir && policy.fail_on_error);
    assert(policy.compile_device == "gpu" && analyzer_project_config(Json::object()).compile_device == "cpu");
    Options options; options.command = "check";
    const auto enabled = analyzer_check_options(options, cfg, root, "analyzer-project-fixture", host().id);
    assert(enabled.analyzer_collect_semantic && !enabled.compile_facts);
    assert(enabled.project_analyzer.at("compileDevice") == "gpu");
    auto lowir_cfg = cfg; lowir_cfg["analyzer"]["lowir"] = true;
    assert(analyzer_check_options(options, lowir_cfg, root, "analyzer-project-fixture", host().id).compile_facts);
    auto disabled_cfg = cfg; disabled_cfg["analyzer"]["onCheck"] = false;
    assert(!analyzer_check_options(options, disabled_cfg, root, "analyzer-project-fixture", host().id).analyzer_collect_semantic);
    options.analyzer_project = true;
    assert(analyzer_check_options(options, disabled_cfg, root, "analyzer-project-fixture", host().id).analyzer_collect_semantic);
    const Json init{{"source", u8(source)}, {"line", 1}, {"column", 5}, {"columnUnit", "byte"}, {"slot", 0}, {"instruction", 1}};
    Json lowir{{"schema", "cxc.gpu-stage.v1"}, {"factsSchema", "cxc.lowir-facts.v1"}, {"functions", Json::array({{{"name", "f"},
        {"localInitialization", {{"status", "computed"}, {"completed", true}, {"advisory", true}, {"diagnostics", Json::array({init})}}}}})}};
    Json unit{{"status", "collected"}, {"directory", u8(root)}, {"source", u8(source)}, {"compilerSource", u8(source)}, {"package", "analyzer-project-fixture"}, {"sourceText", text}, {"report", lowir}};
    Json collection{{"format", "cx-compile-facts/1"}, {"context", {{"target", host().id}, {"profile", "debug"}, {"package", "analyzer-project-fixture"},
        {"inputMaterials", analyzer_input_materials(root, {u8(root / "cx.toml")})}}}, {"units", Json::array({unit})}};
    const auto report = analyzer_project_analysis(root, policy, collection);
    assert(report.at("status") == "reported-errors" && report.at("diagnostics")[0]["rawSeverity"] == "warning");
    auto unsupported = collection;
    auto& unsupported_unit = unsupported["units"][0];
    unsupported_unit.erase("sourceText");
    unsupported_unit["semantic"] = {{"status", "unsupported"}, {"reason", "device-unavailable"}};
    const auto unavailable = analyzer_project_analysis(root, policy, unsupported);
    assert(unavailable.at("units")[0].at("semanticAvailability").at("reason") == "device-unavailable");
    Json summary;
    fs::create_directories(root / ".cx");
    bool failed = false;
    try { publish_project_analyzer(root, enabled, summary, collection); }
    catch (const internal::Failure& error) { failed = error.code == "analyzer" && error.diagnostics.at(0).at("line") == 1; }
    assert(failed && fs::is_regular_file(root / ".cx/analyzer.json"));
    write(source, text + " ");
    const auto stale_source = analyzer_project_analysis(root, policy, collection);
    assert(stale_source.at("units")[0]["status"] == "stale-or-unbound");
    write(source, text); write(root / "cx.toml", manifest + "# changed\n");
    assert(analyzer_project_analysis(root, policy, collection).at("status") == "stale");
}
