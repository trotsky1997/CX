// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/core/buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>

namespace cx::model::capnp::rpc {
using QuestionId = std::uint64_t;
enum class QuestionState { pending, fulfilled, rejected, cancelled };

struct QuestionResult {
    using Value = std::variant<Buffer, std::string>;
    QuestionState state;
    Value value;
    [[nodiscard]] Buffer take_buffer() && { return std::move(std::get<Buffer>(value)); }
    [[nodiscard]] std::string take_error() && { return std::move(std::get<std::string>(value)); }
};

// Local lifecycle storage only. Continuations run after the lock is released.
class Questions {
public:
    using Continuation = std::function<void(QuestionId, QuestionState)>;
    explicit Questions(std::size_t max_pending,
        std::size_t response_byte_budget = std::numeric_limits<std::size_t>::max())
        : max_pending_(max_pending), response_byte_budget_(response_byte_budget) {}
    Questions(const Questions&) = delete;
    Questions& operator=(const Questions&) = delete;

    [[nodiscard]] std::optional<QuestionId> create(Continuation continuation = {}) {
        std::lock_guard lock(mutex_);
        if (closed_ || pending_ >= max_pending_ || next_id_ == 0) return std::nullopt;
        const auto id = next_id_++;
        entries_.emplace(id, Entry{QuestionState::pending, std::nullopt, std::move(continuation)});
        ++pending_;
        return id;
    }
    [[nodiscard]] bool fulfill(QuestionId id, Buffer response) {
        Continuation callback;
        {
            std::lock_guard lock(mutex_);
            auto it = entries_.find(id);
            if (it == entries_.end() || it->second.state != QuestionState::pending ||
                response.size() > response_byte_budget_ - response_bytes_) return false;
            response_bytes_ += response.size();
            it->second.value.emplace(std::move(response)); it->second.state = QuestionState::fulfilled;
            --pending_; callback = std::move(it->second.continuation);
        }
        if (callback) callback(id, QuestionState::fulfilled);
        return true;
    }
    [[nodiscard]] bool reject(QuestionId id, std::string message) {
        Continuation callback;
        {
            std::lock_guard lock(mutex_);
            auto it = entries_.find(id);
            if (it == entries_.end() || it->second.state != QuestionState::pending) return false;
            it->second.value.emplace(std::move(message)); it->second.state = QuestionState::rejected;
            --pending_; callback = std::move(it->second.continuation);
        }
        if (callback) callback(id, QuestionState::rejected);
        return true;
    }
    [[nodiscard]] bool cancel(QuestionId id) { return finish_without_value(id, QuestionState::cancelled); }
    [[nodiscard]] std::optional<QuestionResult> take(QuestionId id) {
        std::lock_guard lock(mutex_);
        auto it = entries_.find(id);
        if (it == entries_.end() || it->second.state == QuestionState::pending) return std::nullopt;
        if (it->second.state == QuestionState::fulfilled)
            response_bytes_ -= std::get<Buffer>(*it->second.value).size();
        if (it->second.state == QuestionState::cancelled) { entries_.erase(it); return std::nullopt; }
        QuestionResult result{it->second.state, std::move(*it->second.value)};
        entries_.erase(it);
        return result;
    }
    [[nodiscard]] std::optional<QuestionState> state(QuestionId id) const {
        std::lock_guard lock(mutex_); auto it = entries_.find(id);
        if (it == entries_.end()) return std::nullopt; return it->second.state;
    }
    void close() {
        std::unordered_map<QuestionId, Continuation> callbacks;
        {
            std::lock_guard lock(mutex_);
            if (closed_) return;
            closed_ = true;
            for (auto& [id, entry] : entries_) {
                if (entry.continuation) callbacks.emplace(id, std::move(entry.continuation));
            }
            entries_.clear(); pending_ = 0; response_bytes_ = 0;
        }
        for (auto& [id, callback] : callbacks) callback(id, QuestionState::cancelled);
    }
    [[nodiscard]] std::size_t pending() const { std::lock_guard lock(mutex_); return pending_; }
private:
    struct Entry { QuestionState state; std::optional<std::variant<Buffer, std::string>> value; Continuation continuation; };
    bool finish_without_value(QuestionId id, QuestionState terminal) {
        Continuation callback;
        {
            std::lock_guard lock(mutex_); auto it = entries_.find(id);
            if (it == entries_.end() || it->second.state != QuestionState::pending) return false;
            it->second.state = terminal; --pending_; callback = std::move(it->second.continuation);
        }
        if (callback) callback(id, terminal);
        return true;
    }
    mutable std::mutex mutex_;
    std::unordered_map<QuestionId, Entry> entries_;
    std::size_t max_pending_, response_byte_budget_, response_bytes_ = 0, pending_ = 0;
    QuestionId next_id_ = 1;
    bool closed_ = false;
};
} // namespace cx::model::capnp::rpc
