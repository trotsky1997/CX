// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_value_views.hpp"
#include <stdexcept>
#include <string>

using namespace cx;
using namespace cx::editor;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Error, class F> void require_error(F action) {
    try { action(); }
    catch (const Error&) { return; }
    throw std::runtime_error("Expected exception was not raised");
}
void nested_values() {
    DapValueViews views;
    views.begin_stop();
    Json input = Json::parse(R"({"items":[{"name":"Ada"},42],"ready":true})");
    auto snapshot = DapLocalValue::from_json(input);
    input["items"] = nullptr;
    DapLocalValue::Fields locals;
    locals.emplace_back("model", std::move(snapshot));
    locals.emplace_back("outcome", DapLocalValue::result(false, DapLocalValue::text("failed")));
    locals.emplace_back("missing", DapLocalValue::unavailable("no snapshot"));
    locals.emplace_back("elided", DapLocalValue::optimized());
    auto root = views.add_frame(7, std::move(locals));
    auto page = views.variables(root, "named", 0, 2).at("variables");
    require(page.size() == 2, "root page size");
    auto model = page.at(0).at("variablesReference").get<std::int64_t>();
    auto result = page.at(1).at("variablesReference").get<std::int64_t>();
    require(model > 0 && result > 0 && model != result, "distinct references");
    auto fields = views.variables(model).at("variables");
    std::int64_t items = 0;
    for (const auto& field : fields)
        if (field.at("name") == "items") items = field.at("variablesReference").get<std::int64_t>();
    require(items > 0, "nested array reference");
    auto second = views.variables(items, "indexed", 1, 1).at("variables");
    require(second.size() == 1 && second.at(0).at("name") == "1", "indexed page");
    require(second.at(0).at("value") == "42", "scalar snapshot");
    auto first = views.variables(items, "indexed", 0, 1).at("variables").at(0);
    auto child = first.at("variablesReference").get<std::int64_t>();
    auto name = views.variables(child).at("variables").at(0);
    require(name.at("name") == "name" && name.at("value") == "\"Ada\"", "nested text snapshot");
    require(views.variables(items, "named").at("variables").empty(), "filter excludes indices");
    require(views.variables(items, "indexed", 99).at("variables").empty(), "page past end");
    require(views.variables(root).at("variables").at(0).at("variablesReference") == model, "stable reference");
    auto error = views.variables(result).at("variables").at(0);
    require(error.at("name") == "error" && error.at("value") == "\"failed\"", "result payload");
    auto tail = views.variables(root, "named", 2).at("variables");
    require(tail.at(0).at("value") == "<unavailable: no snapshot>", "unavailable value");
    require(tail.at(1).at("value") == "<optimized out>", "optimized value");
    require(tail.at(0).at("presentationHint").at("attributes").at(0)=="readOnly", "unavailable value hint");
    require(tail.at(1).at("presentationHint").at("attributes").at(0)=="readOnly", "optimized value hint");
    require_error<std::invalid_argument>([&] { views.variables(root, "bad"); });
    require_error<std::invalid_argument>([&] { views.variables(root, {}, -1); });
    require_error<std::invalid_argument>([&] { views.variables(root, {}, 0, -1); });
}
void stale_frames() {
    DapValueViews views;
    require_error<DapValueReferenceError>([&] { views.add_frame(1, {}); });
    views.begin_stop();
    DapLocalValue::Fields locals;
    locals.emplace_back("nested", DapLocalValue::array({DapLocalValue::scalar("5", "int")}));
    auto root = views.add_frame(1, std::move(locals));
    auto nested = views.variables(root).at("variables").at(0).at("variablesReference").get<std::int64_t>();
    require(views.frame_reference(1) == root, "frame lookup");
    require_error<std::invalid_argument>([&] { views.add_frame(1, {}); });
    views.clear();
    require_error<DapValueReferenceError>([&] { views.variables(root); });
    require_error<DapValueReferenceError>([&] { views.variables(nested); });
    views.begin_stop();
    auto next = views.add_frame(1, {});
    require(next != root && next != nested, "references not recycled");
    require_error<DapValueReferenceError>([&] { views.variables(root); });
    views.begin_stop();
    require_error<DapValueReferenceError>([&] { views.frame_reference(1); });
    require_error<DapValueReferenceError>([&] { views.variables(next); });
}
}

// Standalone test executable.
int main() {
    nested_values();
    stale_frames();
    return 0;
}
