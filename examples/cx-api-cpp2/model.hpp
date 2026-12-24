// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api.hpp>
#include <string>

namespace greeting_api {
struct Greeting {
    std::string message;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Greeting::message>("message"));
    }
};

inline bool register_routes(cx::api::App& app) {
    cx::api::RouteSpec spec;
    spec.path="/greeting";
    spec.method="POST";
    spec.operation_id="greeting";
    return cx::api::add_typed<Greeting,Greeting>(app,std::move(spec),[](Greeting input) {
        return Greeting{"Hello, "+input.message};
    }).has_value();
}

inline std::string document(const cx::api::App& app) {
    return cx::json::stringify(cx::api::openapi_document(app,{"Cpp2 greeting API","1.0","Native typed route"}));
}
}
