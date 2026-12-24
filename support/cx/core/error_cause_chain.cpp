// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_cause_chain.hpp>

#include <algorithm>

namespace cx {

ErrorCauseChain::ErrorCauseChain(const ErrorReport &report)
    : ErrorCauseChain(report, report.limits().max_depth) {}

ErrorCauseChain::ErrorCauseChain(const ErrorReport &report, std::size_t max_depth) {
    const auto depth = std::min(max_depth, report.limits().max_depth);
    truncated_ = report.cause_chain_truncated();
    if (depth == 0) {
        truncated_ = true;
        return;
    }

    ErrorCause root(report.context(), std::string(report.message()),
                    std::string(report.source_operation()));
    root.context_truncated = root.context_truncated || report.context_truncated();
    causes_.push_back(std::move(root));

    for (const auto &cause : report.causes()) {
        if (causes_.size() == depth) {
            truncated_ = true;
            break;
        }
        causes_.push_back(cause);
    }
}

} // namespace cx
