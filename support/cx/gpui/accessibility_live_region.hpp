#pragma once

#include "accessibility_updates.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <vector>

namespace cx::gpui {

enum class LiveRegionPriority { off, polite, assertive };

// The application supplies the live-region policy for the current snapshot.
// If an ID occurs more than once, its first entry takes precedence.
struct AccessibilityLiveRegion {
    std::uint64_t node_id{};
    LiveRegionPriority priority{LiveRegionPriority::off};
};

struct LiveRegionState {
    bool enabled{};
    bool focused{};
    bool checked{};
    bool selected{};
    bool expanded{};
};

struct LiveRegionAnnouncement {
    std::uint64_t node_id{};
    LiveRegionPriority priority{LiveRegionPriority::off};
    AccessibilityProperty properties{AccessibilityProperty::none};
    std::string label;
    std::string value;
    LiveRegionState state;
    std::string text;
};

// UI-thread confined. The queue owns all announcement data. Region IDs must
// identify the same logical objects across snapshots, as in AccessibilityUpdates.
class AccessibilityLiveRegionQueue {
public:
    explicit AccessibilityLiveRegionQueue(std::size_t capacity = 64) noexcept;

    // Compare committed snapshots. A null previous view represents an initial
    // snapshot. Only explicitly registered regions are announced. New nodes
    // announce their nonempty content. Removed nodes are never announced.
    // Pending events for removed or unregistered nodes are discarded. A root
    // change clears the previous queue and treats the new tree as an insertion.
    void update(const AccessibilityView& previous, const AccessibilityView& current,
                std::span<const AccessibilityLiveRegion> regions);

    // Consume the oldest event. Events for the same ID are coalesced while
    // pending, retaining the union of changed properties and the latest data.
    [[nodiscard]] bool pop(LiveRegionAnnouncement& announcement);
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;
    void clear() noexcept;

private:
    void enqueue(LiveRegionAnnouncement announcement);
    std::size_t capacity_;
    std::deque<LiveRegionAnnouncement> pending_;
};

} // namespace cx::gpui
