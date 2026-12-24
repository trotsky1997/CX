// SPDX-License-Identifier: Apache-2.0
#include "msvc_project_include_context.hpp"

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

// Source-only test executable. The parent build supplies the project library.
int main() {
    using namespace cx::msvc;
    const cx::Path directory = cx::path("project/build");
    const cx::Path source = cx::path("../src/unit.cpp");
    const auto result = project_include_context(directory, source, {
        "cl.exe", "/I", "../include", "-Ilocal", "/Ilocal", "/FIconfig.h",
        "-FI", "../forced.h", "/external:I", "sdk", "/X",
        "/ifcSearchDir", "modules", "/reference", "math=math.ifc",
        "/headerUnit:angle", "vector=vector.ifc", "/headerUnit:quote", "local.h=local.ifc",
        "/Fiout.i", "../src/unit.cpp"
    });
    assert(result.at("directory") == directory.string());
    assert(result.at("source") == source.string());
    assert(result.at("resolvedSource") == (directory / source).lexically_normal().string());
    const auto& options = result.at("options");
    assert(options.size() == 11);
    assert(options.at(0).at("kind") == "include");
    assert(options.at(0).at("path") == (directory / "../include").lexically_normal().string());
    assert(options.at(1).at("value") == "local");
    assert(options.at(2).at("value") == "local");
    assert(options.at(3).at("kind") == "forcedInclude");
    assert(options.at(4).at("value") == "../forced.h");
    assert(options.at(5).at("kind") == "externalInclude");
    assert(result.at("standardIncludesSuppressed") == true);
    assert(result.at("implicitSearchPathsKnown") == false);
    assert(options.at(7).at("kind") == "moduleSearchDirectory");
    assert(options.at(8).at("name") == "math");
    assert(options.at(8).at("path") == (directory / "math.ifc").lexically_normal().string());
    assert(options.at(9).at("kind") == "headerUnitAngle");
    assert(options.at(10).at("kind") == "headerUnitQuote");

    const auto incomplete = project_include_context(directory, source, {
        "/I", "/FI", "@unknown.rsp", "/headerUnit:quote", "unbound", "/Fiout.i"
    });
    assert(incomplete.at("uncertainties").size() == 4);
    assert(incomplete.at("options").size() == 1);
    assert(!incomplete.at("options").at(0).contains("path"));

    cx::Json action = {{"kind", "compile"}, {"directory", "project/build"},
        {"arguments", cx::Json::array({"@args.rsp"})},
        {"metadata", {{"source", "../src/unit.cpp"},
                      {"originalArguments", cx::Json::array({"cl.exe", "/Iinc"})}}}};
    const auto projected = project_include_context(action);
    assert(projected.at("options").size() == 1);
    assert(projected.at("arguments").size() == 2);
    action["metadata"].erase("originalArguments");
    const auto unresolved = project_include_context(action);
    assert(unresolved.at("uncertainties").at(0).at("reason") == "unexpandedResponseFile");
    action["kind"] = "link";
    bool rejected = false;
    try { (void)project_include_context(action); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
