// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_manifest_inputs_plan.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace {

using cx::msvc::manifest_inputs_plan;
using cx::Json;
using std::string;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool contains(const Json& values, const string& value) {
    return std::find(values.begin(), values.end(), Json(value)) != values.end();
}

Json toolchain() {
    return Json{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"},
                {"tools", {{"link", "link.exe"}, {"mt", "mt.exe"}}},
                {"environment", {{"PATH", "test-path"}}}};
}

Json target() {
    return Json{{"kind", "app"}, {"directory", "."}, {"output", "bin/app.exe"},
                {"linkArguments", Json::array({"/MACHINE:X64"})},
                {"linkInputs", Json::array({"obj/main.obj"})},
                {"manifest", {{"mode", "link"},
                              {"inputs", Json::array({"first.manifest", "second.manifest"})}}}};
}

void expect_failure(const Json& tools, const Json& value) {
    bool failed = false;
    try {
        (void)manifest_inputs_plan(tools, value);
    } catch (...) {
        failed = true;
    }
    require(failed, "invalid manifest plan was accepted");
}

void link_mode() {
    const auto plan = manifest_inputs_plan(toolchain(), target());
    require(plan.at("format") == "cx-msvc-manifest-inputs-plan/1", "plan format");
    require(plan.at("resourceId") == 1, "application resource ID");
    const auto& actions = plan.at("actions");
    require(actions.size() == 1, "link mode action count");
    const auto& link = actions.at(0);
    require(link.at("kind") == "link" && link.at("program") == "link.exe", "link tool");
    const auto& args = link.at("arguments");
    require(contains(args, "/MANIFEST:EMBED,ID=1"), "application embed switch");
    require(contains(args, "/MACHINE:X64"), "preserve link argument");
    require(link.at("environment") == toolchain().at("environment"), "child environment");
    const auto& inputs = plan.at("manifestInputs");
    require(inputs.size() == 2, "multiple manifests");
    for (const auto& input : inputs) {
        const auto file = input.get<string>();
        require(contains(args, "/MANIFESTINPUT:" + file), "manifest input switch");
        require(contains(link.at("inputs"), file), "manifest dependency");
    }
}

void mt_mode() {
    auto value = target();
    value["kind"] = "shared";
    value["output"] = "bin/my library.dll";
    value["manifest"]["mode"] = "mt";
    value["manifest"]["generatedFile"] = "bin/my library.link.manifest";
    const auto plan = manifest_inputs_plan(toolchain(), value);
    require(plan.at("resourceId") == 2, "DLL resource ID");
    const auto& actions = plan.at("actions");
    require(actions.size() == 2, "mt mode action count");
    const auto& link = actions.at(0);
    const auto& mt = actions.at(1);
    require(contains(link.at("arguments"), "/DLL"), "DLL switch");
    require(contains(link.at("arguments"), "/MANIFEST"), "external manifest switch");
    const auto generated = link.at("outputs").at(1).get<string>();
    const auto image = link.at("outputs").at(0).get<string>();
    require(contains(link.at("arguments"), "/MANIFESTFILE:" + generated), "manifest path token");
    require(mt.at("program") == "mt.exe", "mt tool");
    require(contains(mt.at("arguments"), "-outputresource:" + image + ";#2"), "DLL embed token");
    require(contains(mt.at("inputs"), generated) && contains(mt.at("inputs"), image), "mt dependencies");
    require(contains(mt.at("outputs"), image), "in-place image output");
    for (const auto& input : plan.at("manifestInputs")) {
        require(contains(mt.at("arguments"), input.get<string>()), "mt input token");
        require(contains(mt.at("inputs"), input.get<string>()), "mt input dependency");
    }
    value["kind"] = "app";
    value["output"] = "bin/my app.exe";
    const auto app = manifest_inputs_plan(toolchain(), value);
    const auto& app_actions = app.at("actions");
    const auto app_image = app_actions.at(0).at("outputs").at(0).get<string>();
    require(contains(app_actions.at(1).at("arguments"), "-outputresource:" + app_image + ";#1"),
            "application mt resource token");
}

void input_rules() {
    auto value = target();
    value["manifest"]["inputs"].push_back("FIRST.manifest");
    require(manifest_inputs_plan(toolchain(), value).at("manifestInputs").size() == 2,
            "case insensitive manifest deduplication");
    value["manifest"]["resourceId"] = 2;
    expect_failure(toolchain(), value);
    value = target();
    value["kind"] = "static";
    expect_failure(toolchain(), value);
    value = target();
    value["manifest"]["inputs"] = Json::array({"../bad.manifest"});
    expect_failure(toolchain(), value);
    value["manifest"]["inputs"] = Json::array({"bad.txt"});
    expect_failure(toolchain(), value);
    value = target();
    value["linkArguments"].push_back("/MANIFEST:NO");
    expect_failure(toolchain(), value);
    value = target();
    value["manifest"]["mode"] = "mt";
    expect_failure(toolchain(), value);
    value["manifest"]["generatedFile"] = "first.manifest";
    expect_failure(toolchain(), value);
    value["manifest"]["generatedFile"] = "bin/generated.manifest";
    auto tools = toolchain();
    tools["tools"].erase("mt");
    expect_failure(tools, value);
    value = target();
    value["manifest"]["inputs"] = Json::array();
    tools = toolchain();
    tools["tools"].erase("mt");
    require(manifest_inputs_plan(tools, value).at("actions").size() == 1,
            "link mode does not require mt");
}

} // namespace

int main() {
    link_mode();
    mt_mode();
    input_rules();
}
