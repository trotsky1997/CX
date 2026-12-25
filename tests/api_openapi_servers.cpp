// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace cx::api;
using cx::json::object;
using cx::json::array;
int main() {
    RouteSpec route;
    route.path = "/items";
    route.operation_id = "items";
    route.responses.push_back({200,"OK",{}});
    route.servers = {{"/items-api","Item API"}};
    RouteSpec other;
    other.path = "/other";
    other.operation_id = "other";
    other.responses.push_back({200,"OK",{}});
    std::vector<RouteSpec> routes{route,other};
    OpenApiInfo info{"Example","1"};
    info.servers = {{"/api","Local API"},{"https://example.invalid/api",""}};
    auto doc = openapi_document(routes, info);
    const auto& root_servers = doc.at("servers").as<array>();
    assert(root_servers.size() == 2);
    assert(root_servers[0].at("url").string() == "/api");
    assert(root_servers[0].at("description").string() == "Local API");
    assert(root_servers[1].at("url").string() == "https://example.invalid/api");
    assert(!root_servers[1].as<object>().contains("description"));
    const auto& paths = doc.at("paths");
    const auto& local = paths.at("/items").at("get").at("servers").as<array>();
    assert(local.size() == 1 && local[0].at("url").string() == "/items-api");
    assert(!paths.at("/other").at("get").as<object>().contains("servers"));
    info.servers.clear();
    routes[0].servers.clear();
    assert(!openapi_document(routes, info).as<object>().contains("servers"));
    for (auto bad : {"", "/{version}/api"}) {
        info.servers = {{bad,""}};
        bool rejected = false;
        try { (void)openapi_document(routes, info); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    info.servers = {{"/{version}/{version}", "Template",
        {{"version", {"v1", {"v1","v2"}, "API version"}}}}};
    routes[0].servers = {{"/{region}/items", "",
        {{"region", {"", {}, ""}}}}};
    auto templated = openapi_document(routes, info);
    const auto& root_server = templated.at("servers").as<array>()[0];
    assert(root_server.at("url").string() == "/{version}/{version}");
    const auto& var = root_server.at("variables").at("version");
    assert(var.at("default").string() == "v1");
    assert(var.at("description").string() == "API version");
    assert(var.at("enum").as<array>().size() == 2);
    const auto& region = templated.at("paths").at("/items").at("get").at("servers")
        .as<array>()[0].at("variables").at("region");
    assert(region.at("default").string().empty());
    assert(!region.as<object>().contains("enum") && !region.as<object>().contains("description"));
    const std::vector<OpenApiServer> invalid_templates{
        {"/{version}", "", {{"other", {"v1", {}, ""}}}},
        {"/static", "", {{"unused", {"v1", {}, ""}}}},
        {"/{version}", "", {{"version", {"v3", {"v1","v2"}, ""}}}},
        {"/{version}", "", {{"version", {"v1", {"v1","v1"}, ""}}}},
        {"/{}", "", {}},
        {"/{version", "", {}},
        {"/version}", "", {}}
    };
    for (const auto& bad : invalid_templates) {
        info.servers = {bad};
        bool rejected = false;
        try { (void)openapi_document(routes, info); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    std::cout << "PASS OpenAPI server variable templates and declared defaults\n";
    std::cout << "PASS OpenAPI local server metadata document and operation scopes\n";
}
