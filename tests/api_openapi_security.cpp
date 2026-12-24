// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi.hpp>

#include <span>
#include <string>
#include <vector>

namespace {
using namespace cx::api;

RouteSpec route(std::string id) {
    RouteSpec result;
    result.method="GET";
    result.path="/"+id;
    result.operation_id=std::move(id);
    result.responses.push_back(ResponseSpec{200,"OK",std::nullopt});
    return result;
}

bool global_and_override_coexist_with_schemas() {
    auto public_route=route("publicOperation");
    auto private_route=route("privateOperation");
    std::vector<RouteSpec> routes{public_route,private_route};
    OpenApiInfo info{"Example","1.0",{}};
    info.security_schemes.push_back(OpenApiSecurityScheme{"Bearer",OpenApiSecuritySchemeType::bearer,"JWT"});
    info.security.push_back(OpenApiSecurityRequirement{{"Bearer",{}}});
    info.operation_security.emplace("publicOperation",std::vector<OpenApiSecurityRequirement>{});
    auto doc=openapi_document(routes,std::move(info),cx::json::object{{"Record",cx::json::object{{"type","object"}}}});
    const auto& paths=doc.at("paths");
    const auto& public_op=paths.at("/publicOperation").at("get");
    const auto& private_op=paths.at("/privateOperation").at("get");
    const auto& components=doc.at("components");
    return public_op.at("operationId").as<std::string>()=="publicOperation" &&
           public_op.at("security").as<cx::json::array>().empty() &&
           private_op.at("security").as<cx::json::array>().size()==1 &&
           private_op.at("security").as<cx::json::array>().front().at("Bearer").as<cx::json::array>().empty() &&
           components.at("schemas").as<cx::json::object>().contains("Record") &&
           components.at("securitySchemes").as<cx::json::object>().contains("Bearer");
}

bool absent_security_emits_no_schemes() {
    auto r=route("plainOperation");
    auto doc=openapi_document(std::span<const RouteSpec>(&r,1),OpenApiInfo{"Example","1.0",{}});
    return !doc.as<cx::json::object>().contains("components") &&
           !doc.at("paths").at("/plainOperation").at("get").as<cx::json::object>().contains("security");
}
}

int main() {
    return global_and_override_coexist_with_schemas() && absent_security_emits_no_schemes() ? 0 : 1;
}
