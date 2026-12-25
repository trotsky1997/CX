// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <set>
#include <string>

using namespace cx::upstream_native;
using cx::string;

namespace {

bool has_issue(const CollectionResult& result, const std::string& code, const std::string& source) {
    for (const auto& issue : result.issues) {
        if (issue.at("code") == code && issue.at("source") == source) return true;
    }
    return false;
}

} // namespace

int main() {
    CollectionInput input;
    input.registry = "conda-forge";
    input.snapshot = "fixture";
    input.documents["linux-64/repodata.json"] = R"json({
      "info":{"subdir":"linux-64"},
      "packages":{
        "alpha-1.2-h123_0.tar.bz2":{"name":"alpha","version":"1.2","build":"h123_0","build_number":0,"depends":["libc >=2.17"],"constrains":["python <4"],"license":"BSD-3-Clause"},
        "alpha-1.2-h456_1.tar.bz2":{"name":"alpha","version":"1.2","build":"h456_1","build_number":1,"depends":[]}
      },
      "packages.conda":{
        "alpha-1.2-h123_0.conda":{"name":"alpha","version":"1.2","build":"h123_0","build_number":0,"depends":["libc >=2.17"],"constrains":["python <4"],"license":"BSD-3-Clause"}
      },
      "removed":["old-0.1-h0.tar.bz2"]
    })json";
    input.documents["linux-64/current_repodata.json"] = R"json({
      "packages":{"ignored-1-h0.tar.bz2":{"name":"ignored","version":"1","build":"h0"}},
      "removed":["ignored.tar.bz2"]
    })json";
    input.documents["noarch/current_repodata.json"] = R"json({
      "packages":{"beta-2-py_0.tar.bz2":{"name":"beta","version":"2","build":"py_0","depends":["python >=3"],"constrains":["alpha >=1"]}},
      "removed":["older-1-py_0.tar.bz2"]
    })json";
    input.documents["osx-64/repodata.json"] = R"json({
      "packages":{"legacy-1-h0.tar.bz2":{"name":"legacy","version":"1","build":"h0"}}
    })json";

    const CollectionResult result = collect_conda(input);
    assert(result.records.is_array());
    assert(result.records.size() == 5);
    assert(result.issues.size() == 1);
    assert(has_issue(result, "partial_repodata", "noarch/current_repodata.json"));
    assert(result.coverage.at("completeForInput") == false);
    assert(result.coverage.at("platforms").size() == 3);
    assert(result.coverage.at("removed").size() == 2);
    assert(result.coverage.at("removed").at(0).at("subdir") == "linux-64");
    assert(result.coverage.at("removed").at(0).at("filename") == "old-0.1-h0.tar.bz2");
    assert(result.coverage.at("removed").at(1).at("subdir") == "noarch");
    assert(result.coverage.at("removed").at(1).at("filename") == "older-1-py_0.tar.bz2");

    bool saw_tar = false;
    bool saw_conda = false;
    bool saw_second_build = false;
    bool saw_fallback = false;
    bool saw_legacy = false;
    std::set<std::string> ids;
    for (const auto& record : result.records) {
        assert(ids.insert(record.at("id").get<std::string>()).second);
        const auto& identity = record.at("identity");
        const auto& revision = identity.at("revision");
        const auto& package = record.at("package");
        const auto& metadata = package.at("metadata");
        const auto subdir = revision.at("subdir").get<std::string>();
        assert(identity.at("variant").at("subdir") == subdir);
        assert(package.at("revision") == revision);
        const auto name = identity.at("name").get<std::string>();
        assert(name != "ignored");
        if (name == "alpha") {
            assert(subdir == "linux-64");
            if (revision.at("build") == "h456_1") {
                saw_second_build = true;
                assert(revision.at("build_number") == 1);
            } else {
                assert(revision.at("build") == "h123_0");
                if (revision.at("format") == "tar.bz2") saw_tar = true;
                if (revision.at("format") == "conda") saw_conda = true;
                assert(metadata.at("depends").at(0) == "libc >=2.17");
                assert(metadata.at("constrains").at(0) == "python <4");
                const auto& deps = package.at("dependencies");
                assert(deps.size() == 2);
                assert(deps.at(0).at("name") == "libc");
                assert(deps.at(0).at("requirement") == "libc >=2.17");
                assert(deps.at(0).at("role") == "depends");
                assert(deps.at(1).at("name") == "python");
                assert(deps.at(1).at("role") == "constrains");
            }
        } else if (name == "beta") {
            saw_fallback = true;
            assert(subdir == "noarch");
            assert(record.at("observed").at("sourcePath") == "noarch/current_repodata.json");
            assert(package.at("dependencies").size() == 2);
        } else if (name == "legacy") {
            saw_legacy = true;
            assert(subdir == "osx-64");
        }
    }
    assert(saw_tar && saw_conda && saw_second_build && saw_fallback && saw_legacy);

    CollectionInput invalid;
    invalid.registry = input.registry;
    invalid.snapshot = input.snapshot;
    invalid.documents["linux-64/repodata.json"] = R"json({"packages":{},"removed":["old.conda",42]})json";
    invalid.documents["noarch/current_repodata.json"] = R"json({"packages":{},"removed":false})json";
    const auto invalid_result = collect_conda(invalid);
    assert(has_issue(invalid_result, "invalid_removed_entry", "linux-64/repodata.json"));
    assert(has_issue(invalid_result, "invalid_removed", "noarch/current_repodata.json"));
    assert(invalid_result.coverage.at("removed").size() == 1);
    CollectionInput inconsistent;
    inconsistent.registry = "conda-forge";
    inconsistent.snapshot = "subdir-intent";
    inconsistent.documents["linux-64/repodata.json"] = R"({
      "info":{"subdir":"linux-64"},
      "packages":{
        "match.tar.bz2":{"name":"match","version":"1","build":"a","subdir":"linux-64"},
        "legacy.tar.bz2":{"name":"legacy","version":"1","build":"a"},
        "wrong.tar.bz2":{"name":"wrong","version":"1","build":"a","subdir":"osx-64"}
      },
      "packages.conda":{
        "malformed.conda":{"name":"malformed","version":"1","build":"a","subdir":42},
        "empty.conda":{"name":"empty","version":"1","build":"a","subdir":""}
      },
      "removed":["known.tar.bz2"]
    })";
    inconsistent.documents["osx-64/repodata.json"] = R"({
      "info":{"subdir":"linux-64"},
      "packages":{"rejected.tar.bz2":{"name":"rejected","version":"1","build":"a"}},
      "removed":["wrong-platform.tar.bz2"]
    })";
    inconsistent.documents["noarch/repodata.json"] = R"({
      "info":null, "packages":{},
      "removed":["untrusted-noarch.tar.bz2"]
    })";
    const auto consistent = collect_conda(inconsistent);
    assert(consistent.records.size() == 2 && consistent.issues.size() == 5);
    assert(consistent.coverage["completeForInput"] == false);
    assert(consistent.coverage["platforms"].size() == 1);
    assert(consistent.coverage["platforms"][0]["subdir"] == "linux-64");
    assert(consistent.coverage["removed"].size() == 1);
    assert(consistent.coverage["removed"][0]["filename"] == "known.tar.bz2");
    unsigned package_issues=0, index_issues=0;
    for (const auto& issue:consistent.issues) {
        if (issue["code"] == "invalid_package_subdir") ++package_issues;
        else if (issue["code"] == "invalid_repodata_subdir") ++index_issues;
    }
    assert(package_issues == 3 && index_issues == 2);
    for (const auto& row:consistent.records) {
        assert(row["identity"]["variant"]["subdir"] == "linux-64");
        assert(row["package"]["name"] == "match" || row["package"]["name"] == "legacy");
        assert(row["capability"] == "metadata-only");
        assert(row["observed"]["resolverAuthorized"] == false);
    }
    return 0;
}
