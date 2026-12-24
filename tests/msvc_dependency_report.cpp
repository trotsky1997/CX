// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_dependency_report.hpp"

#include <stdexcept>
#include <string>

namespace {
using namespace cx;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

string normalized(const Path& directory, const string& value) {
    const auto input = path(value);
    return u8((input.is_absolute() ? input : directory / input).lexically_normal());
}

void expect_failure(const Json& document, const Path& directory) {
    bool failed = false;
    try {
        (void)msvc::parse_dependency_report(document, directory);
    } catch (const std::exception&) {
        failed = true;
    }
    check(failed, "expected an invalid report to fail");
}

void test_msvc_data() {
    const Path directory = path("workspace");
    const auto document = Json::parse(R"json({
      "Version": "1.2",
      "Data": {
        "Source": "src/main.cpp",
        "Includes": ["include/../include/config.hpp", "include/config.hpp", {"Path": "include/api.hpp"}],
        "ImportedModules": [{"Name": "math.core", "BMI": "out/math.ifc"}],
        "ImportedHeaderUnits": [{"Header": "vector", "BMI": "out/vector.ifc"}],
        "ProvidedModule": "",
        "ProducerExtension": {"enabled": true}
      }
    })json");
    const auto report = msvc::parse_dependency_report(document, directory);
    check(report.at("schema") == "msvc-data", "MSVC schema");
    const auto& record = report.at("records").at(0);
    check(record.at("source") == normalized(directory, "src/main.cpp"), "source path");
    check(record.at("includes").size() == 2, "normalized include deduplication");
    check(record.at("includes").at(0) == normalized(directory, "include/config.hpp"), "include path");
    check(record.at("requires").at(0).at("name") == "math.core", "module import");
    check(record.at("requires").at(0).at("bmi") == normalized(directory, "out/math.ifc"), "module BMI");
    check(record.at("headerUnits").at(0).at("name") == "vector", "header spelling");
    check(record.at("headerUnits").at(0).at("source").is_null(), "no inferred header path");
    check(record.at("provides").empty(), "empty provided module");
    check(record.at("extra").at("ProducerExtension").at("enabled") == true, "preserved extension");
}

void test_msvc_multiple_sources() {
    const Path directory = path("workspace");
    const auto document = Json::parse(R"json({
      "Version": "1.0",
      "Data": [
        {"Source": "src/core.ixx", "ProvidedModule": "math.core", "Includes": []},
        {"Source": "src/use.cpp", "ImportedModules": [{"Name": "math.core", "BMI": "out/core.ifc"}]}
      ]
    })json");
    const auto report = msvc::parse_dependency_report(document, directory);
    check(report.at("records").size() == 2, "separate source records");
    const auto& provider = report.at("records").at(0).at("provides").at(0);
    check(provider.at("name") == "math.core", "provided name");
    check(provider.at("interface").is_null(), "unknown interface status");
    check(provider.at("bmi").is_null(), "unknown BMI output");
    check(report.at("records").at(1).at("requires").size() == 1, "consumer import");
}

void test_p1689() {
    const Path directory = path("workspace");
    const auto document = Json::parse(R"json({
      "version": 1,
      "revision": 0,
      "rules": [{
        "primary-output": "out/core.obj",
        "provides": [{"logical-name": "math.core", "is-interface": true,
                      "source-path": "src/core.ixx", "compiled-module-path": "out/core.ifc"}],
        "requires": [
          {"logical-name": "math.base", "lookup-method": "by-name"},
          {"logical-name": "vector", "lookup-method": "include-angle",
           "unique-on-source-path": true, "source-path": "include/vector",
           "compiled-module-path": "out/vector.ifc"}
        ]
      }]
    })json");
    const auto report = msvc::parse_dependency_report(document, directory);
    check(report.at("schema") == "p1689", "P1689 schema");
    const auto& record = report.at("records").at(0);
    check(record.at("source") == normalized(directory, "src/core.ixx"), "provider source");
    check(record.at("primaryOutput") == normalized(directory, "out/core.obj"), "object output");
    check(record.at("provides").at(0).at("interface") == true, "interface flag");
    check(record.at("requires").at(0).at("name") == "math.base", "named requirement");
    check(record.at("headerUnits").at(0).at("lookupMethod") == "include-angle", "header lookup");
    check(record.at("headerUnits").at(0).at("source") == normalized(directory, "include/vector"), "header source");
}

void test_source_hint() {
    const Path directory = path("workspace");
    const auto document = Json::parse(R"json({
      "version": 1, "rules": [{"primary-output": "out/use.obj", "requires": []}]
    })json");
    const auto without_hint = msvc::parse_dependency_report(document, directory);
    check(without_hint.at("records").at(0).at("source").is_null(), "object is not source");
    const auto with_hint = msvc::parse_dependency_report(document, directory, path("src/use.cpp"));
    check(with_hint.at("records").at(0).at("source") == normalized(directory, "src/use.cpp"), "source hint");
}

void test_invalid_reports() {
    const Path directory = path("workspace");
    expect_failure(Json::parse(R"({"unrecognized": true})"), directory);
    expect_failure(Json::parse(R"({"Version": "1.0", "Data": {"Includes": []}})"), directory);
    expect_failure(Json::parse(R"({"Version": "1.0", "Data": {"Source": "a.cpp", "Includes": false}})"), directory);
    expect_failure(Json::parse(R"({"Version": "1.0", "Data": []})"), directory);
    expect_failure(Json::parse(R"({"version": 1, "rules": [{"requires": [{"logical-name": "x", "lookup-method": "unknown"}]}]})"), directory);
    expect_failure(Json::parse(R"({"version": 1, "rules": [{"requires": [{"logical-name": "x", "unique-on-source-path": true}]}]})"), directory);
    expect_failure(Json::parse(R"({"version": 1, "rules": [{"provides": [{"logical-name": "x", "is-interface": "yes"}]}]})"), directory);
}

} // namespace

int main() {
    test_msvc_data();
    test_msvc_multiple_sources();
    test_p1689();
    test_source_hint();
    test_invalid_reports();
    return 0;
}
