// SPDX-License-Identifier: Apache-2.0
#include <cx/api/enum_parameters.hpp>

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;

template<class T>
void require(const T& value) {
    if (!static_cast<bool>(value)) std::abort();
}

struct ContextFixture {
    std::shared_ptr<cx::http::Request> request;
    std::unique_ptr<RequestContext> context;
    RequestContext& operator*() const { return *context; }
    RequestContext* operator->() const { return context.get(); }
};

ContextFixture make_context(cx::http::Request request,
    cx::http::RouteParams params = {}) {
    const auto mark = request.target.find('?');
    const auto raw = mark == request.target.npos
        ? std::string_view{}
        : std::string_view(request.target).substr(mark + 1);
    cx::http::QueryOptions options;
    options.plus_as_space = true;
    auto query = cx::http::Query::parse_utf8(raw, options);
    require(query);
    cx::http::Cookies cookies;
    for (const auto field : request.headers.all("Cookie")) require(cookies.parse(field));
    auto owned = std::make_shared<cx::http::Request>(std::move(request));
    auto context = std::make_unique<RequestContext>(
        *owned, std::move(params), std::move(*query), nullptr, std::move(cookies));
    return {std::move(owned), std::move(context)};
}

enum class SortOrder { asc, desc };
enum class IssueState { open, in_progress, closed };
enum class OutputFormat { json, text };

const EnumMapping<SortOrder> sort_mapping = {
    {"asc", SortOrder::asc},
    {"desc", SortOrder::desc},
};

const EnumMapping<IssueState> state_mapping = {
    {"open", IssueState::open},
    {"in-progress", IssueState::in_progress},
    {"closed", IssueState::closed},
};

const EnumMapping<OutputFormat> format_mapping = {
    {"json", OutputFormat::json},
    {"text", OutputFormat::text},
};

void raw_enum_parsing_and_mapping_validation() {
    const auto asc = parse_enum_parameter<SortOrder>("asc", "query", "sort", sort_mapping);
    require(asc && *asc == SortOrder::asc);

    const auto unknown = parse_enum_parameter<SortOrder>("ASC", "query", "sort", sort_mapping);
    require(!unknown && unknown.error().code == "invalid_enum" &&
            unknown.error().location == "query" && unknown.error().name == "sort");

    const auto missing = parse_enum_parameter<SortOrder>({}, "query", "sort", sort_mapping);
    require(!missing && missing.error().code == "missing");

    const auto opt_absent = parse_enum_parameter<std::optional<SortOrder>>(
        {}, "query", "sort", sort_mapping);
    require(opt_absent && !opt_absent->has_value());

    const auto opt_empty = parse_enum_parameter<std::optional<SortOrder>>(
        "", "query", "sort", sort_mapping);
    require(!opt_empty && opt_empty.error().code == "invalid_enum");

    const auto opt_present = parse_enum_parameter<std::optional<SortOrder>>(
        "desc", "query", "sort", sort_mapping);
    require(opt_present && opt_present->has_value() && **opt_present == SortOrder::desc);

    const auto empty_mapping = EnumMapping<SortOrder>::create({});
    require(!empty_mapping && empty_mapping.error().code == "invalid_enum_mapping");

    const auto duplicate_mapping = EnumMapping<SortOrder>::create({
        {"asc", SortOrder::asc},
        {"asc", SortOrder::desc},
    });
    require(!duplicate_mapping && duplicate_mapping.error().code == "duplicate_enum_mapping");

    const EnumMapping<SortOrder> bad_raw_mapping = {
        {"asc", SortOrder::asc},
        {"asc", SortOrder::desc},
    };
    const auto bad_parse = parse_enum_parameter<SortOrder>("asc", "query", "sort", bad_raw_mapping);
    require(!bad_parse && bad_parse.error().code == "duplicate_enum_mapping");
}

