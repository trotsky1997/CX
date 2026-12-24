// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_cmake_target_import.hpp"

#include <cassert>

using namespace cx::cps;

int main() {
    CMakeTargetImport lib;
    lib.target = "Example::Core";
    lib.type = CMakeImportType::shared_library;
    CMakeImportConfiguration debug;
    debug.configuration = "Debug";
#ifdef _WIN32
    debug.location = "C:/example/bin/core-d.dll";
    debug.implib = "C:/example/lib/core-d.lib";
#else
    debug.location = "/example/lib/libcore-d.so";
    debug.implib = "/example/lib/libcore-d.a";
#endif
    debug.usage.includes = {"/example/include"};
    debug.usage.definitions = {"CORE_DEBUG=1"};
    debug.usage.compile_flags = {"-Wall"};
    debug.usage.link_libraries = {"Other::Other"};
    auto release = debug;
    release.configuration = "Release";
    release.usage.definitions = {"CORE_DEBUG=0"};
    lib.configurations = {debug, release};

    auto text = cmake_target_import_file({lib});
    assert(text);
    assert(text->find("add_library(Example::Core SHARED IMPORTED)") != string::npos);
    assert(text->find("IMPORTED_LOCATION_DEBUG") != string::npos);
    assert(text->find("IMPORTED_IMPLIB_RELEASE") != string::npos);
    assert(text->find("$<$<CONFIG:Debug>:CORE_DEBUG=1>") != string::npos);
    assert(text->find("INTERFACE_LINK_LIBRARIES") != string::npos);
    auto again = cmake_target_import_file({lib});
    assert(again && *again == *text);

    auto duplicate = cmake_target_import_file({lib, lib});
    assert(!duplicate);
    auto bad = lib;
    bad.configurations[1].configuration = "DEBUG";
    assert(!cmake_target_import_file({bad}));
    bad = lib;
    bad.configurations[0].usage.definitions = {"A;B"};
    assert(!cmake_target_import_file({bad}));
    bad = lib;
    bad.configurations[0].location.clear();
    assert(!cmake_target_import_file({bad}));

    CMakeTargetImport header;
    header.target = "Example::Headers";
    CMakeImportConfiguration common;
    common.usage.definitions = {"HEADER_ONLY"};
    header.configurations = {common};
    auto header_text = cmake_target_import_file({header});
    assert(header_text);
    assert(header_text->find("INTERFACE IMPORTED") != string::npos);
    assert(header_text->find("IMPORTED_LOCATION") == string::npos);

    Package package;
    package.descriptor = Path("example.cps");
#ifdef _WIN32
    package.prefix = Path("C:/example");
#else
    package.prefix = Path("/example");
#endif
    SelectedComponent selected;
    selected.name = "Headers";
    selected.attributes = Json::object();
    selected.attributes["type"] = "interface";
    auto imported = cmake_target_import(package, {selected}, "Example::Headers", "cpp");
    assert(imported);
    assert(imported->type == CMakeImportType::interface_library);
    assert(imported->configurations.size() == 1);
    assert(cmake_target_import_file({*imported}));
    return 0;
}
