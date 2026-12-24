#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <memory>
#include <mutex>

namespace cx::logging {

// Owns a reference to the active sink. Operations and configuration changes
// are serialized. Child callbacks must not reenter this sink.
class ReconfigurableSink final : public Sink {
public:
    struct WriteResult {
        bool selected;
        Result<void> result;
    };

private:
    mutable std::mutex mutex_;
    std::shared_ptr<Sink> sink_;
    Level minimum_;

public:
    explicit ReconfigurableSink(std::shared_ptr<Sink> sink,
                                Level minimum = Level::info);
    ReconfigurableSink(const ReconfigurableSink&) = delete;
    ReconfigurableSink& operator=(const ReconfigurableSink&) = delete;

    // Flush the old sink before publishing the new configuration. A failed
    // flush leaves the configuration unchanged. Null sinks are invalid.
    Result<void> reconfigure(std::shared_ptr<Sink> sink, Level minimum);

    [[nodiscard]] Level minimum() const;
    [[nodiscard]] bool enabled(Level level) const;

    // selected distinguishes filtering from an attempted downstream write.
    [[nodiscard]] WriteResult write_selected(const Event& event);
    Result<void> write(const Event& event) override;
    Result<void> flush() override;
};

} // namespace cx::logging
