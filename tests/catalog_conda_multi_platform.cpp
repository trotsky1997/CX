// SPDX-License-Identifier: Apache-2.0
#include "catalog_conda_multi_platform.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::upstream_native;

namespace {

Json package(const string& subdir, const string& build, int number) {
    return Json{{"name", "demo"}, {"version", "1.2"}, {"build", build},
                {"build_number", number}, {"subdir", subdir},
                {"noarch", subdir == "noarch" ? Json("python") : Json()},
                {"depends", Json::array({"python >=3.10", "libfoo >=2,<3"})},
                {"constrains", Json::array({"bar <4"})}};
}

Json document(const string& subdir, const string& build) {
    Json doc{{"packages", Json::object()}, {"packages.conda", Json::object()},
             {"removed", Json::array()}};
    doc["packages.conda"]["demo-1.2-shared.conda"] = package(subdir, build, 3);
    return doc;
}

Json patch(const Json& operations) {
    return Json{{"operations", operations}};
}

// Call from the project's normal unit-test entry point.
void check_multi_platform_conda() {
    CondaMultiPlatformCatalog catalog;
    Json linux = document("linux-64", "linux_3");
    Json windows = document("win-64", "win_3");
    Json noarch = document("noarch", "py_3");
    catalog.set_repodata("linux-64", linux);
    catalog.set_repodata("win-64", windows);
    catalog.set_repodata("noarch", noarch);
    linux["packages.conda"].erase("demo-1.2-shared.conda");
    assert(catalog.repodata("linux-64")["packages.conda"].size() == 1);

    const auto initial = catalog.collect("conda-forge", "s1");
    assert(initial.records.size() == 3);
    const auto saved_windows = catalog.repodata("win-64");
    const auto saved_noarch = catalog.repodata("noarch");
    assert(saved_noarch["packages.conda"]["demo-1.2-shared.conda"]["noarch"] == "python");
    assert(saved_windows["packages.conda"]["demo-1.2-shared.conda"]["depends"][1] == "libfoo >=2,<3");

    catalog.apply_incremental("linux-64", patch(Json::array({
        Json{{"op", "remove"}, {"filename", "demo-1.2-shared.conda"}}
    })));
    assert(catalog.repodata("linux-64")["packages.conda"].empty());
    assert(catalog.repodata("win-64") == saved_windows);
    assert(catalog.repodata("noarch") == saved_noarch);
    assert(catalog.removed() == Json::array({Json{{"subdir", "linux-64"},
                                                {"filename", "demo-1.2-shared.conda"}}}));
    assert(catalog.collect("conda-forge", "s2").records.size() == 2);

    catalog.apply_incremental("win-64", patch(Json::array({
        Json{{"op", "update"}, {"filename", "demo-1.2-shared.conda"},
             {"record", Json{{"build_number", 4}, {"depends", Json::array({"python >=3.11"})}}}}
    })));
    const Json updated = catalog.repodata("win-64")["packages.conda"]["demo-1.2-shared.conda"];
    assert(updated["build"] == "win_3");
    assert(updated["version"] == "1.2");
    assert(updated["build_number"] == 4);
    assert(updated["depends"] == Json::array({"python >=3.11"}));
    assert(updated["constrains"] == Json::array({"bar <4"}));
    assert(catalog.repodata("noarch") == saved_noarch);

    catalog.apply_incremental("linux-64", patch(Json::array({
        Json{{"op", "add"}, {"filename", "demo-1.2-shared.conda"},
             {"record", package("linux-64", "linux_3", 3)}}
    })));
    assert(catalog.removed().empty());
    assert(catalog.collect("conda-forge", "s3").records.size() == 3);

    const Json before_failure = catalog.repodata("linux-64");
    bool rejected = false;
    try {
        catalog.apply_incremental("linux-64", patch(Json::array({
            Json{{"op", "remove"}, {"filename", "demo-1.2-shared.conda"}},
            Json{{"op", "update"}, {"filename", "missing.conda"}, {"record", Json::object()}}
        })));
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    assert(catalog.repodata("linux-64") == before_failure);
    assert(catalog.removed().empty());

    Json withdrawn = document("noarch", "py_3");
    withdrawn["removed"].push_back("demo-1.2-shared.conda");
    catalog.set_repodata("noarch", withdrawn);
    assert(catalog.collect("conda-forge", "s4").records.size() == 2);
    assert(catalog.removed()[0]["subdir"] == "noarch");
    assert(catalog.repodata("win-64")["packages.conda"]["demo-1.2-shared.conda"] == updated);
}

} // namespace
