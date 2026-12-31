// SPDX-License-Identifier: Apache-2.0
#include "../src/manifest.hpp"
#include <cassert>
int main() {
    using namespace cx;
    auto raw = parse_toml(R"(
[package]
name = "overlay-example"
cpp = 29
[native]
kind = "app"
sources = ["main.cpp"]
[target.linux-x64.native.common]
flags = ["-DPLATFORM=1"]
[feature.special.native]
output = "special"
)", "cx.toml");
    raw["conditional"] = Json::array({
        {{"when", Json::object()}, {"set", {{"native", {{"output", "conditional"}}}}}}
    });
    auto config = check_manifest(raw, "cx.toml", false);
    assert(config.at("native").at("kind") == "app");
    assert(config.at("target").at("linux-x64").at("native").at("common").at("flags").at(0) == "-DPLATFORM=1");
    assert(config.at("feature").at("special").at("native").at("output") == "special");
    assert(config.at("conditional").at(0).at("set").at("native").at("output") == "conditional");
    assert(check_manifest(manifest_document(config), "cx.toml", false) == config);
    for (const auto* field : {"kind", "sources"}) {
        auto missing = raw;
        missing.at("native").erase(field);
        bool rejected = false;
        try { (void)check_manifest(missing, "cx.toml", false); }
        catch (const internal::Failure&) { rejected = true; }
        assert(rejected);
    }
    auto wrong = raw;
    wrong["target"]["linux-x64"]["native"]["kind"] = "invented";
    bool rejected = false;
    try { (void)check_manifest(wrong, "cx.toml", false); }
    catch (const internal::Failure&) { rejected = true; }
    assert(rejected);

    // Native migration emits tags on a singleton invocation or each member of
    // native.tests; both must round trip the public manifest schema.
    const auto single = parse_toml(R"(
[package]
name = "tag-single"
cpp = 23
[native]
kind = "test"
sources = ["main.cpp"]
label = "singleton"
arguments = ["3"]
tags = ["fast", "with space", "suite:alpha"]
)", "cx.toml");
    const auto multi = parse_toml(R"(
[package]
name = "tag-multi"
cpp = 23
[native]
kind = "test"
sources = ["main.cpp"]
[[native.tests]]
label = "alpha"
arguments = ["1"]
tags = ["fast", "local"]
[[native.tests]]
label = "ordinary"
arguments = ["9"]
[[native.tests]]
label = "beta"
arguments = ["2"]
tags = []
)", "cx.toml");
    for (const auto* doc : {&single, &multi}) {
        const auto normalized = check_manifest(*doc, "cx.toml", false);
        assert(normalized.at("native") == doc->at("native"));
        const auto emitted = manifest_document(normalized);
        assert(emitted.at("native") == doc->at("native"));
        assert(check_manifest(parse_toml(emit_toml(emitted), "cx.toml"), "cx.toml", false) == normalized);
    }
    assert(!multi.at("native").at("tests").at(1).contains("tags"));
    for (const auto& tags : {Json("fast"), Json::array({1}), Json::array({""}), Json(nullptr)}) {
        for (bool nested : {false, true}) {
            auto invalid = nested ? multi : single;
            auto& contract = nested ? invalid["native"]["tests"][0] : invalid["native"];
            contract["tags"] = tags;
            bool rejected = false;
            try { (void)check_manifest(invalid, "cx.toml", false); }
            catch (const ManifestProblem& e) {
                assert(e.diagnostic.at("field").get<string>().starts_with(nested ?
                    "native.tests[0].tags" : "native.tags"));
                rejected = true;
            }
            assert(rejected);
        }
    }

    // The runtime stage constrains the selection object through required,
    // properties.const and not.required. Its fields still need projection.
    const auto msvc = parse_toml(R"(
[package]
name = "stage"
cpp = 23
[native]
kind = "app"
sources = ["main.cpp"]
[native.msvc]
module-standard = 23
[native.msvc.runtime-stage]
directory = "runtime"
[native.msvc.runtime-stage.selection]
source = "explicit"
imports = ["owned.dll"]
system-dlls = ["kernel32.dll"]
)", "cx.toml");
    const auto staged = check_manifest(msvc, "cx.toml", false);
    const auto &settings = staged.at("native").at("msvc");
    assert(settings.at("moduleStandard") == 23);
    assert(settings.at("runtimeStage").at("selection").at("systemDlls").at(0) == "kernel32.dll");
    assert(check_manifest(manifest_document(staged), "cx.toml", false) == staged);
    auto variant = msvc;
    auto &selection = variant["native"]["msvc"]["runtime-stage"]["selection"];
    selection.erase("source");
    (void)check_manifest(variant, "cx.toml", false);
    selection.erase("imports");
    selection["source"] = "pe-artifact";
    variant["native"]["msvc"]["module-standard"] = "latest";
    (void)check_manifest(variant, "cx.toml", false);
    for (const auto &invalid : {Json::object(), Json{{"source", "explicit"}},
                                Json{{"source", "pe-artifact"}, {"imports", Json::array()}},
                                Json{{"source", "unknown"}, {"imports", Json::array()}},
                                Json{{"imports", Json::array({1})}}}) {
        selection = invalid;
        bool refused = false;
        try { (void)check_manifest(variant, "cx.toml", false); }
        catch (const ManifestProblem &error) {
            refused = error.diagnostic.at("field").get<string>().starts_with(
                "native.msvc.runtime-stage.selection");
        }
        assert(refused);
    }
    for (const auto &invalid : {Json(19), Json("23"), Json(true)}) {
        auto bad = msvc;
        bad["native"]["msvc"]["module-standard"] = invalid;
        bool refused = false;
        try { (void)check_manifest(bad, "cx.toml", false); }
        catch (const ManifestProblem &error) {
            refused = error.diagnostic.at("field") == "native.msvc.module-standard";
        }
        assert(refused);
    }
}
