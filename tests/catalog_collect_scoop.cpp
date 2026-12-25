// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <set>

using namespace cx::upstream_native;
using cx::string;

namespace {
void test_versions_and_architectures() {
    CollectionInput input;
    input.registry = "scoop";
    input.snapshot = "fixture";
    input.documents = {
        {"bucket/demo.json", R"({
            "version":"2.1", "description":"fixture app",
            "url":"https://example.invalid/demo.zip", "hash":"opaque-checksum",
            "architecture":{
                "32bit":{"url":"https://example.invalid/demo32.zip"},
                "64bit":{"url":"https://example.invalid/demo64.zip","hash":"h64"},
                "arm64":{"url":"https://example.invalid/demo-arm.zip","hash":"harm",
                         "depends":["main/runtime","extras/helper"]}
            },
            "depends":["main/runtime"],
            "suggest":{"Editor":["extras/editor","other-editor"]},
            "autoupdate":{"url":"https://example.invalid/latest.zip"},
            "checkver":{"url":"opaque upstream value"}
        })"},
        {"history/1.0/bucket/demo.json", R"({"version":"1.0","url":"old.zip","depends":"runtime"})"},
        {"history/1.5/bucket/demo.json", R"({"architecture":{"64bit":{"url":"old64.zip"},"arm64":{"url":"oldarm.zip"}}})"},
        {"bucket/plain.json", R"({"version":"3.0","depends":"main/runtime","suggest":"extras/editor"})"},
        {"bucket/README.md", "ignored"},
        {"bucket/index.json", "{}"}
    };
    auto result = collect_scoop(input);
    assert(result.records.size() == 7);
    assert(result.issues.empty());
    assert(result.coverage.at("historyAvailable") == true);
    assert(result.coverage.at("completeForInput") == true);
    std::set<string> ids;
    bool plain = false, old = false, arm = false, old_arm = false;
    for (const auto& record : result.records) {
        const auto& identity = record.at("identity");
        const auto& observed = record.at("observed");
        const auto& package = record.at("package");
        const auto& variant = identity.at("variant");
        assert(ids.insert(record.at("id").get<string>()).second);
        assert(observed.at("snapshot") == "fixture");
        assert(observed.at("metadataOnly") == true);
        assert(observed.at("resolverAuthorized") == false);
        assert(identity.at("version") == package.at("version"));
        assert(variant == package.at("variant"));
        if (identity.at("name") == "plain") {
            plain = true;
            assert(identity.at("nativeId") == "scoop:plain");
            assert(variant.empty());
            const auto& edges = package.at("dependencies");
            assert(edges.size() == 2);
            assert(edges.at(0).at("name") == "runtime");
            assert(edges.at(0).at("bucket") == "main");
            assert(edges.at(1).at("role") == "suggest");
            assert(edges.at(1).at("bucket") == "extras");
        }
        if (identity.at("name") == "demo" && identity.at("version") == "1.0") {
            old = true;
            assert(observed.at("sourcePath") == "history/1.0/bucket/demo.json");
            assert(package.at("metadata").at("historical") == true);
            assert(package.at("dependencies").at(0).at("name") == "runtime");
        }
        if (identity.at("name") == "demo" && variant.value("architecture", string{}) == "arm64") {
            if (identity.at("version") == "1.5") {
                old_arm = true;
                assert(package.at("metadata").at("url") == "oldarm.zip");
            } else {
                arm = true;
                assert(identity.at("version") == "2.1");
                const auto& edges = package.at("dependencies");
                assert(edges.size() == 4);
                assert(edges.at(1).at("name") == "helper");
                assert(edges.at(1).at("bucket") == "extras");
                assert(edges.at(2).at("role") == "suggest");
                assert(edges.at(2).at("suggestion") == "Editor");
            }
        }
    }
    assert(plain && old && arm && old_arm);
    auto again = collect_scoop(input);
    assert(again.records == result.records);
}

