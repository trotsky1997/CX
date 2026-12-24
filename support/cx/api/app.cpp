#include <cx/http/websocket_session.hpp>
// SPDX-License-Identifier: Apache-2.0
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/openapi_path_parameters.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {

cx::http::Response problem(unsigned status, std::string title, std::string detail = {}) {
    cx::http::Problem p;
    p.status = status;
    p.title = std::move(title);
    p.detail = std::move(detail);
    auto built = cx::http::build_problem_response(p);
    if (built) return std::move(*built);
    return internal_error_response();
}

bool valid_media_type(const std::string& type) {
    return !type.empty() && type.find('/') != std::string::npos &&
           type.find_first_of("\r\n \t") == std::string::npos;
}

std::optional<std::string> router_pattern(std::string_view path) {
    if(path.empty() || path.front()!='/') return std::nullopt;
    if(path=="/") return std::string(path);
    std::string out;
    std::size_t begin=1;
    while(begin<=path.size()) {
        auto end=path.find('/',begin);
        if(end==path.npos) end=path.size();
        const auto segment=path.substr(begin,end-begin);
        if(segment.empty()) return std::nullopt;
        out+='/';
        if (segment.starts_with("{") && segment.ends_with("}")) {
            if(segment.size()<3 || segment.substr(1,segment.size()-2).find_first_of("{}")!=segment.npos) return std::nullopt;
            out+=':';
            out+=segment.substr(1,segment.size()-2);
        } else {
            if(segment.find_first_of("{}")!=segment.npos || segment.starts_with(":")) return std::nullopt;
            out+=segment;
        }
        if(end==path.size()) break;
        begin=end+1;
    }
    return out;
}

std::optional<std::string> metadata_error(const RouteSpec& s) {
    if (s.operation_id.empty()) return "Operation ID is required";
    if (s.method.empty() || !std::all_of(s.method.begin(), s.method.end(),
        [](char c) { return c >= 'A' && c <= 'Z'; })) return "Method must be uppercase";
    if (s.path.empty() || s.path.front() != '/' || s.path.find_first_of("?#") != std::string::npos)
        return "Invalid path";
    if (s.request_body && !valid_media_type(s.request_body->media_type)) return "Invalid request media type";
    std::set<std::pair<ParameterLocation, std::string>> parameters;
    for (const auto& p : s.parameters) {
        if (p.name.empty() || !parameters.emplace(p.location, p.name).second)
            return "Empty or duplicate parameter";
        if (p.location == ParameterLocation::path) {
            if (!p.required || s.path.find("{" + p.name + "}") == std::string::npos)
                return "Path parameters must be required and present in the path";
        }
    }
    for (std::size_t i = 0; i < s.path.size();) {
        auto open = s.path.find('{', i);
        if (open == std::string::npos) break;
        auto close = s.path.find('}', open + 1);
        if (close == std::string::npos) return "Unclosed path parameter";
        auto name = s.path.substr(open + 1, close - open - 1);
        if (!parameters.contains({ParameterLocation::path, name})) return "Missing path parameter metadata";
        i = close + 1;
    }
    std::set<unsigned> statuses;
    for (const auto& r : s.responses) {
        if (r.status < 100 || r.status > 599 || r.description.empty() || !statuses.insert(r.status).second)
            return "Invalid or duplicate response status";
        std::set<std::string> response_media;
        if(r.body) {
            if(!valid_media_type(r.body->media_type)) return "Invalid response media type";
            response_media.insert(r.body->media_type);
        }
        for(const auto& body:r.additional_bodies)
            if(!valid_media_type(body.media_type) || !response_media.insert(body.media_type).second)
                return "Invalid or duplicate response media type";
        std::set<std::string> response_headers;
        for(const auto& header:r.headers) {
            if(!cx::http::detail::is_valid_header_name(header.name)) return "Invalid response header name";
            auto canonical=header.name;
            for(auto& c:canonical) c=cx::http::detail::ascii_lower(c);
            if(!response_headers.insert(std::move(canonical)).second) return "Duplicate response header name";
        }
    }
    return std::nullopt;
}

} // namespace

RequestContext::RequestContext(const cx::http::Request& request, cx::http::RouteParams params,
                               cx::http::Query query, const DependencyRegistry* dependencies, cx::http::Cookies cookies)
    : request_(request), params_(std::move(params)), query_(std::move(query)), cookies_(std::move(cookies)) {
    if(dependencies) scope_.reset(new DependencyScope(dependencies->scope(request_)));
}

std::optional<std::string_view> RequestContext::path_param(std::string_view name) const& noexcept {
    for (const auto& [key, value] : params_) if (key == name) return value;
    return std::nullopt;
}
std::optional<std::string_view> RequestContext::query_param(std::string_view name) const& noexcept {
    return query_.first_value(name);
}
std::optional<std::string_view> RequestContext::header(std::string_view name) const& noexcept {
    return request_.headers.first(name);
}

App::App(cx::http::RouterOptions options) : router_(options) {}

