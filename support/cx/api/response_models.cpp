// SPDX-License-Identifier: Apache-2.0
#include <cx/api/response_models.hpp>

#include <algorithm>
#include <utility>

namespace cx::api {

void declare_response_model(RouteSpec& route, unsigned status,
                            std::string description, BodySpec body) {
    auto response = std::find_if(route.responses.begin(), route.responses.end(),
        [status](const ResponseSpec& item) { return item.status == status; });
    if (response == route.responses.end()) {
        route.responses.push_back(ResponseSpec{status, std::move(description), std::move(body)});
        return;
    }

    response->description = std::move(description);
    if (response->body && response->body->media_type == body.media_type) {
        response->body = std::move(body);
        return;
    }
    auto representation = std::find_if(response->additional_bodies.begin(),
        response->additional_bodies.end(),
        [&body](const BodySpec& item) { return item.media_type == body.media_type; });
    if (representation != response->additional_bodies.end()) {
        *representation = std::move(body);
    } else if (!response->body) {
        response->body = std::move(body);
    } else {
        response->additional_bodies.push_back(std::move(body));
    }
}

} // namespace cx::api
