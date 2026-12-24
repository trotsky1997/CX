// SPDX-License-Identifier: Apache-2.0
#include "../src/cps.hpp"
#include "../src/cps_project_export_files.hpp"
#include "../src/cps_relocatable_install_paths.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace cx;
namespace {
Json command(const Options& options) {
    std::ostringstream text; auto* original = std::cout.rdbuf(text.rdbuf());
    try { const auto status = cps_command(options); std::cout.rdbuf(original); assert(status == 0); }
    catch (...) { std::cout.rdbuf(original); throw; }
    return Json::parse(text.str());
}
}
int main() {
    Temp arena; const auto prefix = fs::absolute(arena.dir).lexically_normal() / "installed";
    Json manifest{{"package", {{"name", "Core"}, {"version", "1.0"}, {"cpp", 20}}}};
    manifest["native"] = {{"kind", "static"}, {"output", "libcore.a"},
        {"sources", Json::array({"core.cpp"})}, {"common", {{"includes", Json::array({"public"})}, {"defines", Json::array({"CORE_PUBLIC=1"})}}}};
    Json install{{"cps_path", "@prefix@/cps"}, {"installedPath", "lib/libcore.a"}, {"includePaths", {{"public", "include"}}}};
    Json report{{"format", "cx-build-artifacts/1"}, {"command", "build"}, {"status", "produced"}, {"ok", true},
        {"artifacts", Json::array({{{"node", "core-debug"}, {"configuration", "Debug"}}, {{"node", "core-release"}, {"configuration", "Release"}}})}};
    Json description{{"components", {{"Core", Json::object()}}}, {"artifactMappings", Json::array({
        {{"identity", "core-debug"}, {"component", "Core"}, {"type", "archive"}, {"installedPath", "lib/libcore-d.a"}},
        {{"identity", "core-release"}, {"component", "Core"}, {"type", "archive"}, {"installedPath", "lib/libcore.a"}}})}};
    install["artifactDescription"] = description;
    const auto records = cps::project_export_files(manifest, install, report, description);
    assert(records && records->size() == 1 && records->at(0).at("path") == "Core.cps");
    const auto source = arena.dir / "manifest.json", mapping = arena.dir / "installation.json", artifacts = arena.dir / "build.json";
    write(source, manifest.dump()); write(mapping, install.dump()); write(artifacts, report.dump());
    Options options; options.cps_operation = "export-project"; options.cps_input = u8(source);
    options.cps_installation = u8(mapping); options.cps_artifacts = u8(artifacts); options.out = u8(prefix / "cps"); options.json = true;
    const auto exported = command(options);
    assert(exported.at("materialized") == false && exported.at("files").at("Core.cps").at("components").is_object());
    const auto package = cps::load_package(prefix / "cps/Core.cps");
    assert(package);
    cps::ResolveOptions context; context.preferences = {"Debug"};
    const auto selected = cps::resolve({*package}, {"Core:Core"}, context);
    assert(selected && selected->usage.link_libraries == Strings{u8(prefix / "lib/libcore-d.a")});
    assert(selected->usage.includes == Strings{u8(prefix / "include")});
    const auto relocated = cps::relocatable_usage(prefix, selected->usage);
    assert(relocated && relocated->link_libraries == Strings{"@prefix@/lib/libcore-d.a"});
    assert(relocated->includes == Strings{"@prefix@/include"});
    auto outside = selected->usage; outside.includes.push_back(u8(arena.dir / "outside"));
    assert(!cps::relocatable_usage(prefix, outside));

    const auto platform = arena.dir / "platform.json"; write(platform, Json{{"kernel", "linux"}, {"isa", "x86_64"}}.dump());
    options = Options{}; options.cps_operation = "cmake-target"; options.cps_input = u8(prefix / "cps/Core.cps");
    options.cps_platform = u8(platform); options.cps_components = {"Core"}; options.cps_cmake_target = "Example::Core"; options.json = true;
    const auto imported = command(options);
    const auto cmake = imported.at("cmake").get<string>();
    assert(cmake.find("add_library(Example::Core STATIC IMPORTED)") != string::npos);
    assert(cmake.find("IMPORTED_LOCATION_DEBUG") != string::npos && cmake.find("IMPORTED_LOCATION_RELEASE") != string::npos);
    assert(imported.at("selected").size() == 2 && imported.at("executed") == false);
    assert(cmake.find("CORE_PUBLIC=1") != string::npos);
    assert(cmake.find("INTERFACE_LINK_LIBRARIES") == string::npos); // the root location is supplied by IMPORTED_LOCATION
    options.cps_operation = "relocatable-usage"; options.cps_cmake_prefix = u8(prefix);
    const auto value = command(options);
    assert(value.at("usage").at("includes")[0] == "@prefix@/include");
}
