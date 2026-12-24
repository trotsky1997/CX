// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include <cassert>

using namespace cx::upstream_native;
using cx::Json;
using cx::string;

static CollectionInput fixture(std::map<string, string> documents) {
    CollectionInput input;
    input.registry = "chocolatey";
    input.snapshot = "fixtures-only";
    input.documents = std::move(documents);
    return input;
}

static bool has_issue(const Json &issues, const string &code) {
    for (const auto &issue : issues)
        if (issue.value("code", "") == code) return true;
    return false;
}

static const Json &find_record(const CollectionResult &result, const string &native_id) {
    for (const auto &record : result.records)
        if (record.at("identity").at("nativeId") == native_id) return record;
    assert(false);
    return result.records.at(0);
}

int main() {
    {
        auto input = fixture({
            {"pages/widget.json", R"fixture({"id":"Widget","versions":[
              {"version":"2.0.0","listed":true,"description":"current",
               "dependencies":[{"id":"Core","range":"[1.0,2.0)","targetFramework":"net8.0"}],
               "commitId":"revision-a"},
              {"version":"1.0.0","listed":false,"dependencies":["Legacy"]}
            ],"@next":"./widget-next.json"})fixture"},
            {"pages/widget-next.json", R"fixture({"id":"Widget","versions":[
              {"version":"3.0.0","listed":true,"dependencies":[]}
            ]})fixture"}
        });
        auto result = collect_chocolatey(input);
        assert(result.records.size() == 3);
        assert(result.issues.empty());
        assert(result.coverage.at("completeForInput") == true);
        const auto &current = find_record(result, "chocolatey:widget@2.0.0");
        const auto &package = current.at("package");
        assert(package.at("dependencies").size() == 1);
        const auto &dependency = package.at("dependencies")[0];
        assert(dependency.at("name") == "Core");
        assert(dependency.at("role") == "runtime");
        assert(dependency.at("version") == "[1.0,2.0)");
        assert(dependency.at("framework") == "net8.0");
        assert(current.at("identity").at("revision").at("commitId") == "revision-a");
        assert(package.at("metadata").at("description") == "current");
        const auto &unlisted = find_record(result, "chocolatey:widget@1.0.0");
        assert(unlisted.at("identity").at("variant").at("listed") == false);
        assert(unlisted.at("package").at("dependencies")[0].at("name") == "Legacy");
        const auto &next = find_record(result, "chocolatey:widget@3.0.0");
        assert(next.at("identity").at("variant").at("listed") == true);
        assert(next.at("observed").at("sourcePath") == "pages/widget-next.json");
    }
    {
        auto input = fixture({
            {"pages/index.json", R"fixture({"id":"Widget","versions":[
              {"version":"1.0.0"}],"next":"missing.json"})fixture"}
        });
        auto result = collect_chocolatey(input);
        assert(result.records.size() == 1);
        assert(has_issue(result.issues, "uncovered_pagination"));
        assert(result.coverage.at("completeForInput") == false);
    }
    {
        auto input = fixture({
            {"pages/a.json", R"fixture({"id":"Widget","versions":[
              {"version":"1.0.0"}],"next":"sub/b.json"})fixture"},
            {"pages/sub/b.json", R"fixture({"id":"Widget","versions":[
              {"version":"2.0.0"}],"next":"../a.json"})fixture"}
        });
        auto result = collect_chocolatey(input);
        assert(result.records.size() == 2);
        assert(has_issue(result.issues, "pagination_cycle"));
        assert(!has_issue(result.issues, "duplicate_release"));
        assert(result.coverage.at("completeForInput") == false);
    }
    {
        auto input = fixture({
            {"packages/Widget.1.2.0/Widget.nuspec", R"fixture(<?xml version="1.0"?>
              <package><metadata><id>Widget</id><version>1.2.0</version>
              <description>fixture package</description><projectUrl>https://example.invalid</projectUrl>
              <dependencies><group targetFramework="net8.0">
              <dependency id="Core" version="[2.0,3.0)"/>
              </group></dependencies></metadata></package>)fixture"}
        });
        auto result = collect_chocolatey(input);
        assert(result.records.size() == 1);
        assert(result.issues.empty());
        const auto &record = find_record(result, "chocolatey:widget@1.2.0");
        const auto &package = record.at("package");
        assert(package.at("dependencies").size() == 1);
        const auto &dependency = package.at("dependencies")[0];
        assert(dependency.at("name") == "Core");
        assert(dependency.at("role") == "runtime");
        assert(dependency.at("version") == "[2.0,3.0)");
        assert(dependency.at("framework") == "net8.0");
        assert(package.at("metadata").at("description") == "fixture package");
        assert(record.at("identity").at("variant").at("format") == "nuspec");
    }
    {
        auto input = fixture({
            {"pages/index.json", R"fixture({"id":"Widget","versions":[
              {"version":"1.0.0"}],"@next":"https://example.invalid/registration/page2.json"})fixture"}
        });
        auto result = collect_chocolatey(input);
        assert(result.records.size() == 1);
        assert(has_issue(result.issues, "uncovered_pagination"));
        assert(result.coverage.at("completeForInput") == false);
    }
    return 0;
}
