// SPDX-License-Identifier: Apache-2.0
#include "../src/cps.hpp"
#include <iostream>
#include "../src/cps_version_expression.hpp"
#include <algorithm>
#include <cassert>
#include <sstream>
using namespace cx;
namespace {
Json command(Options options) {
    std::ostringstream output; const auto previous = std::cout.rdbuf(output.rdbuf());
    int status = 0;
    try { status = cps_command(options); }
    catch (...) { std::cout.rdbuf(previous); throw; }
    std::cout.rdbuf(previous); assert(status == 0); return Json::parse(output.str());
}
bool has(const Json& values, const string& text) { return std::find(values.begin(), values.end(), Json(text)) != values.end(); }
}
int main() {
    Temp arena; const auto root = fs::absolute(arena.dir).lexically_normal();
    const auto prefix = root / "installed", descriptor = prefix / "cps/Foo.cps";
    fs::create_directories(descriptor.parent_path());
    Json package{{"cps_version", "0.15"}, {"name", "Foo"}, {"version", "1.5.0"}, {"compat_version", "1.0.0"},
        {"cps_path", "@prefix@/cps"}, {"default_components", Json::array({"root"})}, {"configurations", Json::array({"Debug", "Release"})}};
    auto& components = package["components"];
    components["root"] = {{"type", "interface"}, {"includes", Json::array({"@prefix@/public"})},
        {"requires", Json::array({":public"})}, {"link_requires", Json::array({":private"})}, {"link_flags", Json::array({"-lfoo"})}};
    components["root"]["configurations"]["Debug"]["definitions"]["cpp"]["FOO_DEBUG"] = "1";
    components["root"]["configurations"]["Release"]["definitions"]["cpp"]["FOO_RELEASE"] = "1";
    components["public"] = {{"type", "interface"}, {"includes", Json::array({"@prefix@/public-dependency"})}};
    components["private"] = {{"type", "interface"}, {"includes", Json::array({"@prefix@/private-only"})}, {"link_flags", Json::array({"-lprivate"})}};
    write(descriptor, package.dump()); write(root / "platform.json", Json{{"kernel", "linux"}, {"isa", "x86_64"}}.dump());
    Options options; options.cps_input = u8(descriptor); options.cps_platform = u8(root / "platform.json");
    options.cps_operation = "link-usage"; options.cps_backend = "gnu"; options.cps_components = {"root"}; options.cps_configuration = "Debug";
    options.cps_version = ">=1.0 && <2.0";
    const auto split = command(options);
    assert(split.at("format") == "cx-cps-link-usage/1");
    assert(has(split.at("public").at("usage").at("includes"), u8(prefix / "public")));
    assert(!has(split.at("public").at("usage").at("includes"), u8(prefix / "private-only")));
    assert(split.at("private").at("usage").at("includes").empty());
    assert(has(split.at("ordered").at("native").at("link"), "-lfoo") && has(split.at("ordered").at("native").at("link"), "-lprivate"));
    assert(has(split.at("public").at("native").at("compile"), "-DFOO_DEBUG=1"));
    options.cps_operation = "catalog-usage"; options.catalog_registry = "explicit-local"; options.catalog_snapshot = "snapshot-one";
    const auto usage = command(options);
    assert(usage.at("consumptionAllowed") == false && usage.at("records").size() == 1);
    const auto& selected = usage.at("records")[0];
    assert(selected.at("registry").at("component").at("configuration") == "Debug" && selected.at("components")[0].at("configuration") == "Debug");
    assert(selected.at("material").at("available") == false && selected.at("material").at("kind") == "metadata-only");
    options.cps_configuration = "Release";
    const auto release = command(options);
    assert(release.at("records")[0].at("registry").at("component").at("configuration") == "Release");
    assert(has(release.at("records")[0].at("components")[0].at("usage").at("definitions"), "FOO_RELEASE=1"));
    const Json mapping{{"package", "Foo"}, {"version", "1.5.0"}, {"prefix", "destination"}, {"descriptor", "cps/Foo.cps"},
        {"artifacts", Json::array({{{"source", u8(descriptor)}, {"destination", "cps/Foo.cps"}, {"kind", "base"}},
            {{"source", "staged/libFoo.so"}, {"destination", "lib/libFoo.so"}, {"kind", "runtime"}, {"component", "root"}}})}};
    write(root / "installation.json", mapping.dump());
    options = Options{}; options.cps_operation = "install-manifest"; options.cps_input = u8(root / "installation.json");
    const auto manifest = command(options);
    assert(manifest.at("format") == "cx-cps-install-manifest/1" && manifest.at("materialized") == false && manifest.at("files").size() == 2);
    assert(manifest.at("descriptor") == "cps/Foo.cps" && manifest.at("files")[0].at("kind") == "base");
    assert(!fs::exists(root / "destination"));
    auto loaded = cps::load_package(descriptor); assert(loaded);
    assert(cps::version_requirement_matches(*loaded, ">=1.0 && <2.0").value());
    assert(cps::version_requirement_matches(*loaded, "1.1").value());
    assert(!cps::version_requirement_matches(*loaded, "1.1", true).value());
    cps::Package opaque; opaque.version_schema = "custom"; opaque.version = "!opaque(1)";
    assert(cps::version_requirement_matches(opaque, "!opaque(1)", true).value());
}
