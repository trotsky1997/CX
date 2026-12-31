// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_values.hpp"
#include "document.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace cx::editor {

// Classification is supplied by the owner of the local snapshot.
enum class DapChildKind { named, indexed };

struct DapLocalVariable {
    debug::Variable variable;
    DapChildKind kind = DapChildKind::named;
    std::optional<Json> presentation_hint;
    std::size_t named_count = 0;
    std::size_t indexed_count = 0;
};

Json dap_local_variable_json(const DapLocalVariable& child);

// An owned view of one container's already presented local children.
// The session owns reference assignment and routes requests to this view.
class DapLocalValuePaging {
public:
    explicit DapLocalValuePaging(std::vector<DapLocalVariable> children);

    // Empty filter selects both kinds. Count zero selects the remaining
    // children. Filtering precedes pagination. Invalid arguments throw
    // std::invalid_argument. Input order is preserved.
    Json variables(const string& filter = {}, std::int64_t start = 0,
                   std::int64_t count = 0) const;

private:
    std::vector<DapLocalVariable> children_;
};

} // namespace cx::editor
