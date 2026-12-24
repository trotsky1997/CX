// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_module_batch_apply.hpp"

#include <stdexcept>

namespace {
using namespace cx;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

string normalized(const Path& directory, const string& value) {
    const auto p = path(value);
    return u8((p.is_absolute() ? p : directory / p).lexically_normal());
}

void test_multi_unit_p1689() {
    const Path directory = path("workspace");
    const auto units = Json::parse(R"json([
      {"source":"src/use.cpp", "object":"out/use.obj"},
      {"source":"src/part.ixx", "object":"out/part.obj", "ifc":"out/part.ifc"},
      {"source":"src/core.ixx", "object":"out/core.obj"}
    ])json");
    const auto document = Json::parse(R"json({"version":1,"revision":0,"producer":"example","rules":[
      {"primary-output":"out/use.obj", "requires":[
        {"logical-name":"math.core"},
        {"logical-name":"vector", "lookup-method":"include-angle", "source-path":"include/vector", "compiled-module-path":"out/vector.ifc"}
      ], "extension":{"flag":true}},
      {"primary-output":"out/part.obj", "provides":[{"logical-name":"math.core:detail", "is-interface":true, "source-path":"src/part.ixx", "compiled-module-path":"out/part.ifc"}]},
      {"primary-output":"out/core.obj", "provides":[{"logical-name":"math.core", "is-interface":true, "source-path":"src/core.ixx"}], "requires":[{"logical-name":"math.core:detail"}]}
    ]})json");
    const auto result = msvc::module_batch_apply(units, document, directory);
    check(result.at("status") == "ready", "batch ready");
    const auto& entries = result.at("units");
    check(entries.size() == 3, "three units");
    check(entries.at(0).at("source") == normalized(directory, "src/core.ixx"), "source order");
    const auto& core = entries.at(0).at("unit");
    check(core.at("name") == "math.core" && core.at("interface") == true, "provider facts");
    check(core.at("imports").at(0) == "math.core:detail", "partition import");
    check(!core.contains("ifc"), "no invented IFC");
    check(entries.at(1).at("unit").at("name") == "math.core:detail", "partition provider");
    const auto& use = entries.at(2).at("unit");
    check(use.at("imports").at(0) == "math.core", "named import");
    check(use.at("dependencyFacts").at("headerUnits").at(0).at("name") == "vector", "header evidence");
    check(use.at("dependencyFacts").at("extra").at("extension").at("flag") == true, "record extension");
    check(result.at("report").at("extra").at("producer") == "example", "document extension");
    check(result.at("reports").at(0).at("status") == "matched", "source-less output match");
    check(!units.at(0).contains("dependencyFacts"), "input unchanged");
}

void test_unmatched() {
    const auto units = Json::parse(R"([{"source":"a.cpp","object":"a.obj"},{"source":"b.cpp"}])");
    const auto document = Json::parse(R"({"Version":"1.0","Data":[{"Source":"a.cpp","ImportedModules":[{"Name":"base","BMI":"base.ifc"}]},{"Source":"other.cpp"}]})");
    const auto result = msvc::module_batch_apply(units, document, path("workspace"));
    check(result.at("status") == "error", "incomplete batch");
    check(result.at("units").at(1).at("status") == "unmatched", "unmatched unit");
    check(result.at("reports").at(1).at("status") == "unmatched", "unmatched report");
    check(result.at("units").at(0).at("unit").at("dependencyFacts").at("requires").at(0).at("name") == "base", "MSVC import evidence");
}

void test_duplicate_reports() {
    const auto units = Json::parse(R"([{"source":"a.cpp","object":"a.obj"}])");
    const auto document = Json::parse(R"({"version":1,"rules":[{"source-path":"a.cpp"},{"primary-output":"a.obj"}]})");
    const auto result = msvc::module_batch_apply(units, document, path("workspace"));
    check(result.at("units").at(0).at("status") == "ambiguous", "duplicate claim");
    check(result.at("reports").at(0).at("status") == "ambiguous", "first claim rejected");
    check(result.at("reports").at(1).at("status") == "ambiguous", "second claim rejected");
    check(!result.at("units").at(0).at("unit").contains("dependencyFacts"), "no partial application");
}

void test_ambiguous_and_conflicting_identity() {
    const auto duplicate = Json::parse(R"([{"source":"a.cpp","object":"same.obj"},{"source":"b.cpp","object":"same.obj"}])");
    const auto by_output = Json::parse(R"({"version":1,"rules":[{"primary-output":"same.obj"}]})");
    const auto ambiguous = msvc::module_batch_apply(duplicate, by_output, path("workspace"));
    check(ambiguous.at("reports").at(0).at("status") == "ambiguous", "ambiguous output");
    const auto units = Json::parse(R"([{"source":"a.cpp","object":"a.obj"},{"source":"b.cpp","object":"b.obj"}])");
    const auto conflict = Json::parse(R"({"version":1,"rules":[{"source-path":"a.cpp","primary-output":"b.obj"}]})");
    const auto result = msvc::module_batch_apply(units, conflict, path("workspace"));
    check(result.at("reports").at(0).at("status") == "conflict", "conflicting identities");
    check(result.at("units").at(0).at("status") == "unmatched", "no false source match");
}

void test_provider_conflict() {
    const auto units = Json::parse(R"([{"source":"a.ixx","name":"a","interface":true}])");
    const auto document = Json::parse(R"({"version":1,"rules":[{"source-path":"a.ixx","provides":[{"logical-name":"b","is-interface":true}]}]})");
    const auto result = msvc::module_batch_apply(units, document, path("workspace"));
    check(result.at("units").at(0).at("status") == "conflict", "provider conflict");
    check(result.at("units").at(0).at("unit") == units.at(0), "original declaration retained");
}

void test_no_object_guess() {
    const auto units = Json::parse(R"([{"source":"a.cpp"}])");
    const auto document = Json::parse(R"({"version":1,"rules":[{"primary-output":"a.cpp"}]})");
    const auto result = msvc::module_batch_apply(units, document, path("workspace"));
    check(result.at("units").at(0).at("status") == "unmatched", "output is not source");
    check(result.at("reports").at(0).at("status") == "unmatched", "explicit object required");
}

} // namespace

int main() {
    test_multi_unit_p1689();
    test_unmatched();
    test_duplicate_reports();
    test_ambiguous_and_conflicting_identity();
    test_provider_conflict();
    test_no_object_guess();
    return 0;
}
