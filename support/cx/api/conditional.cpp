// SPDX-License-Identifier: Apache-2.0
#include <cx/api/conditional.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {

void set_etag(cx::http::Response& response, const std::string& value) {
    if(!response.headers.set("ETag", value)) throw std::runtime_error("Cannot set response ETag");
}

void describe_conditional(RouteSpec& spec) {
    for (auto& parameter : conditional_parameters()) {
        const auto exists = std::any_of(spec.parameters.begin(), spec.parameters.end(),
            [&](const auto& p) {
                if (p.location != ParameterLocation::header || p.name.size() != parameter.name.size())
                    return false;
                return std::equal(p.name.begin(), p.name.end(), parameter.name.begin(),
                    [](char a, char b) {
                        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + ('a' - 'A'));
                        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + ('a' - 'A'));
                        return a == b;
                    });
            });
        if (!exists) spec.parameters.push_back(std::move(parameter));
    }
    const auto describe_response = [&](unsigned status, const char* description, bool etag) {
        auto it = std::find_if(spec.responses.begin(), spec.responses.end(),
            [status](const auto& r) { return r.status == status; });
        if (it == spec.responses.end()) {
            ResponseSpec response;
            response.status = status;
            response.description = description;
            spec.responses.push_back(std::move(response));
            it = std::prev(spec.responses.end());
        }
        if (etag && std::none_of(it->headers.begin(), it->headers.end(),
                                 [](const auto& h) { return h.name == "ETag"; }))
            it->headers.push_back(etag_response_header());
    };
    describe_response(304, "Not Modified", true);
    describe_response(412, "Precondition Failed", true);
    describe_response(400, "Invalid conditional request header", false);
    for (auto& response : spec.responses) {
        if (response.status >= 200 && response.status < 300 &&
            std::none_of(response.headers.begin(), response.headers.end(),
                         [](const auto& h) { return h.name == "ETag"; }))
            response.headers.push_back(etag_response_header());
    }
}

} // namespace

std::string entity_tag_value(const cx::http::EntityTag& tag) {
    std::string value = tag.weak ? "W/\"" : "\"";
    value += tag.opaque;
    value += '"';
    auto parsed = cx::http::parse_entity_tag(value);
    if (!parsed || parsed.value->weak != tag.weak || parsed.value->opaque != tag.opaque)
        throw std::invalid_argument("Invalid entity tag");
    return value;
}

std::vector<ParameterSpec> conditional_parameters() {
    ParameterSpec match;
    match.name = "If-Match";
    match.location = ParameterLocation::header;
    match.description = "Require a strong match with the current entity tag.";
    ParameterSpec none;
    none.name = "If-None-Match";
    none.location = ParameterLocation::header;
    none.description = "Proceed only when no entity tag weakly matches.";
    return {std::move(match), std::move(none)};
}

ResponseHeaderSpec etag_response_header() {
    ResponseHeaderSpec header;
    header.name = "ETag";
    header.required = true;
    header.description = "Application-supplied entity tag for the selected representation.";
    return header;
}

Handler conditional(EntityTagProvider provider, Handler handler) {
    if (!provider || !handler) throw std::invalid_argument("Conditional route requires a provider and handler");
    return [provider = std::move(provider), handler = std::move(handler)](const RequestContext& context) {
        const auto tag = provider(context);
        const auto value = entity_tag_value(tag);
        const auto status = cx::http::evaluate_conditions(context.request().method,
            context.header("If-Match"), context.header("If-None-Match"), tag);
        if (status != cx::http::ConditionalStatus::proceed) {
            cx::http::Response response{};
            switch (status) {
            case cx::http::ConditionalStatus::not_modified: response.status = 304; response.reason = "Not Modified"; break;
            case cx::http::ConditionalStatus::precondition_failed: response.status = 412; response.reason = "Precondition Failed"; break;
            case cx::http::ConditionalStatus::invalid_condition: response.status = 400; response.reason = "Bad Request"; break;
            case cx::http::ConditionalStatus::proceed: break;
            }
            if (status != cx::http::ConditionalStatus::invalid_condition) set_etag(response, value);
            return response;
        }
        auto response = handler(context);
        // A successful mutation may have produced a new version. Preserve an
        // explicitly supplied response ETag in that case.
        const bool has_etag = response.headers.first("ETag").has_value();
        if (!has_etag && response.status >= 200 && response.status < 300)
            set_etag(response, value);
        return response;
    };
}

Handler conditional(cx::http::EntityTag tag, Handler handler) {
    return conditional([tag = std::move(tag)](const RequestContext&) { return tag; },
                       std::move(handler));
}

std::expected<void, AppError> add_conditional_route(
    App& app, RouteSpec spec, EntityTagProvider provider, Handler handler) {
    if (!provider || !handler)
        return std::unexpected(AppError{AppErrorCode::empty_handler,
            "Conditional route requires a provider and handler", {}});
    describe_conditional(spec);
    return app.add(std::move(spec), conditional(std::move(provider), std::move(handler)));
}

std::expected<void, AppError> add_conditional_route(
    App& app, RouteSpec spec, cx::http::EntityTag tag, Handler handler) {
    return add_conditional_route(app, std::move(spec),
        [tag = std::move(tag)](const RequestContext&) { return tag; }, std::move(handler));
}

} // namespace cx::api
