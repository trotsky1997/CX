// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace cx::upstream_native {

// Positions identify the next record to process in an immutable snapshot.
struct CatalogResumeState {
    std::string snapshot;
    std::uint64_t page = 0;
    std::uint64_t record = 0;
    bool failed = false;
    std::string failure;
    bool complete = false;
};

class CatalogResumeCursor {
public:
    using States = std::map<std::string, CatalogResumeState>;
    static constexpr std::uint64_t format_version = 1;

    // Bind a provider to a snapshot. Rebinding to the same snapshot preserves
    // its position. A different snapshot requires an explicit reset.
    void bind(const std::string& provider, const std::string& snapshot);
    void reset(const std::string& provider, const std::string& snapshot);
    bool contains(const std::string& provider) const;
    const CatalogResumeState& state(const std::string& provider) const;
    const States& states() const noexcept { return states_; }

    // Acknowledge one successfully processed record. Advance the page only
    // after all its records have been acknowledged.
    void acknowledge_record(const std::string& provider);
    void advance_page(const std::string& provider, std::uint64_t page_records);
    // Completion is permitted at a page boundary.
    void finish(const std::string& provider);
    void mark_failed(const std::string& provider, const std::string& reason);
    void resume(const std::string& provider, const std::string& snapshot);

    Json to_json() const;
    std::string serialize() const;
    static CatalogResumeCursor from_json(const Json& value);
    static CatalogResumeCursor parse(const std::string& text);

private:
    States states_;
    CatalogResumeState& mutable_state(const std::string& provider);
};

} // namespace cx::upstream_native
