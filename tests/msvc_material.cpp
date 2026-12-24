// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_material.hpp"

#include <cassert>
#include <stdexcept>

using cx::Json;
using cx::Path;

namespace {
Json profile() {
    return Json{{"target", "x64-pc-windows-msvc"}, {"crt", "MD"},
                {"toolsetVersion", "14.40"}, {"sdkVersion", "10.0.26100.0"},
                {"configuration", "Debug"}};
}

Json dependency(const char* name, const char* kind, const char* library) {
    return Json{{"name", name}, {"kind", kind}, {"linkLibrary", library},
                {"includes", Json::array({"include"})},
                {"libraryDirectories", Json::array({"lib"})}, {"abi", profile()}};
}

template<class F> void throws_invalid(F&& action) {
    bool threw = false;
    try { action(); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}
} // namespace

int main() {
    const Path root("C:/workspace");
    const Json required = profile();

    Json leaf = dependency("leaf", "static", "lib/leaf.lib");
    Json material = cx::msvc::material_input(leaf, required, root);
    assert(material.at("linkLibraries").at(0).at("kind") == "static");
    assert(material.at("linkLibraries").at(0).at("path") == "C:/workspace/lib/leaf.lib");
    assert(material.at("includes").at(0) == "C:/workspace/include");

    Json parent = dependency("parent", "static", "lib/parent.lib");
    parent["transitive"] = Json::array({material});
    assert(parent.at("transitive").at(0).at("identity") == material.at("identity"));

    Json dll = dependency("widget", "shared", "lib/widget.lib");
    dll["runtimeDll"] = "bin/widget.dll";
    material = cx::msvc::material_input(dll, required, root);
    assert(material.at("linkLibraries").at(0).at("kind") == "import");
    assert(material.at("runtimeFiles").at(0) == "C:/workspace/bin/widget.dll");

    Json mismatch = dependency("bad", "static", "lib/bad.lib");
    mismatch["abi"]["crt"] = "MT";
    throws_invalid([&] { cx::msvc::material_input(mismatch, required, root); });
    mismatch = dependency("foreign", "static", "lib/foreign.a");
    mismatch["abi"]["target"] = "x86_64-w64-mingw32-gnu";
    Json foreign_profile = required;
    foreign_profile["target"] = mismatch["abi"]["target"];
    throws_invalid([&] { cx::msvc::material_input(mismatch, foreign_profile, root); });
}
