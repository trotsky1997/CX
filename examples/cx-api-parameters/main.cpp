// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api/parameters.hpp>
#include <cx/http/model.hpp>
#include <cx/model.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

struct ItemView {
    std::uint64_t id{};
    std::optional<std::string> search;
    bool detailed = false;
    double scale = 1;
    std::string locale = "en", theme = "light";
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&ItemView::id>("id"),
            cx::model::field<&ItemView::search>("search"),
            cx::model::field<&ItemView::detailed>("detailed"),
            cx::model::field<&ItemView::scale>("scale"),
            cx::model::field<&ItemView::locale>("locale"),
            cx::model::field<&ItemView::theme>("theme"));
    }
};

int main(int argc, char** argv) {
    using namespace cx::api;
    App app;
    RouteSpec spec;
    spec.path = "/items/{item_id}";
    spec.operation_id = "describeItem";
    spec.summary = "Bind typed path, query, header and cookie parameters";
    spec.responses.push_back({200, "Item view",
        BodySpec{"application/json", cx::model::schema<ItemView>(), true}});
    auto added = add_parameters(app, std::move(spec),
        std::tuple{
            path<std::uint64_t>("item_id", "Item identifier"),
            query<std::optional<std::string>>("q", "Search text"),
            query<std::optional<bool>>("detailed", "Include detailed output"),
            query<std::optional<double>>("scale", "Finite decimal scale"),
            header<std::optional<std::string>>("X-Locale", "Preferred display locale"),
            cookie<std::optional<std::string>>("theme", "Preferred display theme")},
        [](const RequestContext&, std::uint64_t id, std::optional<std::string> search,
            std::optional<bool> detailed, std::optional<double> scale,
            std::optional<std::string> locale, std::optional<std::string> theme) {
            ItemView result{id, std::move(search), detailed.value_or(false), scale.value_or(1),
                locale.value_or("en"), theme.value_or("light")};
            auto response = cx::http::json_response(result);
            if (response) return std::move(*response);
            cx::http::Response fallback; fallback.status = 500; fallback.reason = "Internal Server Error";
            return fallback;
        });
    if (!added) { std::cerr << added.error().detail << '\n'; return 2; }
    const OpenApiInfo info{"CX typed parameters", "1.0", "Scalar request binding and generated parameter schemas"};
    if (!expose_openapi(app, info)) return 2;
    if (!mount_docs(app, info, true)) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    auto request = parse_runner_arguments(arguments);
    if (!request) { std::cerr << request.error().detail << '\n'; return 2; }
    auto result = run(app, *request, {}, {}, info);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
