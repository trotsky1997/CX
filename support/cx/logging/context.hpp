#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cx::logging {

// Fields retain their first position. Later values replace earlier values.
// A borrowed Logger must outlive every ContextLogger derived from it.
class ContextLogger {
    std::shared_ptr<Logger> owner_;
    Logger* logger_;
    std::string category_;
    std::vector<Field> fields_;

    static Result<std::vector<Field>> merge(std::span<const Field> base,
                                             std::span<const Field> extra,
                                             std::size_t limit) {
        std::vector<Field> result;
        auto append = [&](std::span<const Field> fields) -> Result<void> {
            for (const auto& field : fields) {
                auto it = std::find_if(result.begin(), result.end(), [&](const Field& f) {
                    return f.name == field.name;
                });
                if (it != result.end()) {
                    it->value = field.value;
                } else {
                    if (result.size() >= limit)
                        return std::unexpected(Error{ErrorCode::limit, "too many fields"});
                    result.push_back(field);
                }
            }
            return {};
        };
        if (auto r = append(base); !r) return std::unexpected(r.error());
        if (auto r = append(extra); !r) return std::unexpected(r.error());
        return result;
    }

public:
    explicit ContextLogger(std::shared_ptr<Logger> logger, std::string category)
        : owner_(std::move(logger)), logger_(owner_.get()), category_(std::move(category)) {
        if (!logger_) throw std::invalid_argument("null logger");
    }

    explicit ContextLogger(Logger& logger, std::string category)
        : logger_(&logger), category_(std::move(category)) {}

    [[nodiscard]] std::string_view category() const noexcept { return category_; }
    [[nodiscard]] std::span<const Field> fields() const noexcept { return fields_; }
    [[nodiscard]] bool enabled(Level level) const { return logger_->enabled(level); }

    [[nodiscard]] Result<ContextLogger> with_fields(std::span<const Field> extra) const {
        auto merged = merge(fields_, extra, logger_->limits().max_fields);
        if (!merged) return std::unexpected(merged.error());
        Event event;
        event.category = category_;
        event.fields = *merged;
        if (auto valid = event_limits(event, logger_->limits()); !valid)
            return std::unexpected(valid.error());
        ContextLogger child = *this;
        child.fields_ = std::move(*merged);
        return child;
    }

    Result<Delivery> log(Level level, std::string_view message,
                         std::span<const Field> fields = {},
                         std::source_location source = std::source_location::current()) const {
        auto merged = merge(fields_, fields, logger_->limits().max_fields);
        if (!merged) return std::unexpected(merged.error());
        return logger_->log(level, category_, message, *merged, source);
    }
};

} // namespace cx::logging