void context_extraction_and_optional_required() {
    cx::http::Request request;
    request.target = "/issues/in%2Dprogress?sort=desc&empty=&bare&dup=asc&dup=desc";
    require(request.headers.set("X-Format", "json"));

    auto context = make_context(std::move(request), {{"state", "in%2Dprogress"}});

    const auto state = path_enum_parameter<IssueState>(*context, "state", state_mapping);
    require(state && *state == IssueState::in_progress);

    const auto absent_opt_path = path_enum_parameter<std::optional<IssueState>>(
        *context, "missing_state", state_mapping);
    require(!absent_opt_path && absent_opt_path.error().code == "missing");

    const auto sort = query_enum_parameter<SortOrder>(*context, "sort", sort_mapping);
    require(sort && *sort == SortOrder::desc);

    const auto missing_query_req = query_enum_parameter<SortOrder>(*context, "absent", sort_mapping);
    require(!missing_query_req && missing_query_req.error().code == "missing");

    const auto missing_query_opt = query_enum_parameter<std::optional<SortOrder>>(
        *context, "absent", sort_mapping);
    require(missing_query_opt && !missing_query_opt->has_value());

    const auto empty_query_opt = query_enum_parameter<std::optional<SortOrder>>(
        *context, "empty", sort_mapping);
    require(!empty_query_opt && empty_query_opt.error().code == "invalid_enum");

    const auto bare_query = query_enum_parameter<std::optional<SortOrder>>(
        *context, "bare", sort_mapping);
    require(!bare_query && bare_query.error().code == "missing_value");

    const auto dup_query = query_enum_parameter<SortOrder>(*context, "dup", sort_mapping);
    require(!dup_query && dup_query.error().code == "duplicate");

    const auto fmt = header_enum_parameter<OutputFormat>(*context, "x-format", format_mapping);
    require(fmt && *fmt == OutputFormat::json);

    const auto missing_hdr_opt = header_enum_parameter<std::optional<OutputFormat>>(
        *context, "x-other", format_mapping);
    require(missing_hdr_opt && !missing_hdr_opt->has_value());

    const auto missing_hdr_req = header_enum_parameter<OutputFormat>(
        *context, "x-other", format_mapping);
    require(!missing_hdr_req && missing_hdr_req.error().code == "missing");
}

void descriptors_duplicate_names_and_openapi_schema() {
    cx::http::Request request;
    request.target = "/issues/open?sort=asc&Sort=desc";
    require(request.headers.set("X-Format", "text"));
    auto context = make_context(std::move(request), {{"state", "open"}});

    const auto state_binding = enum_path<IssueState>("state", state_mapping, "Issue state");
    const auto sort_binding = enum_query<SortOrder>("sort", sort_mapping);
    const auto cap_sort_binding = enum_query<std::optional<SortOrder>>("Sort", sort_mapping);
    const auto fmt_binding = enum_header<std::optional<OutputFormat>>("x-format", format_mapping);

    const auto bound = bind_enum_parameters(
        *context, state_binding, sort_binding, cap_sort_binding, fmt_binding);
    require(bound);
    context.reset();
    require(std::get<0>(*bound) == IssueState::open);
    require(std::get<1>(*bound) == SortOrder::asc);
    require(std::get<2>(*bound) == SortOrder::desc);
    require(std::get<3>(*bound) == OutputFormat::text);

    // Duplicate header names fail case-insensitively per header convention.
    cx::http::Request dup_req;
    require(dup_req.headers.set("X-Format", "json"));
    auto dup_ctx = make_context(std::move(dup_req));
    const auto dup_headers = bind_enum_parameters(
        *dup_ctx,
        enum_header<OutputFormat>("X-Format", format_mapping),
        enum_header<std::optional<OutputFormat>>("x-format", format_mapping));
    require(!dup_headers && !dup_headers.error().empty() &&
            dup_headers.error()[0].code == "duplicate" &&
            dup_headers.error()[0].location == "header");

    // Duplicate query names fail case-sensitively; different locations do not collide.
    const auto dup_queries = bind_enum_parameters(
        *dup_ctx,
        enum_query<std::optional<OutputFormat>>("format", format_mapping),
        enum_query<std::optional<OutputFormat>>("format", format_mapping));
    require(!dup_queries && !dup_queries.error().empty() &&
            dup_queries.error()[0].code == "duplicate" &&
            dup_queries.error()[0].location == "query");

    const auto cross_location = bind_enum_parameters(
        *dup_ctx,
        enum_query<std::optional<OutputFormat>>("x-format", format_mapping),
        enum_header<OutputFormat>("X-Format", format_mapping));
    require(cross_location);

    // OpenAPI ParameterSpec and enum schema checks.
    const auto opt_path_spec = enum_path<std::optional<IssueState>>("state", state_mapping).spec();
    require(opt_path_spec && opt_path_spec->required);
    require(opt_path_spec->location == ParameterLocation::path);
    require(opt_path_spec->schema.at("type").as<std::string>() == "string");
    require(opt_path_spec->schema.at("enum").at(0).as<std::string>() == "open");
    require(opt_path_spec->schema.at("enum").at(1).as<std::string>() == "in-progress");
    require(opt_path_spec->schema.at("enum").at(2).as<std::string>() == "closed");

    const auto opt_query_spec = enum_query<std::optional<SortOrder>>("sort", sort_mapping).spec();
    require(opt_query_spec && !opt_query_spec->required);
    require(opt_query_spec->location == ParameterLocation::query);

    const auto spec_list = collect_enum_parameter_specs(
        enum_header<OutputFormat>("X-Format", format_mapping),
        enum_header<std::optional<OutputFormat>>("x-format", format_mapping));
    require(!spec_list && !spec_list.error().empty() &&
            spec_list.error()[0].code == "duplicate");
}

} // namespace

int main() {
    raw_enum_parsing_and_mapping_validation();
    context_extraction_and_optional_required();
    descriptors_duplicate_names_and_openapi_schema();
    return 0;
}
