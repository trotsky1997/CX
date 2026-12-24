// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_conda_repodata_incremental.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::upstream_native;

namespace {

Json fixture() {
    return Json::parse(R"json({
        "info": {"subdir": "linux-64"},
        "packages": {
            "alpha-1.0-py_0.tar.bz2": {
                "name": "alpha", "version": "1.0", "build": "py_0",
                "subdir": "linux-64", "depends": ["python >=3.10"],
                "constrains": ["numpy <3"]
            }
        },
        "packages.conda": {
            "beta-2.0-h0.conda": {
                "name": "beta", "version": "2.0", "build": "h0",
                "subdir": "linux-64", "depends": ["libgcc >=12"]
            }
        },
        "removed": []
    })json");
}

void expect_invalid(const Json& original, const Json& patch) {
    const Json saved = original;
    bool threw = false;
    try {
        (void)apply_conda_repodata_incremental(original, patch);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);
    assert(original == saved);
}

} // namespace

int main() {
    const Json original = fixture();
    const Json patch = Json::parse(R"json({"operations": [
        {"op": "update", "filename": "alpha-1.0-py_0.tar.bz2",
         "record": {"license": "BSD-3-Clause"}},
        {"op": "add", "filename": "gamma-1.0-h0.conda",
         "record": {"name": "gamma", "version": "1.0", "build": "h0",
                    "subdir": "linux-64", "depends": ["beta >=2"]}},
        {"op": "revoke", "filename": "beta-2.0-h0.conda"},
        {"op": "remove", "filename": "alpha-1.0-py_0.tar.bz2"}
    ]})json");
    const Json result = apply_conda_repodata_incremental(original, patch);
    assert(original == fixture());
    assert(result.at("info") == original.at("info"));
    assert(result.at("removed") == original.at("removed"));
    assert(result.at("packages").empty());
    const Json& beta = result.at("packages.conda").at("beta-2.0-h0.conda");
    assert(beta.at("revoked") == true);
    assert(beta.at("depends") == original.at("packages.conda").at("beta-2.0-h0.conda").at("depends"));
    assert(beta.at("subdir") == "linux-64");
    assert(result.at("packages.conda").at("gamma-1.0-h0.conda").at("depends") == Json::parse(R"(["beta >=2"])"));

    const Json update = Json::parse(R"json({"operations": [
        {"op":"update", "filename":"alpha-1.0-py_0.tar.bz2", "record":{"license":"MIT"}}
    ]})json");
    const Json updated = apply_conda_repodata_incremental(original, update);
    const Json& alpha = updated.at("packages").at("alpha-1.0-py_0.tar.bz2");
    const Json& old_alpha = original.at("packages").at("alpha-1.0-py_0.tar.bz2");
    assert(alpha.at("license") == "MIT");
    assert(alpha.at("subdir") == old_alpha.at("subdir"));
    assert(alpha.at("depends") == old_alpha.at("depends"));
    assert(alpha.at("constrains") == old_alpha.at("constrains"));
    assert(apply_conda_repodata_incremental(original, Json::parse(R"({"operations":[]})")) == original);

    expect_invalid(original, Json::parse(R"({"patches":[]})"));
    expect_invalid(original, Json::parse(R"({"operations":{}})"));
    expect_invalid(original, Json::parse(R"({"operations":[null]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"replace","filename":"x.conda"}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"remove","filename":"missing.conda"}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"add","filename":"beta-2.0-h0.conda","record":{}}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"add","filename":"x.conda","record":{"name":"x"}}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"update","filename":"beta-2.0-h0.conda","record":{"depends":42}}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"remove","filename":"../beta.conda"}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[{"op":"revoke","filename":"beta-2.0-h0.conda","record":{}}]})"));
    expect_invalid(original, Json::parse(R"({"operations":[
        {"op":"remove","filename":"beta-2.0-h0.conda"},
        {"op":"remove","filename":"missing.conda"}
    ]})"));
    expect_invalid(Json::parse(R"({"packages":{},"packages.conda":[]})"),
                   Json::parse(R"({"operations":[]})"));
}
