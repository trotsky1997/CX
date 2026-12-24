// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

namespace cx::upstream_native {
namespace {

void collect_vcpkg_fixture_covers_history_current_and_features() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "fixture-revision";
    input.documents = {
        {"versions/b-/bar.json",
         R"({"versions":[{"version-string":"2.0","port-version":1,"git-tree":"opaque-tree-b"},{"version-date":"2024-01-02","git-tree":"opaque-tree-a"}]})"},
        {"ports/bar/vcpkg.json",
         R"({"name":"bar","version-semver":"3.1.0","port-version":2,"description":"fixture port","supports":"windows | linux","dependencies":["zlib",{"name":"fmt","features":["header-only"],"platform":"windows","default-features":false}],"features":{"tools":{"description":"tools feature","dependencies":["cmake"]}}})"}
    };

    const auto result = collect_vcpkg(input);
    assert(result.records.is_array());
    assert(result.records.size() == 3);
    assert(result.coverage.is_object());
    assert(result.issues.empty());
    assert(result.coverage.at("historyAvailable") == true);

    bool saw_old_string = false;
    bool saw_date = false;
    bool saw_current = false;
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        const auto& identity = record.at("identity");
        const auto& metadata = package.at("metadata");
        const auto& revision = package.at("revision");
        if (identity.at("nativeId").get<string>().find("#current#") != string::npos) {
            saw_current = true;
            assert(metadata.at("scope") == "current");
            assert(metadata.at("description") == "fixture port");
            assert(metadata.at("supports") == "windows | linux");
            assert(package.at("dependencies").size() == 3);
            assert(revision.at("port-version") == 2);
        } else if (revision.contains("git-tree")) {
            const string version = package.at("version").get<string>();
            if (version == "2.0") {
                saw_old_string = true;
                assert(revision.at("port-version") == 1);
            }
            if (version == "2024-01-02") saw_date = true;
        }
    }
    assert(saw_old_string && saw_date && saw_current);
}

void collect_vcpkg_fixture_without_history_does_not_invent_it() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "current-only";
    input.documents["ports/solo/vcpkg.json"] =
        R"({"name":"solo","version-string":"1.0","description":"only current"})";
    const auto result = collect_vcpkg(input);
    assert(result.records.size() == 1);
    assert(result.records.front().at("package").at("metadata").at("scope") == "current");
    assert(result.coverage.at("historyAvailable") == false);
}

void collect_vcpkg_fixture_local_history_uses_each_revision_manifest() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "local-history";
    input.documents = {
        {"versions/a-/alpha.json", R"({"versions":[
            {"version":"1.0","path":"$/ports/alpha/1.0"},
            {"version":"1.0","port-version":1,"path":"$/ports/alpha/1.0_1"}
        ]})"},
        {"ports/alpha/1.0/vcpkg.json", R"({"name":"alpha","version":"1.0",
            "description":"first","dependencies":["zlib"],
            "features":{"tools":{"description":"tools","dependencies":["cmake"]}}})"},
        {"ports/alpha/1.0_1/vcpkg.json", R"({"name":"alpha","version":"1.0","port-version":1,
            "description":"second","dependencies":[{"name":"fmt","features":["core"],"platform":"linux","default-features":false}],
            "features":{"extras":{"dependencies":["boost"]}}})"},
        {"ports/alpha/vcpkg.json", R"({"name":"alpha","version-semver":"2.0.0","dependencies":["current-dep"]})"}
    };
    const auto result = collect_vcpkg(input);
    assert(result.issues.empty());
    assert(result.records.size() == 3);
    assert(result.coverage.at("scope") == "current-and-history");
    bool first = false;
    bool second = false;
    bool current = false;
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        const auto& metadata = package.at("metadata");
        const auto& deps = package.at("dependencies");
        const auto& revision = package.at("revision");
        assert(record.at("identity").at("name") == "alpha");
        if (metadata.at("scope") == "current") {
            current = true;
            assert(package.at("version") == "2.0.0");
            assert(deps.size() == 1);
            assert(deps.at(0).at("name") == "current-dep");
        } else if (metadata.at("path") == "$/ports/alpha/1.0") {
            first = true;
            assert(revision.at("path") == "$/ports/alpha/1.0");
            assert(metadata.at("description") == "first");
            assert(metadata.at("features").contains("tools"));
            assert(deps.size() == 2);
            assert(deps.at(0).at("name") == "zlib");
            assert(deps.at(0).at("role") == "runtime");
            assert(deps.at(1).at("name") == "cmake");
            assert(deps.at(1).at("role") == "feature:tools");
        } else {
            second = true;
            assert(metadata.at("path") == "$/ports/alpha/1.0_1");
            assert(revision.at("port-version") == 1);
            assert(metadata.at("description") == "second");
            assert(deps.size() == 2);
            assert(deps.at(0).at("name") == "fmt");
            assert(deps.at(0).at("features").at(0) == "core");
            assert(deps.at(0).at("platform") == "linux");
            assert(deps.at(0).at("default-features") == false);
            assert(deps.at(1).at("name") == "boost");
            assert(deps.at(1).at("role") == "feature:extras");
        }
    }
    assert(first && second && current);
}

