// SPDX-License-Identifier: Apache-2.0
#include "fanout_sink.hpp"

#include <exception>
#include <utility>

namespace cx::logging {

FanoutSink::FanoutSink(std::size_t capacity) : capacity_(capacity) {
    children_.reserve(capacity);
}

Result<FanoutSink::SinkId> FanoutSink::add(std::shared_ptr<Sink> sink) {
    if (!sink) return std::unexpected(Error{ErrorCode::invalid_event, "fanout child sink is null"});
    std::lock_guard operation_lock(operation_mutex_);
    std::lock_guard lock(mutex_);
    if (children_.size() >= capacity_)
        return std::unexpected(Error{ErrorCode::full, "fanout sink capacity reached"});
    if (next_id_ == 0)
        return std::unexpected(Error{ErrorCode::limit, "fanout sink ID space exhausted"});
    const SinkId id = next_id_++;
    children_.push_back(Child{id, std::move(sink)});
    return id;
}

bool FanoutSink::remove(SinkId id) {
    std::lock_guard operation_lock(operation_mutex_);
    std::lock_guard lock(mutex_);
    for (auto it = children_.begin(); it != children_.end(); ++it) {
        if (it->id == id) {
            children_.erase(it);
            return true;
        }
    }
    return false;
}

std::size_t FanoutSink::size() const {
    std::lock_guard lock(mutex_);
    return children_.size();
}

FanoutSink::WriteResult FanoutSink::write_all(const Event& event) {
    std::lock_guard operation_lock(operation_mutex_);
    std::vector<Child> snapshot;
    {
        std::lock_guard lock(mutex_);
        snapshot = children_;
    }
    WriteResult result;
    for (const auto& child : snapshot) {
        try {
            auto written = child.sink->write(event);
            if (written) ++result.delivered;
            else result.failures.push_back(std::move(written.error()));
        } catch (const std::exception& error) {
            result.failures.push_back({ErrorCode::io, error.what()});
        } catch (...) {
            result.failures.push_back({ErrorCode::io, "fanout child write threw"});
        }
    }
    return result;
}

FanoutSink::FlushResult FanoutSink::flush_all() {
    std::lock_guard operation_lock(operation_mutex_);
    std::vector<Child> snapshot;
    {
        std::lock_guard lock(mutex_);
        snapshot = children_;
    }
    FlushResult result;
    for (const auto& child : snapshot) {
        try {
            auto flushed = child.sink->flush();
            if (flushed) ++result.flushed;
            else result.failures.push_back(std::move(flushed.error()));
        } catch (const std::exception& error) {
            result.failures.push_back({ErrorCode::io, error.what()});
        } catch (...) {
            result.failures.push_back({ErrorCode::io, "fanout child flush threw"});
        }
    }
    return result;
}

Result<void> FanoutSink::write(const Event& event) {
    auto result = write_all(event);
    if (result.failures.empty()) return {};
    return std::unexpected(result.failures.front());
}

Result<void> FanoutSink::flush() {
    auto result = flush_all();
    if (result.failures.empty()) return {};
    return std::unexpected(result.failures.front());
}

} // namespace cx::logging
