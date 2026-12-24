// SPDX-License-Identifier: Apache-2.0
#include <cx/api/form.hpp>

#include <cassert>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct FormInput {
    std::string name;
    std::vector<std::string> tag;
    std::optional<std::string> note;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&FormInput::name>("name"),
            cx::model::field<&FormInput::tag>("tag"),
            cx::model::field<&FormInput::note>("note"));
    }
};

struct FormOutput {
    std::string name;
    std::size_t tags{};
    bool has_note{};
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&FormOutput::name>("name"),
            cx::model::field<&FormOutput::tags>("tags"),
            cx::model::field<&FormOutput::has_note>("has_note"));
    }
};

std::string body_text(const cx::http::Response& response) {
    std::string result;
    result.reserve(response.body.size());
    for (const auto byte : response.body) result.push_back(static_cast<char>(byte));
    return result;
}

cx::http::Request request(std::string_view body, std::string_view content_type) {
    cx::http::Request result;
    result.method = "POST";
    result.target = "/forms";
    (void)result.headers.set("Content-Type", std::string(content_type));
    result.body.reserve(body.size());
    for (const unsigned char byte : body) result.body.push_back(static_cast<std::byte>(byte));
    return result;
}

cx::api::App make_app() {
    cx::api::App app;
    cx::api::RouteSpec spec;
    spec.method = "POST";
    spec.path = "/forms";
    spec.operation_id = "createForm";
    spec.summary = "Accept a URL-encoded form";
    auto added = cx::api::add_form<FormInput, FormOutput>(app, std::move(spec),
        [](FormInput input) {
            return FormOutput{std::move(input.name), input.tag.size(), input.note.has_value()};
        });
    assert(added);
    return app;
}

bool successful_repeated_fields() {
    auto app = make_app();
    auto response = app.dispatch(request("name=Mina&tag=red&tag=blue", "application/x-www-form-urlencoded"));
    if (response.status != 200 || body_text(response).find("\"tags\":2") == std::string::npos ||
        body_text(response).find("\"has_note\":false") == std::string::npos) return false;
    auto with_optional = app.dispatch(request("name=Mina&tag=green&note=hello+world",
        "application/x-www-form-urlencoded; charset=utf-8"));
    return with_optional.status == 200 && body_text(with_optional).find("\"has_note\":true") != std::string::npos;
}

bool input_problems() {
    auto app = make_app();
    auto wrong_media = app.dispatch(request("name=Mina", "text/plain"));
    if (wrong_media.status != 415 ||
        wrong_media.headers.first("content-type") != std::optional<std::string_view>("application/problem+json") ||
        body_text(wrong_media).find("cx.http.form_model.media_type_error") == std::string::npos) return false;
    auto invalid = app.dispatch(request("tag=red", "application/x-www-form-urlencoded"));
    return invalid.status == 422 &&
        invalid.headers.first("content-type") == std::optional<std::string_view>("application/problem+json") &&
        body_text(invalid).find("name") != std::string::npos;
}

bool openapi_form_schema() {
    auto app = make_app();
    assert(app.routes().size() == 1);
    const auto& route = app.routes().front();
    if (!route.request_body || route.request_body->media_type != "application/x-www-form-urlencoded") return false;
    const auto success = std::find_if(route.responses.begin(), route.responses.end(),
        [](const auto& item) { return item.status == 200; });
    return success != route.responses.end() && success->body && success->body->media_type == "application/json";
}

} // namespace

int main() {
    return successful_repeated_fields() && input_problems() && openapi_form_schema() ? 0 : 1;
}
