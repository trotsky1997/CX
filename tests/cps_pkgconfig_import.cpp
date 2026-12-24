// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_pkgconfig_import.hpp"
#include "../src/cps_pkgconfig_export.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
using namespace cx::cps;
namespace {
bool contains(const Strings& values, const string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}
}
int main() {
    Temp directory;
    const auto source = directory.dir / "acme.pc";
    const auto prefix = u8(directory.dir / "installed sdk");
    const string text = "prefix=" + prefix + "\n"
        "includedir=${prefix}/include\n"
        "Name: Acme display name\nVersion: 1.4\nDescription: A local declaration\n"
        "Requires: Support >= 1.2, Support < 2\n"
        "Cflags: -I\"${includedir}\" -D'LABEL=with spaces' \\\n -DACME_ENABLED -pthread\n"
        "Libs: -L\"${prefix}/lib\" -lacme -Wl,--as-needed\n"
        "Libs.private: -lprivate\n";
    auto imported = pkgconfig_import(text, source);
    assert(imported && imported->descriptor.at("name") == "acme");
    assert(imported->metadata.at("displayName") == "Acme display name");
    assert(imported->metadata.at("materialized") == false && imported->metadata.at("relocatable") == false);
    assert(imported->metadata.at("staticComponent") == "main-static");
    auto package = parse_package(imported->descriptor, directory.dir / "acme.cps");
    assert(package);
    auto support = parse_package({{"cps_version", "0.15"}, {"name", "Support"}, {"version", "1.8"},
        {"cps_path", "@prefix@"}, {"default_components", Json::array({"headers"})},
        {"components", {{"headers", {{"type", "interface"}, {"definitions", {{"cpp", {{"SUPPORT", nullptr}}}}}}}}}},
        directory.dir / "Support.cps");
    assert(support);
    const std::vector<Package> packages{*package,*support};
    auto public_usage = resolve(packages, {"acme:main"});
    assert(public_usage && contains(public_usage->usage.includes, prefix + "/include"));
    assert(contains(public_usage->usage.definitions, "LABEL=with spaces") && contains(public_usage->usage.definitions, "ACME_ENABLED"));
    assert(contains(public_usage->usage.definitions, "SUPPORT"));
    assert(contains(public_usage->usage.link_flags, "-lacme") && !contains(public_usage->usage.link_flags, "-lprivate"));
    auto static_usage = resolve(packages, {"acme:main-static"});
    assert(static_usage && contains(static_usage->usage.link_flags, "-lprivate"));
    auto native = native_arguments(static_usage->usage, "gnu");
    assert(native && std::find(native->at("link").begin(), native->at("link").end(), "-lprivate") != native->at("link").end());
    auto wrong = *support; wrong.version = "2.1";
    assert(!resolve({*package,wrong}, {"acme:main"}));

    const string simple = "Name: Local\nVersion: 1\n";
    assert(!pkgconfig_import("a=${b}\nb=${a}\n" + simple, source));
    assert(!pkgconfig_import(simple + "Cflags: -I${missing}\n", source));
    assert(!pkgconfig_import(simple + "Requires.private: Missing\n", source));
    assert(!pkgconfig_import(simple + "Conflicts: Other < 2\n", source));
    assert(!pkgconfig_import(simple + "Libs: /explicit/library.a\n", source));
    assert(!pkgconfig_import(simple + "Cflags: -Irelative/include\n", source));
    assert(!pkgconfig_import(simple + "Libs: -Lrelative/lib\n", source));
    assert(!pkgconfig_import(simple + "Cflags: 'unterminated\n", source));
    assert(!pkgconfig_import(simple + "\\", source));
    assert(!pkgconfig_import(simple, {}));
    PkgConfigImportOptions bounded; bounded.max_flags = 1;
    assert(!pkgconfig_import(simple + "Libs: -la -lb\n", source, bounded));

    Usage exported_public; exported_public.link_libraries = {"public"};
    Usage exported_private; exported_private.link_libraries = {"private"};
    PkgConfigExportOptions config; config.name = "roundtrip"; config.description = "Local flags"; config.version = "3";
    auto pc = pkgconfig_export(exported_public, exported_private, config);
    assert(pc);
    auto roundtrip = pkgconfig_import(*pc, directory.dir / "roundtrip.pc");
    assert(roundtrip && roundtrip->descriptor.at("components").at("main").at("link_flags")[0] == "-lpublic");
    assert(roundtrip->descriptor.at("components").at("main-private").at("link_flags")[0] == "-lprivate");
}
