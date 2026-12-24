// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>

namespace {
using namespace cx;
using namespace cx::cps;

Package make_package() {
    const Path descriptor = Path("/opt/cps/lib/cmake/demo/demo.cps");
    Json document = {
        {"cps_version", "0.15"},
        {"name", "demo"},
        {"version", "1.0"},
        {"components", Json::object()}
    };
    auto parsed = parse_package(document, descriptor);
    assert(parsed);
    return *parsed;
}

SelectedComponent component(Json attributes) {
    return SelectedComponent{"demo", "", std::move(attributes)};
}

void test_language_fields_and_definitions() {
    const auto package = make_package();
    auto result = component_usage(package, component({
        {"type", "interface"},
        {"includes", {{"*", {"${prefix}/include/common"}}, {"cpp", {"${prefix}/include/cpp"}}}},
        {"embeds", {{"*", {"${prefix}/share/common.bin"}}, {"cpp", {"${prefix}/share/cpp.bin"}}}},
        {"compile_flags", {{"*", {"-Wall"}}, {"cpp", {"-Wextra"}}}},
        {"definitions", {
            {"*", {{"COMMON", "yes"}, {"OVERRIDE", "base"}, {"REMOVE_VALUE", "old"}, {"EMPTY_VALUE", "old"}}},
            {"cpp", {{"CPP_ONLY", "1"}, {"OVERRIDE", "cpp"}, {"REMOVE_VALUE", nullptr}, {"EMPTY_VALUE", ""}}}
        }}
    }), "cpp");
    assert(result);
    const auto& usage = *result;
    assert((usage.includes == Strings{"/opt/cps/include/common", "/opt/cps/include/cpp"}));
    assert((usage.embeds == Strings{"/opt/cps/share/common.bin", "/opt/cps/share/cpp.bin"}));
    assert((usage.compile_flags == Strings{"-Wall", "-Wextra"}));
    assert((usage.definitions == Strings{"COMMON=yes", "CPP_ONLY=1", "EMPTY_VALUE=", "OVERRIDE=cpp", "REMOVE_VALUE"}));

    auto absent = component_usage(package, component({{"type", "interface"}}), "cpp");
    auto null_fields = component_usage(package, component({
        {"type", "interface"}, {"includes", nullptr}, {"embeds", nullptr},
        {"compile_flags", nullptr}, {"definitions", nullptr}
    }), "cpp");
    assert(absent && null_fields);
    assert(absent->includes.empty() && null_fields->includes.empty());
    assert(absent->embeds.empty() && null_fields->embeds.empty());
    assert(absent->compile_flags.empty() && null_fields->compile_flags.empty());
    assert(absent->definitions.empty() && null_fields->definitions.empty());

    auto empty_override = component_usage(package, component({
        {"type", "interface"},
        {"includes", {{"*", {"${prefix}/include/fallback"}}, {"cpp", Json::array()}}},
        {"compile_flags", {{"*", {"-DDEFAULT"}}, {"cpp", Json::array()}}},
        {"definitions", {{"*", {{"DEFAULT", "1"}}, {"cpp", Json::object()}}}
    }), "cpp");
    assert(empty_override);
    // Lists and definition maps combine wildcard and language scopes; an empty cpp
    // scope contributes no values and does not erase the wildcard entries.
    assert((empty_override->includes == Strings{"/opt/cps/include/fallback"}));
    assert((empty_override->compile_flags == Strings{"-DDEFAULT"}));
    assert((empty_override->definitions == Strings{"DEFAULT=1"}));
}

void test_expanded_link_paths_and_artifacts() {
    const auto package = make_package();
    auto archive = component_usage(package, component({
        {"type", "archive"},
        {"location", "${prefix}/lib/libdemo.a"},
        {"link_libraries", {"${prefix}/lib/libextra.a"}}
    }), "cpp");
    assert(archive);
    assert((archive->link_libraries == Strings{"/opt/cps/lib/libextra.a", "/opt/cps/lib/libdemo.a"}));
    assert((archive->link_languages == Strings{"c"}));

    auto dylib = component_usage(package, component({
        {"type", "dylib"},
        {"location", "${prefix}/bin/demo.dll"},
        {"link_location", "${prefix}/lib/demo.lib"},
        {"link_libraries", {"${prefix}/lib/dependency.lib"}}
    }), "cpp", true);
    assert(dylib);
    assert((dylib->runtime_files == Strings{"/opt/cps/bin/demo.dll"}));
    assert((dylib->link_libraries == Strings{"/opt/cps/lib/dependency.lib", "/opt/cps/lib/demo.lib"}));

    auto non_windows_dylib = component_usage(package, component({
        {"type", "dylib"}, {"location", "${prefix}/lib/libdemo.so"}
    }), "cpp", false);
    assert(non_windows_dylib);
    assert((non_windows_dylib->runtime_files == Strings{"/opt/cps/lib/libdemo.so"}));
    assert((non_windows_dylib->link_libraries == Strings{"/opt/cps/lib/libdemo.so"}));

    auto missing_import_library = component_usage(package, component({
        {"type", "dylib"}, {"location", "${prefix}/bin/demo.dll"}
    }), "cpp", true);
    assert(!missing_import_library);
    assert(missing_import_library.error().code == "cps-usage");
    assert(missing_import_library.error().message == "Windows dylib requires link_location for its import library");
}

void test_executable_module_metadata_and_errors() {
    const auto package = make_package();
    auto executable = component_usage(package, component({
        {"type", "executable"}, {"location", "${prefix}/bin/generator"},
        {"cpp_module_metadata", "${prefix}/share/generator.modules"}
    }), "cpp");
    assert(executable);
    assert((executable->tools == Strings{"/opt/cps/bin/generator"}));
    assert((executable->module_metadata == Strings{"/opt/cps/share/generator.modules"}));

    auto module = component_usage(package, component({
        {"type", "module"}, {"location", "${prefix}/lib/plugins/demo.so"},
        {"cpp_module_metadata", "${prefix}/share/demo.modules"}
    }), "cpp");
    assert(module);
    assert((module->runtime_files == Strings{"/opt/cps/lib/plugins/demo.so"}));
    assert((module->module_metadata == Strings{"/opt/cps/share/demo.modules"}));

    auto bad_attributes = component_usage(package, SelectedComponent{"demo", "", Json::array()}, "cpp");
    assert(!bad_attributes);
    assert(bad_attributes.error().code == "cps-usage");
    assert(bad_attributes.error().message == "component is not an object");
    assert(bad_attributes.error().source == package.descriptor);

    auto bad_definition = component_usage(package, component({
        {"type", "interface"}, {"definitions", {{"cpp", {{"", "invalid"}}}}}
    }), "cpp");
    assert(!bad_definition);
    assert(bad_definition.error().message == "definition requires a name and optional string value");

    auto bad_link_path = component_usage(package, component({
        {"type", "interface"}, {"link_libraries", {"${unknown}/libbad.a"}}
    }), "cpp");
    assert(!bad_link_path);

    auto missing_location = component_usage(package, component({{"type", "module"}}), "cpp");
    assert(!missing_location);
    assert(missing_location.error().message == "missing component location");

    auto unsupported_type = component_usage(package, component({{"type", "application"}}), "cpp");
    assert(!unsupported_type);
    assert(unsupported_type.error().message == "unsupported C/C++ component type: application");
}
} // namespace

int main() {
    test_language_fields_and_definitions();
    test_expanded_link_paths_and_artifacts();
    test_executable_module_metadata_and_errors();
}
