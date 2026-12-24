// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_workspace_export.hpp"
#include "../src/cps_modules.hpp"
#include "../src/manifest.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class T> T take(cps::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message); return std::move(*result);
}
Json installation(const Path& root) { return Json::parse(read(root / "examples/cps-services/install-map.linux.json")); }
Json manifests(const Path& root, const Json& mapping) {
    Json result = Json::object();
    for (const auto& [name, entry] : mapping.at("packages").items()) {
        const auto file = root / path(entry.at("manifest").get<string>());
        result[name] = parse_toml(read(file), u8(file));
    }
    return result;
}
std::vector<cps::Package> packages(const Json& batch, const Path& prefix) {
    std::vector<cps::Package> result;
    for (const auto& [file, document] : batch.at("files").items()) result.push_back(take(cps::parse_package(document, prefix / path(file))));
    return result;
}
bool contains(const Json& list, const string& item) { return std::find(list.begin(), list.end(), Json(item)) != list.end(); }
const Json& document(const Json& batch, const string& name) { return batch.at("files").at("lib/cps/" + name + '/' + name + ".cps"); }
void actual_public_packages_and_normal_usage(const Path& root, const Json& mapping) {
    const auto batch = take(cps::export_workspace_installation(root, mapping));
    expect(batch.at("files").size() == 20, "the actual selected API/logging/test extension closure produces twenty concrete CPS documents");
    const auto& api = document(batch, "cx-api");
    expect(api.at("requires").at("cx-model").at("version") == "0.3.0" &&
        api.at("requires").at("cx-http").at("components") == Json::array({"cx-http"}),
        "actual manifest versions and package/component dependency identities survive workspace export");
    const auto& logging = document(batch, "cx-logging").at("components").at("cx-logging").at("configurations").at("Release");
    const auto& unit = document(batch, "cx-test").at("components").at("cx-test").at("configurations").at("Release");
    const auto& async = document(batch, "cx-async").at("components").at("cx-async").at("configurations").at("Release");
    expect(contains(logging.at("link_flags"), "-pthread") && contains(unit.at("link_flags"), "-pthread") && contains(async.at("link_flags"), "-pthread"),
        "Linux target thread declarations and the existing native.link field reach actual CPS usage");
    const auto& source = unit.at("x_cx_module_interfaces")[0];
    expect(source.at("name") == "cx.test" && source.at("source") == "@prefix@/share/cx/modules/cx.test.cppm" && source.at("bmi") == false,
        "public module names describe explicit installed source deliveries without inventing a portable BMI");
    const auto prefix = fs::absolute(root / "work/cps-services-declared-prefix").lexically_normal();
    cps::ResolveOptions options; options.preferences = {"Release"}; options.target = mapping.at("platform");
    const Strings roots{"cx-api-files:cx-api-files@Release", "cx-api-logging:cx-api-logging@Release", "cx-logging-filter:cx-logging-filter@Release", "cx-logging-async:cx-logging-async@Release",
        "cx-test-filter:cx-test-filter@Release", "cx-test-parallel:cx-test-parallel@Release", "cx-test-fs:cx-test-fs@Release",
        "cx-test-logging:cx-test-logging@Release", "cx-test-process:cx-test-process@Release"};
    const auto resolved = take(cps::resolve(packages(batch, prefix), roots, options));
    const auto arguments = take(cps::native_arguments(resolved.usage, "cxc"));
    expect(resolved.selected.size() == 20 && contains(arguments.at("compile"), "-I" + u8(prefix / "include")) &&
        contains(arguments.at("compile"), "-I" + u8(prefix / "include/cx-model-compat")) && contains(arguments.at("link"), "-pthread"),
        "ordinary resolve/native argument generation consumes the public include, compatibility and thread dependency closure");
    for (const auto* name : {"cx-api", "cx-api-files", "cx-api-logging", "cx-http", "cx-net", "cx-logging", "cx-logging-filter", "cx-logging-async",
                            "cx-test", "cx-test-filter", "cx-test-parallel", "cx-test-fs", "cx-test-logging", "cx-test-process", "cx-app"})
        expect(contains(arguments.at("link"), u8(prefix / path(string("lib/lib") + name + ".a"))), "the resolved backend uses real manifest archive names rather than placeholder libraries");
    expect(resolved.usage.module_metadata.empty() && api.at("x_cx_native").at("moduleMetadataDeclared") == false &&
        api.at("x_cx_native").at("moduleBmiExported") == false, "the ordinary header/archive profile does not silently authorize module-material consumption");
    const auto relocated = fs::absolute(root / "work/cps-services-relocated-prefix").lexically_normal();
    const auto moved = take(cps::resolve(packages(batch, relocated), roots, options));
    expect(std::find(moved.usage.link_libraries.begin(), moved.usage.link_libraries.end(), u8(relocated / "lib/libcx-api.a")) != moved.usage.link_libraries.end() &&
        std::find(moved.usage.link_libraries.begin(), moved.usage.link_libraries.end(), u8(prefix / "lib/libcx-api.a")) == moved.usage.link_libraries.end(),
        "the same service component descriptors remain relocatable under ordinary prefix resolution");
}
void explicit_module_metadata_and_identity(const Path& root, const Json& mapping, const Json& raw) {
    auto declared = mapping;
    declared["packages"]["cx-api"]["moduleMetadata"] = {{"path", "lib/cxxmodules/cx-api/metadata.json"},
        {"identity", {{"target", "linux-x64"}, {"compiler", "cxc"}, {"toolset", "unit-toolset"}, {"crt", "unit-runtime"}, {"configuration", "Release"}}}};
    const auto batch = take(cps::export_workspace_installation(raw, declared));
    const auto prefix = fs::absolute(root / "work/cps-services-module-declaration").lexically_normal();
    const auto package = take(cps::parse_package(document(batch, "cx-api"), prefix / "lib/cps/cx-api/cx-api.cps"));
    const auto selected = take(cps::select_component(package, "cx-api", {"Release"}));
    const auto usage = take(cps::component_usage(package, selected, "cpp", false));
    expect(usage.module_metadata == Strings{u8(prefix / "lib/cxxmodules/cx-api/metadata.json")},
        "explicit metadata delivery enters the existing actual component usage path");
    cps::modules::Identity identity{"linux-x64", "cxc", "unit-toolset", "unit-runtime", "Release"};
    const auto request = take(cps::modules::request(package, selected, identity));
    expect(request && request->metadata_path == prefix / "lib/cxxmodules/cx-api/metadata.json",
        "the existing module request uses exact declared ABI coordinates and relocatable path without opening an artifact");
    identity.crt = "other-runtime";
    expect(!cps::modules::request(package, selected, identity), "an explicit module identity mismatch remains an actual consumption error");
    expect(document(batch, "cx-api").at("x_cx_native").at("moduleMetadataDeclared") == true &&
        document(batch, "cx-api").at("x_cx_native").at("moduleBmiExported") == false,
        "a metadata declaration does not claim an already built or installed BMI");
    declared["packages"]["cx-api"]["moduleMetadata"]["identity"].erase("crt");
    expect(!cps::export_workspace_installation(raw, declared), "module coordinates cannot be guessed when required identity fields are absent");
}
void platform_and_source_boundaries(const Path& root, const Json& mapping, const Json& raw) {
    auto invalid = mapping; invalid["packages"]["cx-test"]["nativeTarget"] = "base";
    expect(!cps::export_workspace_installation(raw, invalid), "base target selection cannot discard the actual Linux thread link requirement");
    invalid = mapping; invalid["packages"]["cx-api"]["moduleInterfaces"]["support/cx/api.cppm"]["name"] = "invented.api";
    expect(!cps::export_workspace_installation(raw, invalid), "source module names must come from real package.exports declarations");
    invalid = mapping; invalid["packages"]["cx-api"]["moduleInterfaces"]["support/cx/api.cppm"]["installedPath"] = "../outside.cppm";
    expect(!cps::export_workspace_installation(raw, invalid), "source deliveries remain inside the declared relocatable prefix");
    auto private_source = raw; private_source["cx-api"]["native"]["module-interfaces"]["support/cx/api.cppm"] = "PRIVATE";
    expect(!cps::export_workspace_installation(private_source, mapping), "private module sources cannot acquire a public installed-interface description");
    auto windows = mapping; windows["platform"]["kernel"] = "windows";
    windows["packages"]["cx-net"]["nativeTarget"] = "windows-x64-gnu";
    windows["packages"]["cx-test"]["nativeTarget"] = "base"; windows["packages"]["cx-logging"]["nativeTarget"] = "base";
    windows["packages"]["cx-http"]["nativeTarget"] = "base"; windows["packages"]["cx-api"]["nativeTarget"] = "base";
    const auto batch = take(cps::export_workspace_installation(raw, windows));
    cps::ResolveOptions options; options.preferences = {"Release"}; options.target = windows.at("platform");
    const auto selected = take(cps::resolve(packages(batch, fs::absolute(root / "work/cps-services-windows-declaration")), {"cx-api:cx-api@Release"}, options));
    const auto arguments = take(cps::native_arguments(selected.usage, "cxc"));
    expect(contains(arguments.at("link"), "-lws2_32"), "explicit Windows GNU platform selection preserves the declared network material without MSVC flag inference");
}
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: cps-services-export-unit CX_WORKSPACE_ROOT\n"; return 2; }
    try {
        const auto root = fs::absolute(path(argv[1])).lexically_normal(); const auto mapping = installation(root); const auto raw = manifests(root, mapping);
        actual_public_packages_and_normal_usage(root, mapping); explicit_module_metadata_and_identity(root, mapping, raw); platform_and_source_boundaries(root, mapping, raw);
        std::cout << "service component CPS export units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
