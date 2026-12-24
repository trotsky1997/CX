// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed_response_negotiation.hpp>

namespace cx::api {

std::expected<void, AppError> add_typed_negotiated_response(
    App& app, RouteSpec route, std::vector<TypedResponseRepresentation> representations,
    unsigned status, std::string description, cx::http::NegotiationOptions options) {
    std::vector<NegotiatedResponseRepresentation> handlers;
    handlers.reserve(representations.size());
    for (auto& representation : representations) {
        if (!representation.produce)
            return std::unexpected(AppError{AppErrorCode::empty_handler,
                                            "Empty typed response producer", {}});
        Handler handler = [produce = std::move(representation.produce), status](
                              const RequestContext& context) {
            return produce(context, status);
        };
        handlers.push_back({std::move(representation.body), std::move(handler)});
    }
    return add_negotiated_response(app, std::move(route), std::move(handlers),
                                   status, std::move(description), options);
}

} // namespace cx::api
