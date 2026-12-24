// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/core/buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace cx::model::capnp::rpc {

enum class ErrorCode {
    invalid_capability,
    limit,
    unsupported_method,
    cancelled,
    failed,
    closed
};

struct Error {
    ErrorCode code;
    std::string message;
};

struct CapabilityId {
    std::uint32_t slot = 0;
    std::uint32_t generation = 0;
    constexpr bool operator==(const CapabilityId&) const = default;
};

class Capability {
public:
    virtual ~Capability() = default;
    virtual std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) = 0;
};

// Single connection/UI thread only. This table manages local capability
// lifetimes; it does not define or implement an RPC wire protocol.
class CapabilityTable {
    struct Entry {
        std::shared_ptr<Capability> capability;
        std::uint32_t generation = 1;
        std::size_t references = 0;
    };

    std::vector<Entry> entries_;
    std::size_t capacity_;
    bool closed_ = false;

    static Error error(ErrorCode code, const char* message) {
        return Error{code, message};
    }

    Entry* find(CapabilityId id) noexcept {
        if (id.slot >= entries_.size()) return nullptr;
        auto& entry = entries_[id.slot];
        if (!entry.capability || entry.generation != id.generation) return nullptr;
        return &entry;
    }

public:
    explicit CapabilityTable(std::size_t capacity) : capacity_(capacity) {}
    CapabilityTable(const CapabilityTable&) = delete;
    CapabilityTable& operator=(const CapabilityTable&) = delete;

    std::expected<CapabilityId, Error> insert(std::shared_ptr<Capability> capability) {
        if (closed_) return std::unexpected(error(ErrorCode::closed, "Capability table is closed"));
        if (!capability) return std::unexpected(error(ErrorCode::invalid_capability, "Capability is null"));
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            auto& entry = entries_[i];
            if (!entry.capability) {
                entry.capability = std::move(capability);
                entry.references = 1;
                return CapabilityId{static_cast<std::uint32_t>(i), entry.generation};
            }
        }
        if (entries_.size() >= capacity_ || entries_.size() >= UINT32_MAX)
            return std::unexpected(error(ErrorCode::limit, "Capability table limit reached"));
        entries_.push_back(Entry{std::move(capability), 1, 1});
        return CapabilityId{static_cast<std::uint32_t>(entries_.size() - 1), 1};
    }

    std::expected<void, Error> retain(CapabilityId id) {
        if (closed_) return std::unexpected(error(ErrorCode::closed, "Capability table is closed"));
        auto* entry = find(id);
        if (!entry) return std::unexpected(error(ErrorCode::invalid_capability, "Capability ID is stale or invalid"));
        if (entry->references == SIZE_MAX)
            return std::unexpected(error(ErrorCode::limit, "Capability reference limit reached"));
        ++entry->references;
        return {};
    }

    std::expected<void, Error> release(CapabilityId id) {
        if (closed_) return std::unexpected(error(ErrorCode::closed, "Capability table is closed"));
        auto* entry = find(id);
        if (!entry) return std::unexpected(error(ErrorCode::invalid_capability, "Capability ID is stale or invalid"));
        if (--entry->references == 0) {
            entry->capability.reset();
            ++entry->generation;
            if (entry->generation == 0) ++entry->generation;
        }
        return {};
    }

    std::expected<std::shared_ptr<Capability>, Error> resolve(CapabilityId id) const {
        if (closed_) return std::unexpected(error(ErrorCode::closed, "Capability table is closed"));
        if (id.slot >= entries_.size())
            return std::unexpected(error(ErrorCode::invalid_capability, "Capability ID is stale or invalid"));
        const auto& entry = entries_[id.slot];
        if (!entry.capability || entry.generation != id.generation)
            return std::unexpected(error(ErrorCode::invalid_capability, "Capability ID is stale or invalid"));
        return entry.capability;
    }

    void close() noexcept {
        if (closed_) return;
        closed_ = true;
        for (auto& entry : entries_) {
            entry.capability.reset();
            entry.references = 0;
            ++entry.generation;
            if (entry.generation == 0) ++entry.generation;
        }
    }

    bool closed() const noexcept { return closed_; }
    std::size_t capacity() const noexcept { return capacity_; }
};

} // namespace cx::model::capnp::rpc