void test_partial_coverage() {
    CollectionInput input;
    input.registry = "scoop";
    input.snapshot = "partial";
    input.documents = {
        {"bucket/mixed.json", R"({"version":"4","architecture":{
            "64bit":{"url":"good.zip"},"arm64":null,"mips":{"url":"bad.zip"}
        }})"},
        {"bucket/broken.json", "{"},
        {"bucket/invalid.json", R"({"version":"1","architecture":[]})"},
        {"bucket/unknown.json", R"({"version":"1","architecture":{"riscv":{}}})"},
        {"history/1.0/bucket/mismatch.json", R"({"version":"2"})"},
        {"history/1.0/bucket/broken.json", "{"}
    };
    auto result = collect_scoop(input);
    assert(result.records.size() == 1);
    assert(result.records.at(0).at("identity").at("variant").at("architecture") == "64bit");
    assert(result.coverage.at("completeForInput") == false);
    assert(result.coverage.at("inputScopeOnly") == true);
    assert(result.coverage.at("historyAvailable") == true);
    std::set<string> codes;
    for (const auto& issue : result.issues) codes.insert(issue.at("code").get<string>());
    assert(codes.contains("invalid-json"));
    assert(codes.contains("invalid_architecture"));
    assert(codes.contains("unsupported_architecture"));
    assert(codes.contains("version_mismatch"));
}

void test_standalone_current_identity() {
    CollectionInput input;
    input.registry = "scoop";
    input.snapshot = "current";
    input.documents = {{"bucket/demo.json", R"({"version":"2.1","url":"demo.zip"})"}};
    auto result = collect_scoop(input);
    assert(result.records.size() == 1);
    assert(result.records.at(0).at("id") == "scoop/scoop/scoop:demo");
    assert(result.records.at(0).at("identity").at("nativeId") == "scoop:demo");
    assert(result.coverage.at("historyAvailable") == false);
    assert(result.issues.empty());
}
void test_dependency_metadata_coverage() {
    CollectionInput input;
    input.registry = "scoop";
    input.snapshot = "dependency-intent";
    input.documents = {
        {"bucket/demo.json", R"({
          "version":"2",
          "depends":["main/runtime",7],
          "suggest":{"Editors":["extras/editor",null]},
          "architecture":{"64bit":{},"arm64":{"depends":["arm-runtime"],"suggest":{}}}
        })"},
        {"history/1/bucket/demo.json", R"({
          "version":"1","depends":["runtime",""],"suggest":["extras/tool","/empty-bucket"]
        })"}
    };
    const auto result = collect_scoop(input);
    assert(result.records.size() == 3 && result.issues.size() == 4);
    assert(result.coverage["completeForInput"] == false);
    bool saw64=false, sawarm=false, sawhistory=false;
    for (const auto& row:result.records) {
        const auto& pkg = row["package"];
        const auto& deps = pkg["dependencies"];
        assert(row["capability"] == "metadata-only" && row["observed"]["resolverAuthorized"] == false);
        for (const auto& dep : deps) assert(dep["requirement"] == "");
        if (pkg["version"] == "1") {
            sawhistory=true;
            assert(deps.size() == 2 && deps[0]["name"] == "runtime");
            assert(deps[1]["name"] == "tool" && deps[1]["bucket"] == "extras");
        } else if (pkg["variant"]["architecture"] == "64bit") {
            saw64=true;
            assert(deps.size() == 2 && deps[0]["role"] == "runtime" && deps[0]["bucket"] == "main");
            assert(deps[1]["role"] == "suggest" && deps[1]["suggestion"] == "Editors");
        } else {
            sawarm=true;
            assert(deps.size() == 1 && deps[0]["name"] == "arm-runtime");
        }
    }
    assert(saw64 && sawarm && sawhistory);
    unsigned current=0, history=0;
    for (const auto& issue:result.issues) {
        assert(issue["code"] == "invalid_dependency");
        if (issue["source"] == "bucket/demo.json") ++current;
        else if (issue["source"] == "history/1/bucket/demo.json") ++history;
    }
    assert(current == 2 && history == 2);
}
} // namespace

int main() {
    test_versions_and_architectures();
    test_partial_coverage();
    test_standalone_current_identity();
    test_dependency_metadata_coverage();
    return 0;
}
