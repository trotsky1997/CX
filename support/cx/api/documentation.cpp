// SPDX-License-Identifier: Apache-2.0
#include "documentation.hpp"
#include <cx/json.hpp>

namespace cx::api {
std::expected<void, AppError> expose_openapi(App& app,OpenApiInfo info,std::string path) {
    std::string document;
    try { document=cx::json::stringify(openapi_document(app,std::move(info))); }
    catch(const std::exception& ex) { return std::unexpected(AppError{AppErrorCode::invalid_metadata,ex.what(),{}}); }
    RouteSpec route;
    route.method="GET"; route.path=std::move(path); route.operation_id="cx.openapi";
    route.summary="OpenAPI document";
    route.include_in_schema=false;
    route.responses.push_back({200,"OpenAPI document",BodySpec{"application/json",cx::json::object{},true}});
    return app.add(std::move(route),[document=std::move(document)](const RequestContext&) {
        cx::http::Response response;
        (void)response.headers.set("Content-Type","application/json");
        for(unsigned char c:document) response.body.push_back(static_cast<std::byte>(c));
        return response;
    });
}
}
