// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;

int main() {
    CollectionInput input;
    input.registry = "fixture-vcpkg";
    input.snapshot = "local-dependency-intent";
    const string manifest = R"({
      "name":"alpha","version":"1.0",
      "dependencies":[
        "plain",
        {"name":"build-tool","host":true,"version>=":"2.0#1","features":["tool"],"platform":"linux","default-features":false},
        {"name":"target-lib","host":false,"version>=":"1.2.3"},
        {"name":"bad","host":"true","version>=":7},
        {"name":"blank","version>=":"  "}
      ],
      "features":{"extra":{"dependencies":[{"name":"feature-tool","host":true,"version>=":"2024-01-01"}]}}
    })";
    input.documents = {
        {"ports/alpha/vcpkg.json", manifest},
        {"versions/a-/alpha.json", R"({"versions":[{"version":"1.0","path":"$/history/alpha"}]})"},
        {"history/alpha/vcpkg.json", manifest}
    };
    const auto result = collect_vcpkg(input);
    assert(result.records.size() == 2 && result.issues.size() == 6);
    assert(result.coverage["completeForInput"] == false);
    bool current = false, history = false;
    for (const auto& record : result.records) {
        assert(record["capability"] == "metadata-only");
        assert(record["observed"]["resolverAuthorized"] == false);
        const auto& package = record["package"];
        current |= package["metadata"]["scope"] == "current";
        history |= package["metadata"]["scope"] == "history";
        const auto& deps = package["dependencies"];
        assert(deps.size() == 6);
        assert(deps[0]["name"] == "plain" && deps[0]["requirement"] == "" && !deps[0].contains("host"));
        assert(deps[1]["name"] == "build-tool" && deps[1]["host"] == true);
        assert(deps[1]["version>="] == "2.0#1" && deps[1]["requirement"] == ">=2.0#1");
        assert(deps[1]["platform"] == "linux" && deps[1]["default-features"] == false);
        assert(deps[1]["features"][0] == "tool" && deps[1]["role"] == "runtime");
        assert(deps[2]["host"] == false && deps[2]["requirement"] == ">=1.2.3");
        assert(!deps[3].contains("host") && !deps[3].contains("version>=") && deps[3]["requirement"] == "");
        assert(!deps[4].contains("version>=") && deps[4]["requirement"] == "");
        assert(deps[5]["role"] == "feature:extra" && deps[5]["host"] == true);
        assert(deps[5]["version>="] == "2024-01-01" && deps[5]["requirement"] == ">=2024-01-01");
    }
    assert(current && history);
    for (const auto& issue : result.issues)
        assert(issue["code"] == "invalid-dependency");
}
