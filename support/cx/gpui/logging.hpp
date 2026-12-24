// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/logging/logger.hpp>
#include <memory>
#include <span>
#include <string_view>
namespace cx::gpui {
// Opt-in, caller-owned structured logging. No global logger/sink is installed.
// Callers choose operational fields; document or IPC contents are never added.
class UiLog {
public:
    explicit UiLog(std::shared_ptr<cx::logging::Logger> logger={}):logger_(std::move(logger)) {}
    [[nodiscard]] bool record(cx::logging::Level,std::string_view operation,
                              std::span<const cx::logging::Field> fields={}) const;
private:
    std::shared_ptr<cx::logging::Logger> logger_;
};
}
