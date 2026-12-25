// SPDX-License-Identifier: Apache-2.0
#include "reconfigurable_sink.hpp"

#include <stdexcept>
#include <utility>

namespace cx::logging {
namespace {
template<class Callback>
Result<void> child_result(Callback&& callback, const char* unknown) {
    try {
        return std::forward<Callback>(callback)();
    } catch (const std::exception& error) {
        return std::unexpected(Error{ErrorCode::io, error.what()});
    } catch (...) {
        return std::unexpected(Error{ErrorCode::io, unknown});
    }
}
} // namespace


ReconfigurableSink::ReconfigurableSink(std::shared_ptr<Sink> sink, Level minimum)
    : sink_(std::move(sink)), minimum_(minimum) {
    if (!sink_) {
        throw std::invalid_argument("ReconfigurableSink requires a sink");
    }
}

Result<void> ReconfigurableSink::reconfigure(std::shared_ptr<Sink> sink,
                                            Level minimum) {
    if (!sink) {
        throw std::invalid_argument("ReconfigurableSink requires a sink");
    }

    // Keep the retired reference outside the lock so its destructor can run
    // after publication without holding the configuration mutex.
    std::shared_ptr<Sink> retired;
    {
        std::lock_guard lock(mutex_);
        if (sink_.get() != sink.get()) {
            auto flushed = child_result([&] { return sink_->flush(); }, "retired sink flush threw");
            if (!flushed) {
                return flushed;
            }
            retired = std::move(sink_);
            sink_ = std::move(sink);
        }
        minimum_ = minimum;
    }
    return {};
}

Level ReconfigurableSink::minimum() const {
    std::lock_guard lock(mutex_);
    return minimum_;
}

bool ReconfigurableSink::enabled(Level level) const {
    std::lock_guard lock(mutex_);
    return logging::enabled(level, minimum_);
}

ReconfigurableSink::WriteResult
ReconfigurableSink::write_selected(const Event& event) {
    std::lock_guard lock(mutex_);
    if (!logging::enabled(event.level, minimum_)) {
        return {false, {}};
    }
    return {true, child_result([&] { return sink_->write(event); }, "active sink write threw")};
}

Result<void> ReconfigurableSink::write(const Event& event) {
    return write_selected(event).result;
}

Result<void> ReconfigurableSink::flush() {
    std::lock_guard lock(mutex_);
    return child_result([&] { return sink_->flush(); }, "active sink flush threw");
}

} // namespace cx::logging
