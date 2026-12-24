// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_module_dependency_scan.hpp"

#include <cassert>
#include <exception>

int main() {
    using namespace cx;
    using cx::msvc::parse_module_dependency_scan;
    const Path directory = path("build");
    const Json input = Json::parse(R"json({
      "Version": "1.2",
      "Data": {
        "Source": "src/../src/main.cpp",
        "ProvidedModule": "app:part",
        "ImportedModules": [
          {"Name": "lib", "BMI": "ifc/../ifc/lib.ifc"},
          {"Name": "lib", "BMI": "ifc/lib.ifc"},
          {"Name": "lib:part", "BMI": "ifc/part.ifc"}
        ],
        "ImportedHeaderUnits": [
          {"Header": "vector", "BMI": "ifc/vector.ifc"}
        ]
      }
    })json");
    const Json result = parse_module_dependency_scan(input, directory);
    assert(result["version"] == "1.2");
    assert(result["records"].size() == 1);
    const Json& record = result["records"][0];
    assert(record["source"] == u8((directory / path("src/main.cpp")).lexically_normal()));
    assert(record["provides"] == "app:part");
    assert(result["modules"].size() == 2);
    assert(result["modules"][0]["name"] == "lib");
    assert(result["modules"][0]["bmi"] == u8((directory / path("ifc/lib.ifc")).lexically_normal()));
    assert(result["headerUnits"].size() == 1);
    assert(result["headerUnits"][0]["name"] == "vector");
    assert(result["headerUnits"][0]["bmi"] == u8((directory / path("ifc/vector.ifc")).lexically_normal()));

    const Json multiple = Json::parse(R"json({
      "Version": 1,
      "Data": [
        {"Source": "a.cpp", "ProvidedModule": "", "ImportedModules": [{"Name": "lib", "BMI": "lib.ifc"}]},
        {"Source": "b.cpp", "ImportedModules": [{"Name": "lib", "BMI": "lib.ifc"}]}
      ]
    })json");
    const Json merged = parse_module_dependency_scan(multiple, directory);
    assert(merged["records"].size() == 2);
    assert(merged["records"][0]["provides"].is_null());
    assert(merged["records"][1]["provides"].is_null());
    assert(merged["modules"].size() == 1);
    assert(merged["headerUnits"].empty());

    const Json invalid[] = {
        Json::parse(R"({"Data":{"Source":"a.cpp"}})"),
        Json::parse(R"({"Version":1,"Data":[]})"),
        Json::parse(R"({"Version":1,"Data":{"Source":"a.cpp","ProvidedModule":42}})"),
        Json::parse(R"({"Version":1,"Data":{"Source":"a.cpp","ImportedModules":[{"Name":"lib"}]}})"),
        Json::parse(R"({"Version":1,"Data":{"Source":"a.cpp","ImportedHeaderUnits":[{"Header":"h","BMI":""}]}})"),
        Json::parse(R"({"Version":1,"Data":{"Source":"a.cpp","ImportedModules":null}})")
    };
    for (const auto& document : invalid) {
        bool rejected = false;
        try {
            (void)parse_module_dependency_scan(document, directory);
        } catch (const std::exception&) {
            rejected = true;
        }
        assert(rejected);
    }
    return 0;
}
