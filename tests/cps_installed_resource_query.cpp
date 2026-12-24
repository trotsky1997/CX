// SPDX-License-Identifier: Apache-2.0
#include "cps_installed_resource_query.hpp"

#include <cassert>

using namespace cx;

using namespace cx::cps;

namespace {

Json fixture() {
    return Json{
        {"package", "Example"},
        {"configuration", "Release"},
        {"files", Json::array({
            Json{{"destination", "include/shared.hpp"}, {"kind", "header"},
                 {"component", "Core"}, {"components", Json::array({"Core", "Extras"})},
                 {"targets", Json::array({"core", "extras"})}},
            Json{{"destination", "lib/core.a"}, {"kind", "link"},
                 {"component", "Core"}, {"target", "core"}},
            Json{{"path", "lib/debug.a"}, {"kind", "link"}, {"component", "Core"},
                 {"target", "core"}, {"configuration", "Debug"}}
        })},
        {"runtimeReferences", Json::array({"lib/borrowed.so"})}
    };
}

void query_shared_and_filtered_records() {
    const auto manifest = fixture();
    auto all = installed_resource_query(manifest);
    assert(all && all->at("status") == "found");
    assert(all->at("files").size() == 3);
    InstalledResourceQuery query;
    query.package = "Example";
    query.component = "Extras";
    query.target = "extras";
    query.configuration = "Release";
    query.kind = "header";
    auto shared = installed_resource_query(manifest, query);
    assert(shared && shared->at("files").size() == 1);
    assert(shared->at("files").at(0).at("path") == "include/shared.hpp");
    assert(shared->at("files").at(0).at("components").size() == 2);
    query.kind = "runtime";
    auto missing = installed_resource_query(manifest, query);
    assert(missing && missing->at("status") == "missing" && missing->at("files").empty());
    query = {};
    query.configuration = "Debug";
    auto debug = installed_resource_query(manifest, query);
    assert(debug && debug->at("files").size() == 1);
    assert(debug->at("files").at(0).at("path") == "lib/debug.a");
    query.package = "Other";
    auto other = installed_resource_query(manifest, query);
    assert(!other && other.error().code == "package-not-found");
    assert(manifest == fixture());
}

void reject_invalid_records() {
    auto manifest = fixture();
    manifest["files"][0]["destination"] = "../outside.hpp";
    assert(!installed_resource_query(manifest));
    manifest = fixture();
    manifest["files"][0]["destination"] = "C:\\outside.hpp";
    assert(!installed_resource_query(manifest));
    manifest = fixture();
    manifest["files"][0]["components"] = Json::array({42});
    assert(!installed_resource_query(manifest));
    manifest = fixture();
    manifest["files"] = Json::array();
    auto empty = installed_resource_query(manifest);
    assert(empty && empty->at("status") == "missing");
    assert(!installed_resource_query(Json::object()));
}

} // namespace

int main() {
    query_shared_and_filtered_records();
    reject_invalid_records();
}
