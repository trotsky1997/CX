// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_local_pipeline.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <span>
#include <vector>

namespace cx::model::capnp::rpc {

// Each callback receives an independently owned copy of the fulfilled parent
// result and returns one call to submit to the same local pipeline.
using LocalPromiseFanoutContinuation =
    std::function<std::expected<LocalPipelineCall, Error>(QuestionResult)>;

// Caller-pumped helper for consuming one fulfilled parent exactly once and
// deriving a bounded set of independent child jobs. The supplied pipeline and
// session retain their normal ownership and lifetime requirements.
// Zero children and invalid callback/count arguments leave the parent intact.
// Once consumed, a parent stays consumed even if a callback/submission fails;
// any already submitted children are cancelled and removed on that failure.
// Callbacks must not reenter/pump/close the pipeline or session.
class LocalPromiseFanout {
public:
    explicit LocalPromiseFanout(LocalPipeline& pipeline, std::size_t max_children = 128)
        : pipeline_(pipeline), max_children_(max_children) {}

    [[nodiscard]] std::expected<std::vector<LocalPipelineId>, Error> fanout(
        LocalPipelineId parent,
        std::span<const LocalPromiseFanoutContinuation> continuations);

private:
    LocalPipeline& pipeline_;
    std::size_t max_children_;
};

} // namespace cx::model::capnp::rpc
