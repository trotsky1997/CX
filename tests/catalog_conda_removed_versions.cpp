// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_conda_removed_versions.hpp"

#include <cassert>
#include <stdexcept>

using cx::Json;
using cx::string;
using cx::upstream_native::catalog_conda_removed_versions;

int main() {
    const Json snapshot = {
        {"packages", {{"demo-1.2-py_0.tar.bz2",
                        {{"name", "demo"}, {"version", "1.2"},
                         {"build", "py_0"}, {"build_number", 0}}}}},
        {"packages.conda", {{"demo-1.3-py_1.conda",
                              {{"name", "demo"}, {"version", "1.3"},
                               {"build", "py_1"}, {"build_number", 1}}}}},
        {"removed", Json::array({"demo-1.1-py_0.tar.bz2"})}
    };

    const Json result = catalog_conda_removed_versions(snapshot, "linux-64");
    assert(result.at("records").size() == 2);
    assert(result.at("records")[0].at("filename") == "demo-1.2-py_0.tar.bz2");
    assert(result.at("records")[0].at("subdir") == "linux-64");
    assert(result.at("records")[0].at("build") == "py_0");
    assert(result.at("records")[0].at("build_number") == 0);
    assert(result.at("records")[1].at("filename") == "demo-1.3-py_1.conda");
    assert(result.at("records")[1].at("package_format") == "conda");
    assert(result.at("removed").size() == 1);
    assert(result.at("removed")[0].at("filename") == "demo-1.1-py_0.tar.bz2");
    assert(result.at("coverage").at("complete") == true);

    // No absence-based evidence is created for an old record omitted from a
    // later explicit snapshot.
    const Json later = {{"packages", Json::object()}, {"packages.conda", Json::object()}};
    const Json later_result = catalog_conda_removed_versions(later, "linux-64");
    assert(later_result.at("records").empty());
    assert(later_result.at("removed").empty());

    bool rejected = false;
    try {
        catalog_conda_removed_versions(
            {{"packages", Json::object()}, {"packages.conda", Json::object()},
             {"removed", Json::array({"../outside.conda"})}}, "linux-64");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
    return 0;
}
