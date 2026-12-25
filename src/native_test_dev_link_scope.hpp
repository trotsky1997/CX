// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>

namespace cx {
// Native execution schedules and links through Node::deps. On its private
// execution-plan copy, expose the selected test roots' resolved development
// dependencies as real prerequisites/operands. The original resolution Plan
// retains dependency roles for lock, imported/CPS flags and public metadata.
inline void native_test_dev_link_scope(Plan& execution) {
    for (const auto& id : execution.roots) {
        auto& node = execution.nodes.at(id);
        if (node.is_host || !node.cfg.contains("native") ||
            node.cfg.at("native").value("kind", "") != "test")
            continue;
        for (const auto& dep : node.dev_deps)
            if (std::find(node.deps.begin(), node.deps.end(), dep) == node.deps.end())
                node.deps.push_back(dep);
        node.dev_deps.clear();
    }
}
} // namespace cx
