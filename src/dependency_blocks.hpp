// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace cx::dependency_blocks {
inline constexpr auto calendar_token = "@cx/calendar-v1";
struct Statistics {
    size_t hits = 0, misses = 0, reused = 0;
};

// A slot belongs to a single Inputs snapshot. Use the hash only for routing.
// Exact comparison is mandatory even when length, slot and build all match.
struct Block {
    std::string paths, wire;
    size_t count;
    Block(std::string_view p, std::string_view w, size_t n) : paths(p), wire(w), count(n) {}
};
struct Slot {
    std::mutex mutex;
    std::shared_ptr<const Block> current, previous;
};

inline constexpr size_t stride = 4096, minimum = 768;
inline constexpr size_t path_limit = 8192, wire_limit = 24576;
template <size_t Slots = 64> struct Table {
    static_assert(Slots != 0);
    std::array<Slot, Slots> slots;
    // Once three consecutive depfiles have less than useful overlap, avoid
    // allocating cache blocks for every unique set. Retest every sixteenth
    // depfile so a subsequent group can start sharing again. This counter is
    // advisory. A concurrent reset or wrap can only change which path runs.
    std::atomic<size_t> cold{0};
    bool sample() {
        if (cold.load(std::memory_order_relaxed) < 3)
            return true;
        return cold.fetch_add(1, std::memory_order_relaxed) % 16 == 0;
    }
    void observe(size_t hits, size_t misses) {
        auto run = cold.load(std::memory_order_relaxed);
        if (misses && hits <= misses / 4) {
            if (run < 3)
                cold.fetch_add(1, std::memory_order_relaxed);
        } else if (hits && run)
            cold.store(0, std::memory_order_relaxed);
    }

    Slot &route(std::string_view paths) {
        return slots[std::hash<std::string_view>{}(paths) % Slots];
    }
};

// Work forward, placing cuts relative to the *end* of the depfile. Translation
// units commonly have different prefix lengths. Shared suffixes then reach
// the same record boundaries without any longest-common-suffix search.
inline size_t extent(std::string_view rest) {
    if (rest.size() <= stride)
        return rest.size();
    auto distance = rest.size() % stride;
    if (distance < minimum)
        distance += stride;
    return rest.find('\n', distance - 1) + 1; // rest always ends in LF
}

template <class Lookup>
bool render(std::string &out, std::string_view block, Lookup &lookup, size_t &count) {
    while (!block.empty()) {
        auto end = block.find('\n');
        if (!end || end == std::string_view::npos)
            return false;
        auto file = block.substr(0, end);
        // A date token is valid at the front only and never enters a slot.
        if (file.starts_with(calendar_token))
            return false;
        auto value = lookup(std::string(file));
        if (value.empty())
            return false;
        out.append(file);
        out.push_back('\0');
        out.append(value);
        ++count;
        block.remove_prefix(end + 1);
    }
    return true;
}

// The key input remains byte-for-byte the legacy path, NUL, guarded digest
// sequence. Only complete, successful expansions may be published. The lock
// protects comparison and exchange, never file reads or hashing.
template <size_t Slots, class Lookup, class Today>
bool append(std::string &out, std::string_view paths, Table<Slots> *cache, Lookup lookup,
            Today today, Statistics &stats) {
    if (paths.empty() || paths.back() != '\n' || paths.find('\0') != paths.npos ||
        paths.find('\r') != paths.npos)
        return false;
    if (paths.starts_with(calendar_token)) {
        auto end = paths.find('\n');
        auto date = today();
        if (date.empty() || paths.substr(0, end) != std::string(calendar_token) + "/" + date)
            return false;
        out.append(paths.substr(0, end));
        out.push_back('\0');
        out.append(date);
        paths.remove_prefix(end + 1);
        if (paths.empty())
            return false;
    }

    size_t unused = 0;
    if (!cache || paths.size() < minimum || !cache->sample())
        return render(out, paths, lookup, unused);
    auto before = stats;
    // The first record is normally the translation unit. Peel it before
    // dividing the remaining header paths into cacheable blocks.
    auto first = paths.find('\n') + 1;
    if (!render(out, paths.substr(0, first), lookup, unused))
        return false;
    paths.remove_prefix(first);
    while (!paths.empty()) {
        auto length = extent(paths);
        auto block = paths.substr(0, length);
        paths.remove_prefix(length);
        if (length < minimum || length > path_limit) {
            if (!render(out, block, lookup, unused))
                return false;
            continue;
        }
        auto &slot = cache->route(block);
        std::shared_ptr<const Block> entry;
        {
            std::scoped_lock lock(slot.mutex);
            // Keep a second candidate so alternating common blocks in one
            // slot can both hit. A miss never assumes the slot was empty.
            if (slot.current && slot.current->paths == block)
                entry = slot.current;
            else if (slot.previous && slot.previous->paths == block)
                entry = slot.previous;
        }
        if (entry) {
            out.append(entry->wire);
            ++stats.hits;
            stats.reused += entry->count;
            continue;
        }
        ++stats.misses;
        size_t count = 0, begin = out.size();
        if (!render(out, block, lookup, count))
            return false;
        std::string_view wire(out.data() + begin, out.size() - begin);
        if (wire.size() <= wire_limit) {
            auto fresh = std::make_shared<const Block>(block, wire, count);
            std::scoped_lock lock(slot.mutex);
            slot.current.swap(fresh);
            slot.previous.swap(fresh);
        }
    }
    cache->observe(stats.hits - before.hits, stats.misses - before.misses);
    return true;
}
} // namespace cx::dependency_blocks
