// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_cause_chain.hpp>

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx;

    const ErrorCauseChain empty;
    assert(empty.empty());
    assert(empty.begin() == empty.end());
    assert(!empty.truncated());

    ErrorReport report(Error::overflow(CoreOperation::try_add), "addition failed", "calculate");
    assert(report.push_context({ContextKey::item_index, 7}));
    report.wrap(Error::out_of_range(CoreOperation::try_at), "lookup failed", "lookup");

    const ErrorCauseChain chain(report);
    assert(chain.size() == 2);
    assert(!chain.truncated());
    assert(chain[0].error() == Error::out_of_range(CoreOperation::try_at));
    assert(chain[0].message == "lookup failed");
    assert(chain[1].error() == Error::overflow(CoreOperation::try_add));
    assert(chain[1].message == "addition failed");
    assert(chain[1].context.frames().size() == 1);
    assert(chain[1].context.frames()[0].value == 7);

    std::vector<std::string> first;
    std::vector<std::string> second;
    for (const auto &cause : chain) first.push_back(cause.message);
    for (const auto &cause : chain) second.push_back(cause.message);
    assert(first == second);

    const ErrorCauseChain limited(report, 1);
    assert(limited.size() == 1);
    assert(limited.truncated());
    const ErrorCauseChain zero(report, 0);
    assert(zero.empty());
    assert(zero.truncated());

    report.set_message("changed");
    assert(chain[0].message == "lookup failed");
}
