// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
int main() {
    CollectionInput input;
    input.registry="fixture-vcpkg";
    input.snapshot="local-revisions";
    input.documents={
        {"versions/a-/alpha.json", R"({"versions":[
          {"version-string":"1.0","port-version":2,"path":"$/ports/alpha/r1"},
          {"version":"2.0","path":"$/ports/alpha/r2"},
          {"version-semver":"3.0.0","path":"$/ports/alpha/r3"},
          {"version":"4.0","port-version":1,"path":"$/ports/alpha/r4"},
          {"version":"5.0","path":"$/ports/alpha/r5"}
        ]})"},
        {"ports/alpha/r1/vcpkg.json",R"({"name":"alpha","version-string":"1.0","port-version":2,
           "description":"matching snapshot","dependencies":["right"]})"},
        {"ports/alpha/r2/vcpkg.json",R"({"name":"alpha","version":"2.1","description":"wrong value","dependencies":["wrong-value"]})"},
        {"ports/alpha/r3/vcpkg.json",R"({"name":"alpha","version-string":"3.0.0","description":"wrong scheme","dependencies":["wrong-scheme"]})"},
        {"ports/alpha/r4/vcpkg.json",R"({"name":"alpha","version":"4.0","description":"wrong port revision","dependencies":["wrong-port"]})"},
        {"ports/alpha/r5/vcpkg.json",R"({"name":"alpha","description":"missing version","dependencies":["missing-version"]})"}
    };
    const auto result=collect_vcpkg(input);
    assert(result.records.size()==5 && result.issues.size()==4);
    assert(result.coverage["historyAvailable"]==true);
    assert(result.coverage["completeForInput"]==false);
    unsigned matched=0,mismatched=0;
    for(const auto &row:result.records) {
        assert(row["capability"]=="metadata-only");
        assert(row["observed"]["resolverAuthorized"]==false);
        const auto &package=row["package"];
        const auto &meta=package["metadata"];
        assert(meta["scope"]=="history" && meta.contains("path"));
        assert(package["revision"]["path"]==meta["path"]);
        if(package["version"]=="1.0") {
            ++matched;
            assert(meta["versionScheme"]=="version-string");
            assert(package["revision"]["port-version"]==2);
            assert(meta["description"]=="matching snapshot");
            assert(package["dependencies"].size()==1);
            assert(package["dependencies"][0]["name"]=="right");
        } else {
            ++mismatched;
            assert(!meta.contains("description"));
            assert(package["dependencies"].empty());
        }
    }
    assert(matched==1 && mismatched==4);
    for(const auto &issue:result.issues) {
        assert(issue["code"]=="version-mismatch");
        assert(issue["message"]=="vcpkg manifest version identity does not match its versions entry");
    }
}
