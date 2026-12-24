// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form_model.hpp>
#include <cx/http/model.hpp>

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Profile {
    struct Address {
        std::string city;

        static constexpr auto cx_fields() {
            return cx::model::fields(cx::model::field<&Address::city>("city"));
        }
    };

    std::string name;
    Address address;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&Profile::name>("name"),
            cx::model::field<&Profile::address>("address"));
    }
};

using Check = bool (*)();

bool expect(bool condition) {
    return condition;
}

std::string body_text(const std::vector<std::byte>& body) {
    std::string result;
    result.reserve(body.size());
    for (const auto byte : body) {
        result.push_back(static_cast<char>(byte));
    }
    return result;
}

cx::http::Request json_request(std::string_view body,
                               std::string_view content_type = "application/json") {
    cx::http::Request request;
    (void)request.headers.set("Content-Type", std::string(content_type));
    request.body.reserve(body.size());
    for (const char ch : body) {
        request.body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    return request;
}

bool json_round_trip() {
    const auto request = json_request(
        R"({"name":"Mina","address":{"city":"Singapore"}})");
    auto decoded = cx::http::decode_json<Profile>(request);
    if (!decoded || decoded->name != "Mina" || decoded->address.city != "Singapore") {
        return false;
    }

    auto response = cx::http::json_response(*decoded, 201);
    if (!response || response->status != 201 || response->reason != "Created") {
        return false;
    }
    const auto content_type = response->headers.first("content-type");
    const auto content_length = response->headers.first("content-length");
    if (!content_type || *content_type != "application/json; charset=utf-8" ||
        !content_length || *content_length != std::to_string(response->body.size())) {
        return false;
    }

    auto again = cx::http::decode_json<Profile>(json_request(body_text(response->body)));
    return again && again->name == decoded->name &&
           again->address.city == decoded->address.city;
}

bool json_validation_keeps_field_paths() {
    // Both nested fields have the wrong type, so the bridge must retain both
    // model errors and their full descriptor paths.
    const auto request = json_request(R"({"name":7,"address":{"city":false}})");
    auto decoded = cx::http::decode_json<Profile>(request);
    if (decoded || decoded.error().kind() != cx::http::JsonErrorCode::validation ||
        decoded.error().operation_id() != cx::http::JsonOperation::validate_json) {
        return false;
    }
    const auto* error = decoded.error().validation_error();
    if (error == nullptr || error->issues.size() < 2) {
        return false;
    }
    bool found_name = false;
    bool found_city = false;
    for (const auto& issue : error->issues) {
        found_name = found_name || issue.path == "name";
        found_city = found_city || issue.path == "address.city";
    }
    return found_name && found_city;
}

bool json_limits_and_media_type() {
    auto request = json_request(R"({"name":"Mina","address":{"city":"Singapore"}})",
                                " Application/JSON ; charset=utf-8 ");
    auto parsed = cx::http::decode_json<Profile>(request);
    if (!parsed || parsed->name != "Mina") {
        return false;
    }

    cx::http::JsonOptions small;
    small.max_bytes = 4;
    auto too_large = cx::http::decode_json<Profile>(request, small);
    if (too_large || too_large.error().kind() != cx::http::JsonErrorCode::size_limit ||
        too_large.error().operation_id() != cx::http::JsonOperation::check_size ||
        too_large.error().size_error() == nullptr ||
        too_large.error().size_error()->actual_bytes != request.body.size() ||
        too_large.error().size_error()->max_bytes != 4) {
        return false;
    }

    auto wrong_type = cx::http::decode_json<Profile>(json_request("{}", "text/plain"));
    if (wrong_type || wrong_type.error().kind() != cx::http::JsonErrorCode::media_type ||
        wrong_type.error().operation_id() != cx::http::JsonOperation::check_content_type) {
        return false;
    }

    cx::http::JsonOptions response_limit;
    response_limit.max_bytes = 2;
    auto oversized_response = cx::http::json_response(Profile{}, 200, response_limit);
    return !oversized_response &&
           oversized_response.error().kind() == cx::http::JsonErrorCode::size_limit &&
           oversized_response.error().operation_id() == cx::http::JsonOperation::check_size;
}

bool form_round_trip_and_validation_paths() {
    auto decoded = cx::http::parse_form_model<Profile>(
        "name=Mina&address.city=Singapore");
    if (!decoded || decoded->name != "Mina" || decoded->address.city != "Singapore") {
        return false;
    }

    // Missing fields produce separate validation diagnostics at their model paths.
    auto invalid = cx::http::parse_form_model<Profile>("");
    if (invalid || invalid.error().kind() != cx::http::FormModelErrorCode::validation ||
        invalid.error().operation_id() != cx::http::FormModelOperation::validate_json) {
        return false;
    }
    const auto* error = invalid.error().validation_error();
    if (error == nullptr || error->issues.size() < 2) {
        return false;
    }
    bool found_name = false;
    bool found_address = false;
    for (const auto& issue : error->issues) {
        found_name = found_name || issue.path == "name";
        found_address = found_address || issue.path == "address";
    }
    return found_name && found_address;
}

bool form_body_content_type_and_limits() {
    cx::http::Request request;
    (void)request.headers.set("Content-Type", "application/x-www-form-urlencoded");
    constexpr std::string_view payload = "name=Mina&address.city=Singapore";
    for (const char ch : payload) {
        request.body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    auto decoded = cx::http::decode_form_model<Profile>(request);
    if (!decoded || decoded->address.city != "Singapore") {
        return false;
    }

    auto wrong_type = cx::http::decode_form_model<Profile>(request, "text/plain");
    if (wrong_type || wrong_type.error().kind() != cx::http::FormModelErrorCode::media_type) {
        return false;
    }

    cx::http::FormModelOptions tiny;
    tiny.max_json_bytes = 8;
    auto limited = cx::http::decode_form_model<Profile>(request, tiny);
    return !limited && limited.error().kind() == cx::http::FormModelErrorCode::size_limit &&
           limited.error().operation_id() == cx::http::FormModelOperation::build_json;
}

} // namespace

int main() {
    const Check checks[] = {
        &json_round_trip,
        &json_validation_keeps_field_paths,
        &json_limits_and_media_type,
        &form_round_trip_and_validation_paths,
        &form_body_content_type_and_limits,
    };
    for (const auto check : checks) {
        if (!check()) {
            return 1;
        }
    }
    return 0;
}