void collect_vcpkg_fixture_mixed_git_and_local_versions() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "mixed";
    input.documents = {
        {"versions/a-/alpha.json", R"({"versions":[
            {"version-semver":"2.0.0","git-tree":"opaque:not-a-hash"},
            {"version-semver":"1.0.0","path":"$/ports/alpha/1.0.0"}
        ]})"},
        {"ports/alpha/1.0.0/vcpkg.json", R"({"name":"alpha","version-semver":"1.0.0","dependencies":["zlib"]})"}
    };
    const auto result = collect_vcpkg(input);
    assert(result.issues.empty());
    assert(result.records.size() == 2);
    const auto& git = result.records.at(0).at("package");
    const auto& local = result.records.at(1).at("package");
    assert(git.at("dependencies").empty());
    assert(local.at("revision").at("path") == "$/ports/alpha/1.0.0");
    assert(local.at("dependencies").at(0).at("name") == "zlib");
}

void collect_vcpkg_fixture_reports_unsupplied_and_unsupported_entries() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "missing";
    input.documents = {
        {"versions/a-/alpha.json", R"({"versions":[
            {"version-string":"1","path":"$/ports/alpha/missing"},
            {"version-string":"2","path":"$/ports/alpha/invalid"},
            {"version-string":"3","path":"$/../outside"},
            {"version-string":"4","path":"$/ports/alpha/4","git-tree":"opaque"},
            {"version-string":"5"},
            {"version-string":"6","path":"$/ports/alpha/wrong"}
        ]})"},
        {"ports/alpha/invalid/vcpkg.json", "{"},
        {"ports/alpha/wrong/vcpkg.json", R"({"name":"other","version-string":"6","dependencies":["wrong-dep"]})"}
    };
    const auto result = collect_vcpkg(input);
    assert(result.records.size() == 3);
    bool missing = false;
    bool invalid = false;
    bool unsupported = false;
    bool incomplete = false;
    bool mismatch = false;
    for (const auto& issue : result.issues) {
        if (issue.at("code") == "missing-document" &&
            issue.at("source") == "ports/alpha/missing/vcpkg.json") missing = true;
        if (issue.at("code") == "invalid-json" &&
            issue.at("source") == "ports/alpha/invalid/vcpkg.json") invalid = true;
        if (issue.at("code") == "unsupported-version") unsupported = true;
        if (issue.at("code") == "incomplete-version") incomplete = true;
        if (issue.at("code") == "name-mismatch") mismatch = true;
    }
    assert(missing && invalid && unsupported && incomplete && mismatch);
    assert(result.coverage.at("completeForInput") == false);
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        assert(package.at("metadata").contains("path"));
        assert(package.at("dependencies").empty());
    }
}

void collect_vcpkg_fixture_standard_version_schemes() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "schemes";
    input.documents = {
        {"versions/a-/alpha.json", R"({"versions":[
            {"version":"4.2","path":"$/ports/alpha/a"},
            {"version-semver":"3.1.0","path":"$/ports/alpha/b"},
            {"version-date":"2024-01-02","path":"$/ports/alpha/c"},
            {"version-string":"release-one","path":"$/ports/alpha/d"}
        ]})"},
        {"ports/alpha/a/vcpkg.json", R"({"name":"alpha","version":"4.2"})"},
        {"ports/alpha/b/vcpkg.json", R"({"name":"alpha","version-semver":"3.1.0"})"},
        {"ports/alpha/c/vcpkg.json", R"({"name":"alpha","version-date":"2024-01-02"})"},
        {"ports/alpha/d/vcpkg.json", R"({"name":"alpha","version-string":"release-one"})"}
    };
    const auto result = collect_vcpkg(input);
    assert(result.issues.empty());
    assert(result.records.size() == 4);
    const char* versions[] = {"4.2", "3.1.0", "2024-01-02", "release-one"};
    const char* schemes[] = {"version", "version-semver", "version-date", "version-string"};
    for (std::size_t i = 0; i < result.records.size(); ++i) {
        const auto& package = result.records.at(i).at("package");
        assert(package.at("version") == versions[i]);
        assert(package.at("metadata").at("scope") == "history");
        assert(package.at("metadata").at("versionScheme") == schemes[i]);
    }
}

} // namespace
} // namespace cx::upstream_native

int main() {
    using namespace cx::upstream_native;
    collect_vcpkg_fixture_covers_history_current_and_features();
    collect_vcpkg_fixture_without_history_does_not_invent_it();
    collect_vcpkg_fixture_local_history_uses_each_revision_manifest();
    collect_vcpkg_fixture_mixed_git_and_local_versions();
    collect_vcpkg_fixture_reports_unsupplied_and_unsupported_entries();
    collect_vcpkg_fixture_standard_version_schemes();
}
