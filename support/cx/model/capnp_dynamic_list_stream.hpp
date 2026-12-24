// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_path.hpp"
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <vector>

namespace cx::model::capnp::dynamic {

// A field step names a pointer field and supplies its schema-compiled pointer
// slot. An index step selects an element of the current list. The two paths
// must describe the same field. Obtain slots from the schema compiler's layout.
struct ListPathStep {
    PathElement path;
    std::size_t pointer_slot = 0; // ignored for index steps
};

struct ListStreamLimits {
    std::size_t max_element_words = 1024 * 1024;
    std::size_t max_depth = 64;
};

// Owns a copy of the ordinary, unpacked message and shares ownership of its
// schema. No caller buffer must remain alive after construction. Each next()
// returns an independently owning dynamic value, or an owning decode error.
// Construction errors throw std::runtime_error. next() returns an owning
// decode/limit error for a failed element and advances to the following one.
// Cancellation throws ListStreamCancelled without consuming an element.
// Per-element word limits exclude the already-bounded path/list container;
// they include the selected inline body and any traversed descendants.
class ListStreamCancelled : public std::runtime_error {
public:
    ListStreamCancelled() : std::runtime_error("list cursor cancelled") {}
};

class DynamicListStream {
    struct State;
    std::unique_ptr<State> state_;
public:
    DynamicListStream(::cx::Bytes message,
        std::shared_ptr<const schema::LayoutDocument> layout,
        std::string root_name, std::span<const ListPathStep> path,
        Options options = {}, ListStreamLimits limits = {});
    ~DynamicListStream();
    DynamicListStream(DynamicListStream&&) noexcept;
    DynamicListStream& operator=(DynamicListStream&&) noexcept;
    DynamicListStream(const DynamicListStream&) = delete;
    DynamicListStream& operator=(const DynamicListStream&) = delete;

    std::optional<Result<::cx::json::value>> next(std::stop_token stop = {});
    std::size_t position() const noexcept;
    std::size_t size() const noexcept;
};

// Integration: construct DynamicListStream with the unpacked framed message,
// a shared immutable LayoutDocument, the root type name and schema-compiled
// ListPathSteps. Call next(stop_token) until nullopt. Inspect each Result as
// with decode_path. Keep the cursor across calls. The parent build should link
// this translation unit alongside capnp_dynamic_path.cpp and its dependencies.
} // namespace cx::model::capnp::dynamic
