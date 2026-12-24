#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <cx/logging/file_sink.hpp>
#include <cx/logging/async_sink.hpp>
#include <cx/logging/filter.hpp>
#include <cx/logging/category_filter.hpp>
#include <cx/logging/sinks.hpp>
#include <iosfwd>
#include <functional>
#include <chrono>
#include <optional>

namespace cx::logging_config {
struct Settings {
    logging::Level level = logging::Level::off;
    logging::Format format = logging::Format::text;
    enum class Output { stderr_stream, file } output = Output::stderr_stream;
    string file;
    std::optional<string> category_regex;
    std::vector<logging::CategoryRule> category_rules;
    logging::FileRotation rotation{};
    std::optional<logging::AsyncOptions> async;
};

// Accepts the normalized [logging] object, or null for an absent section.
// Invalid settings throw cx::internal::Failure with a stable configuration code.
Settings parse(const Json &logging);

// The supplied stream must outlive the logger. File output is opened only
// when explicitly selected and the minimum level is not off.
std::shared_ptr<logging::Logger> make_logger(const Settings &, const Path &project_directory,
                                             std::ostream &stderr_stream);
// The current operation's logger is borrowed on the owning tool thread.
// Scoped overrides make protocol logging optional and preserve nested tools.
class ToolLogScope {
    logging::Logger* previous_;
public:
    explicit ToolLogScope(logging::Logger* logger) noexcept;
    ~ToolLogScope();
    ToolLogScope(const ToolLogScope&)=delete;
    ToolLogScope& operator=(const ToolLogScope&)=delete;
};
void tool_event(logging::Level level,std::string_view category,std::string_view message,
                std::span<const logging::Field> fields={}) noexcept;
void tool_process_finished(const Path&,const internal::ProcessResult&,bool captured,
                           std::chrono::microseconds elapsed) noexcept;
int logged_operation(const Json&,const Path&,const string& command,const string& target,
                     const std::function<int()>& action);
// Optional logging for tool commands that are also usable outside a project.
int logged_tool(const Path& directory,const string& command,const string& target,
                const std::function<int()>& action);
} // namespace cx::logging_config
