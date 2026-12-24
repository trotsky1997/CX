// SPDX-License-Identifier: Apache-2.0
#include "reconfigurable_sink.hpp"

#include <stdexcept>
#include <utility>

namespace cx::logging {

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
            auto flushed = sink_->flush();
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
    return level >= minimum_;
}

ReconfigurableSink::WriteResult
ReconfigurableSink::write_selected(const Event& event) {
    std::lock_guard lock(mutex_);
    if (event.level < minimum_) {
        return {false, {}};
    }
    return {true, sink_->write(event)};
}

Result<void> ReconfigurableSink::write(const Event& event) {
    return write_selected(event).result;
}

Result<void> ReconfigurableSink::flush() {
    std::lock_guard lock(mutex_);
    return sink_->flush();
}

} // namespace cx::logging
