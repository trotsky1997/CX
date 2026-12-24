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
void lookup_locals() {
    DapValueViews views;
    views.begin_stop();
    DapLocalValue::Fields locals;
    locals.emplace_back("count", DapLocalValue::scalar("42", "int"));
    locals.emplace_back("model", DapLocalValue::object({
        {"count", DapLocalValue::scalar("7", "int")}
    }));
    locals.emplace_back("duplicate", DapLocalValue::scalar("1", "int"));
    locals.emplace_back("duplicate", DapLocalValue::scalar("2", "int"));
    locals.emplace_back("unavailable", DapLocalValue::unavailable("no snapshot"));
    const auto root = views.add_frame(1, std::move(locals));
    const auto other = views.add_frame(2, {{"count", DapLocalValue::scalar("99", "int")}});

    const auto scalar = views.lookup_local(root, "count");
    require(scalar.has_value(), "scalar found");
    require(scalar->at("name") == "count" && scalar->at("value") == "42", "scalar contents");
    require(scalar->at("variablesReference") == 0, "scalar has no handle");
    require(*scalar == views.variables(root).at("variables").at(0), "scalar matches DAP description");
    require(views.lookup_local(other, "count")->at("value") == "99", "frame isolation");

    const auto model = views.lookup_local(root, "model");
    require(model.has_value(), "compound found");
    const auto child_ref = model->at("variablesReference").get<DapValueViews::Reference>();
    require(child_ref > 0, "compound has a DAP handle");
    require(*model == views.variables(root).at("variables").at(1), "compound matches DAP description");
    require(views.variables(child_ref).at("variables").at(0).at("value") == "7", "compound expands");
    require(views.lookup_local(root, "model")->at("variablesReference") == child_ref, "stable handle");

    require(!views.lookup_local(root, "duplicate"), "duplicate name is ambiguous");
    require(!views.lookup_local(root, "missing"), "missing name");
    require(!views.lookup_local(root, "Count"), "case-sensitive name");
    require(!views.lookup_local(root, "model.count"), "no path traversal");
    const auto unavailable = views.lookup_local(root, "unavailable");
    require(unavailable.has_value(), "unavailable value found");
    require(*unavailable == views.variables(root).at("variables").at(4), "unavailable description preserved");

    require_error<DapValueReferenceError>([&] { views.lookup_local(child_ref, "count"); });
    require_error<DapValueReferenceError>([&] { views.lookup_local(0, "count"); });
    views.clear();
    require_error<DapValueReferenceError>([&] { views.lookup_local(root, "count"); });
    require_error<DapValueReferenceError>([&] { views.lookup_local(child_ref, "count"); });
    views.begin_stop();
    const auto next = views.add_frame(1, {{"count", DapLocalValue::scalar("3", "int")}});
    require(next != root, "new stop has a fresh reference");
    require_error<DapValueReferenceError>([&] { views.lookup_local(root, "count"); });
    require(views.lookup_local(next, "count")->at("value") == "3", "new stop lookup");
    views.begin_stop();
    require_error<DapValueReferenceError>([&] { views.lookup_local(next, "count"); });
}
}

// Standalone test executable.
int main() {
    lookup_locals();
    return 0;
}
