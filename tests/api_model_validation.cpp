// SPDX-License-Identifier: Apache-2.0
#include <cx/api/model_validation.hpp>

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

namespace {

struct Range {
    int start{};
    int end{};
    int limit{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Range::start>("start"),
                                 cx::model::field<&Range::end>("end"),
                                 cx::model::field<&Range::limit>("limit"));
    }
};

struct Result {
    int length{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Result::length>("length"));
    }
};

struct ValidateRange {
    void operator()(const Range& input, cx::api::ModelIssues& issues) const {
        if (input.end < input.start)
            issues.push_back({"end", "range_order", "End must be at least start"});
        if (input.limit < input.end)
            issues.push_back({"limit", "limit_exceeded", "Limit must be at least end"});
    }
};

cx::api::RouteSpec route() {
    cx::api::RouteSpec spec;
    spec.method = "POST";
    spec.path = "/range";
    spec.operation_id = "createRange";
    return spec;
}

cx::http::Request request(std::string_view body, std::stop_token cancellation = {}) {
    cx::http::Request req;
    req.method = "POST";
    req.target = "/range";
    req.cancellation = cancellation;
    (void)req.headers.set("Content-Type", "application/json");
    for (char ch : body) req.body.push_back(static_cast<std::byte>(ch));
    return req;
}

std::string body_text(const cx::http::Response& response) {
    std::string text;
    for (auto byte : response.body) text.push_back(static_cast<char>(byte));
    return text;
}

bool is_problem(const cx::http::Response& response, unsigned status) {
    auto type = response.headers.first("content-type");
    return response.status == status && type && *type == "application/problem+json";
}

bool dispatch_validation() {
    cx::api::App app;
    int validations = 0;
    int calls = 0;
    bool saw_cancellation = false;
    std::stop_source stop;
    stop.request_stop();
    auto added = cx::api::add_validated_typed<Range, Result>(app, route(),
        [&](const Range& input, cx::api::ModelIssues& issues) {
            ++validations;
            ValidateRange{}(input, issues);
        },
        [&](const cx::api::RequestContext& context, Range input) {
            ++calls;
            saw_cancellation = context.cancellation().stop_requested();
            return Result{input.end - input.start};
        }, 201);
    if (!added) return false;

    auto invalid = app.dispatch(request(R"({"start":5,"end":3,"limit":1})"));
    auto text = body_text(invalid);
    if (!is_problem(invalid, 422) || validations != 1 || calls != 0 ||
        text.find("end") == std::string::npos || text.find("limit") == std::string::npos ||
        text.find("range_order") == std::string::npos ||
        text.find("limit_exceeded") == std::string::npos) return false;

    auto malformed = app.dispatch(request(R"({"start":"bad","end":3,"limit":8})"));
    if (!is_problem(malformed, 422) || validations != 1 || calls != 0) return false;

    auto valid = app.dispatch(request(R"({"start":2,"end":5,"limit":8})", stop.get_token()));
    if (valid.status != 201 || validations != 2 || calls != 1 || !saw_cancellation) return false;
    auto response_request = request(body_text(valid));
    auto result = cx::http::decode_json<Result>(response_request);
    if (!result || result->length != 3) return false;

    const auto& routes = app.routes();
    if (routes.size() != 1 || !routes.front().request_body ||
        !routes.front().request_body->required) return false;
    bool success_schema = false;
    bool problem_schema = false;
    for (const auto& response : routes.front().responses) {
        if (response.status == 201 && response.body &&
            response.body->media_type == "application/json") success_schema = true;
        if (response.status == 422 && response.body &&
            response.body->media_type == "application/problem+json") problem_schema = true;
    }
    return success_schema && problem_schema;
}

bool validator_failure() {
    cx::api::App app;
    bool called = false;
    auto added = cx::api::add_validated_typed<Range, Result>(app, route(),
        [](const Range&, cx::api::ModelIssues&) { throw std::runtime_error("private detail"); },
        [&](Range) { called = true; return Result{}; });
    if (!added) return false;
    auto response = app.dispatch(request(R"({"start":1,"end":2,"limit":3})"));
    return is_problem(response, 500) && !called &&
           body_text(response).find("private detail") == std::string::npos;
}

bool move_only_handler() {
    cx::api::App app;
    auto added = cx::api::add_validated_typed<Range, Result>(app, route(),
        [state = std::make_unique<int>(1)](const Range&, cx::api::ModelIssues& issues) {
            if (*state == 0) issues.push_back({"", "disabled", "Disabled"});
        },
        [length = std::make_unique<int>(7)](Range) { return Result{*length}; });
    if (!added) return false;
    auto response = app.dispatch(request(R"({"start":1,"end":2,"limit":3})"));
    return response.status == 200 && body_text(response).find("7") != std::string::npos;
}

bool issue_paths() {
    cx::api::ModelIssues issues{{"items[2].end", "range_order", "Invalid range"},
                               {"", "conflict", "Conflicting values"}};
    auto problem = cx::api::model_validation_problem(issues);
    if (!(problem.status == 422 && problem.errors.size() == 2 &&
           problem.errors[0].path == "items[2].end" &&
           problem.errors[0].code == "range_order" && problem.errors[1].path.empty() &&
           problem.errors[1].code == "conflict")) return false;
    issues.clear();
    for (unsigned i = 0; i < 70; ++i)
        issues.push_back({"items[" + std::to_string(i) + "]", "invalid", "Invalid value"});
    const auto bounded = cx::api::model_validation_problem(issues);
    return bounded.errors.size() == 64 && bounded.errors.back().path == "items[63]";
}

} // namespace

int main() {
    return dispatch_validation() && validator_failure() && move_only_handler() && issue_paths() ? 0 : 1;
}
