// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_local_value_paging.hpp"
#include <stdexcept>
#include <utility>

namespace cx::editor {

Json dap_local_variable_json(const DapLocalVariable& child) {
    const auto& v = child.variable;
    Json item = {{"name", v.name}, {"value", v.value},
                 {"variablesReference", v.variables_reference}};
    if (!v.type.empty()) item["type"] = v.type;
    // DAP VariablePresentationHint is an optional object. A present
    // optional with null or another non-object value is not a valid hint.
    if (child.presentation_hint && child.presentation_hint->is_object())
        item["presentationHint"] = *child.presentation_hint;
    if (child.named_count) item["namedVariables"] = child.named_count;
    if (child.indexed_count) item["indexedVariables"] = child.indexed_count;
    return item;
}

DapLocalValuePaging::DapLocalValuePaging(std::vector<DapLocalVariable> children)
    : children_(std::move(children)) {}

Json DapLocalValuePaging::variables(const string& filter, std::int64_t start,
                                    std::int64_t count) const {
    if (filter != "" && filter != "named" && filter != "indexed")
        throw std::invalid_argument("Invalid DAP variables filter");
    if (start < 0 || count < 0)
        throw std::invalid_argument("Negative DAP pagination");

    Json items = Json::array();
    auto skip = static_cast<std::uint64_t>(start);
    const auto limit = static_cast<std::uint64_t>(count);
    std::uint64_t emitted = 0;
    for (const auto& child : children_) {
        if ((filter == "named" && child.kind != DapChildKind::named) ||
            (filter == "indexed" && child.kind != DapChildKind::indexed))
            continue;
        if (skip != 0) {
            --skip;
            continue;
        }
        if (limit != 0 && emitted == limit) break;

        items.push_back(dap_local_variable_json(child));
        ++emitted;
    }
    return Json{{"variables", std::move(items)}};
}

} // namespace cx::editor
