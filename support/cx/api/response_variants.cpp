// SPDX-License-Identifier: Apache-2.0
#include "response_variants.hpp"

#include <cx/api/errors.hpp>
#include <algorithm>
#include <set>

namespace cx::api {
namespace {

AppError metadata_error(std::string detail) {
    return {AppErrorCode::invalid_metadata,std::move(detail),{}};
}

std::string_view trim(std::string_view value) {
    while(!value.empty() && (value.front()==' ' || value.front()=='\t')) value.remove_prefix(1);
    while(!value.empty() && (value.back()==' ' || value.back()=='\t')) value.remove_suffix(1);
    return value;
}

bool vary_accept(cx::http::Headers& headers) {
    for(auto field:headers.all("Vary")) {
        while(!field.empty()) {
            const auto comma=field.find(',');
            const auto token=trim(field.substr(0,comma));
            if(token=="*" || cx::http::detail::ascii_iequals(token,"Accept")) return true;
            if(comma==field.npos) break;
            field.remove_prefix(comma+1);
        }
    }
    return headers.append("Vary","Accept").has_value();
}

cx::http::Response problem(unsigned status,std::string title,std::string detail) {
    cx::http::Problem p;
    p.status=status;
    p.title=std::move(title);
    p.detail=std::move(detail);
    return http_error_response(HttpError(std::move(p)));
}

void add_problem_response(RouteSpec& route,unsigned status,const char* description) {
    if(std::none_of(route.responses.begin(),route.responses.end(),
        [status](const ResponseSpec& response) { return response.status==status; }))
        route.responses.push_back({status,description,
            BodySpec{"application/problem+json",http_problem_schema(),true}});
}

} // namespace

std::expected<void,AppError> add_negotiated(
    App& app,RouteSpec route,std::vector<ResponseRepresentation> representations,
    unsigned status,std::string description,cx::http::NegotiationOptions options) {
    if(representations.empty() || status<200 || status>=300 || status==204 || status==205 ||
       description.empty() || options.max_bytes==0 || options.max_items==0)
        return std::unexpected(metadata_error("Invalid negotiated response declaration"));
    if(std::any_of(route.responses.begin(),route.responses.end(),
        [status](const ResponseSpec& response) { return response.status==status; }))
        return std::unexpected(metadata_error("Negotiated status is already declared"));

    std::vector<cx::http::MediaType> available;
    std::set<std::string> names;
    ResponseSpec success{status,std::move(description),std::nullopt};
    for(auto& representation:representations) {
        auto parsed=cx::http::MediaType::parse(representation.body.media_type);
        if(!parsed || parsed->type()=="*" || parsed->subtype()=="*" ||
           !parsed->parameters().empty() || !representation.handler ||
           (!representation.body.schema.is<cx::json::object>() &&
            !representation.body.schema.is<bool>()))
            return std::unexpected(metadata_error("Invalid negotiated representation"));
        representation.body.media_type=parsed->essence();
        if(!names.insert(representation.body.media_type).second)
            return std::unexpected(metadata_error("Duplicate negotiated media type"));
        if(!success.body) success.body=representation.body;
        else success.additional_bodies.push_back(representation.body);
        available.push_back(std::move(*parsed));
    }
    add_problem_response(route,400,"Bad Request");
    add_problem_response(route,406,"Not Acceptable");
    add_problem_response(route,500,"Internal Server Error");
    success.headers.push_back({"Vary",true,cx::json::object{{"type","string"}},"Accept-dependent response"});
    route.responses.push_back(std::move(success));

    return app.add(std::move(route),
        [representations=std::move(representations),available=std::move(available),status,options]
        (const RequestContext& context) {
            std::string accept;
            bool first=true;
            for(auto value:context.request().headers.all("Accept")) {
                if(!first) accept+=",";
                first=false;
                accept+=value;
            }
            auto selected=cx::http::negotiate_media(accept,available,options);
            cx::http::Response response;
            if(!selected) response=problem(400,"Bad Request","Invalid Accept header");
            else if(!*selected) response=problem(406,"Not Acceptable","No declared response representation is acceptable");
            else {
                const auto& representation=representations[(*selected)->index];
                try {
                    response=representation.handler(context);
                    if(response.status==status &&
                       !response.headers.set("Content-Type",representation.body.media_type))
                        response=internal_error_response();
                } catch(const HttpError& error) {
                    response=http_error_response(error);
                } catch(...) {
                    response=internal_error_response();
                }
            }
            if(!vary_accept(response.headers)) return internal_error_response();
            return response;
        });
}

} // namespace cx::api
