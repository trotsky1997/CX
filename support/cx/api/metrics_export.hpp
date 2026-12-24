// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/metrics.hpp>
#include <expected>
#include <memory>
#include <string>

namespace cx::api {

enum class MetricsFormat { json, prometheus };

// Both functions return an owning string. Status class index 0 is reserved
// for statuses outside the five HTTP status classes.
[[nodiscard]] std::string metrics_json(const MetricsSnapshot& snapshot);
[[nodiscard]] std::string metrics_prometheus(const MetricsSnapshot& snapshot);

// Register only at the path supplied by the caller. The handler retains the
// collector and obtains a fresh snapshot on each request.
[[nodiscard]] std::expected<void, AppError> add_metrics_route(
    App& app, std::string path, std::shared_ptr<Metrics> collector,
    MetricsFormat format);

} // namespace cx::api