std::expected<void, AppError> App::add(RouteSpec spec, Handler handler) {
    if (!handler) return std::unexpected(AppError{AppErrorCode::empty_handler, "Empty handler", {}});
    try {
        // Registration and documentation share the same template/metadata
        // contract. A path value is always required by the router and OpenAPI.
        (void)openapi_path_parameters(spec);
        for (auto& parameter : spec.parameters) {
            if (parameter.location == ParameterLocation::path)
                parameter.required = true;
        }
    } catch (const std::invalid_argument& error) {
        return std::unexpected(AppError{AppErrorCode::invalid_metadata, error.what(), {}});
    }
    if (auto error = metadata_error(spec))
        return std::unexpected(AppError{AppErrorCode::invalid_metadata, *error, {}});
    for (const auto& route : routes_) {
        if (route.operation_id == spec.operation_id)
            return std::unexpected(AppError{AppErrorCode::duplicate_operation, "Duplicate operation ID", {}});
    }

    auto pattern=router_pattern(spec.path);
    if(!pattern) return std::unexpected(AppError{AppErrorCode::invalid_metadata,"Invalid API route parameter or path",{}});
    auto wrapped = [fn = std::move(handler),dependencies=dependencies_,parameters=spec.parameters,body=spec.request_body](const cx::http::Request& req, cx::http::RouteParams params) {
        const auto mark = req.target.find('?');
        const auto raw = mark == std::string::npos ? std::string_view{} : std::string_view(req.target).substr(mark + 1);
        cx::http::QueryOptions options;
        options.plus_as_space = true;
        auto parsed = cx::http::Query::parse_utf8(raw, options);
        if (!parsed) {
            cx::http::Problem p;
            p.status = 400;
            p.title = "Bad Request";
            p.detail = "Invalid query string";
            p.errors.push_back({"query", "invalid_query", "Query string could not be decoded"});
            auto response = cx::http::build_problem_response(p);
            if (response) return std::move(*response);
            return problem(500, "Internal Server Error");
        }
        try {
            cx::http::Cookies cookies;
            for(const auto value:req.headers.all("Cookie")) {
                if(!cookies.parse(value)) return problem(400,"Bad Request","Invalid Cookie header");
            }
            auto context=std::make_shared<RequestContext>(req,std::move(params),std::move(*parsed),dependencies.get(),std::move(cookies));
            cx::http::Problem missing;
            missing.status=422; missing.title="Unprocessable Content";
            for(const auto& parameter:parameters) {
                if(!parameter.required) continue;
                std::optional<std::string_view> value;
                switch(parameter.location) {
                case ParameterLocation::path: value=context->path_param(parameter.name); break;
                case ParameterLocation::query: value=context->query_param(parameter.name); break;
                case ParameterLocation::header: value=context->header(parameter.name); break;
                case ParameterLocation::cookie: value=context->cookie(parameter.name); break;
                }
                if(!value) {
                    const char* location="parameter";
                    switch(parameter.location) {
                    case ParameterLocation::path: location="path"; break;
                    case ParameterLocation::query: location="query"; break;
                    case ParameterLocation::header: location="header"; break;
                    case ParameterLocation::cookie: location="cookie"; break;
                    }
                    const bool bare_query=parameter.location==ParameterLocation::query &&
                        context->query().find_first(parameter.name)!=nullptr;
                    missing.errors.push_back({std::string(location)+"."+parameter.name,
                        bare_query?"missing_value":"missing",
                        bare_query?"Parameter requires a value":"Required parameter is missing"});
                }
            }
            if(body && body->required && req.body.empty()) missing.errors.push_back({"body","missing","Request body is required"});
            if(!missing.errors.empty()) {
                auto response=cx::http::build_problem_response(missing);
                if(response) return std::move(*response);
                return problem(400,"Bad Request","Required parameters are missing");
            }
            auto response=fn(*context);
            try {
                if(response.completion && !response.completion.retain(context)) {
                    static_cast<void>(response.completion.cancel());
                    return problem(500,"Internal Server Error");
                }
                if(response.websocket && response.websocket->handler) {
                    auto upgrade=std::make_shared<http::WebSocketUpgrade>(*response.websocket);
                    auto handler=std::move(upgrade->handler);
                    upgrade->handler=[context,handler=std::move(handler)](http::WebSocketSession& session) {
                        return handler(session);
                    };
                    response.websocket=std::move(upgrade);
                }
                if(response.stream && response.stream->producer) {
                    auto producer=std::move(response.stream->producer);
                    response.stream->producer=[context=std::move(context),producer=std::move(producer)]() mutable {
                        return producer();
                    };
                }
            } catch(...) {
                static_cast<void>(response.completion.cancel());
                throw;
            }
            return response;
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return problem(500, "Internal Server Error");
        }
    };
    // Allocate metadata storage before modifying the router. RouteSpec moves are noexcept.
    routes_.reserve(routes_.size() + 1);
    auto added = router_.add(spec.method, *pattern, std::move(wrapped));
    if (!added) return std::unexpected(AppError{AppErrorCode::route, added.error().detail, added.error()});
    routes_.push_back(std::move(spec));
    return {};
}

cx::http::Response App::dispatch(const cx::http::Request& request) const {
    return handler()(request);
}

cx::http::Handler App::handler() const& {
    auto chain=pipeline_.handler([this](const cx::http::Request& request) { return router_.dispatch(request); });
    if(!chain) return [](const cx::http::Request&) { return problem(500,"Internal Server Error"); };
    return [call=std::move(*chain)](const cx::http::Request& request) {
        try { return call(request); }
        catch(const HttpError& error) { return http_error_response(error); }
        catch(...) { return problem(500,"Internal Server Error"); }
    };
}

} // namespace cx::api
