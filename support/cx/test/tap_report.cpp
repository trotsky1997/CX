// SPDX-License-Identifier: Apache-2.0
#include <cx/test/tap_report.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace cx::test {
namespace {

constexpr char hex[] = "0123456789ABCDEF";
constexpr std::size_t field_limit = 1024;
constexpr std::size_t event_limit = 8;

// Decode one scalar, consuming one byte on malformed input.
std::uint32_t scalar(std::string_view text, std::size_t& pos) {
    const auto byte = [&](std::size_t i) {
        return static_cast<unsigned char>(text[i]);
    };
    const auto first = byte(pos++);
    if (first < 0x80) return first;
    const unsigned count = first >= 0xC2 && first <= 0xDF ? 2 :
                           first >= 0xE0 && first <= 0xEF ? 3 :
                           first >= 0xF0 && first <= 0xF4 ? 4 : 0;
    if (!count || text.size() - (pos - 1) < count) return 0xFFFD;
    std::uint32_t cp = first & (0x7Fu >> count);
    for (unsigned i = 0; i < count - 1; ++i) {
        const auto b = byte(pos + i);
        if ((b & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (b & 0x3F);
    }
    if ((count == 3 && cp < 0x800) || (count == 4 && cp < 0x10000) ||
        (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return 0xFFFD;
    pos += count - 1;
    return cp;
}

void hex_byte(std::string& out, unsigned byte) {
    out += "\\x";
    out += hex[(byte >> 4) & 15];
    out += hex[byte & 15];
}

void unicode_escape(std::string& out, std::uint32_t cp) {
    out += cp <= 0xFFFF ? "\\u" : "\\U";
    const int digits = cp <= 0xFFFF ? 4 : 8;
    for (int i = digits - 1; i >= 0; --i) out += hex[(cp >> (i * 4)) & 15];
}

// Single-line TAP descriptions cannot contain directive markers or controls.
// Escape backslashes as well so literal escape sequences remain distinguishable.
void description(std::string& out, std::string_view text,
                 std::size_t limit = std::string_view::npos) {
    for (std::size_t i = 0; i < text.size();) {
        const auto start = i;
        const auto cp = scalar(text, i);
        if (i > limit) {
            out += "...[truncated]";
            break;
        }
        if (cp < 0x20 || cp == 0x7F || cp == '#' || cp == '\\') {
            hex_byte(out, cp);
        } else if (cp == 0xFFFD && i == start + 1) {
            out += "\\uFFFD";
        } else {
            out.append(text.substr(start, i - start));
        }
    }
}

// YAML double-quoted scalars. Limit input bytes without splitting a valid
// UTF-8 scalar. Escaping non-ASCII scalars also keeps diagnostics ASCII-only.
void yaml_string(std::string& out, std::string_view text) {
    out += '"';
    std::size_t i = 0;
    while (i < text.size()) {
        const auto start = i;
        const auto cp = scalar(text, i);
        if (i > field_limit) {
            out += "...[truncated]";
            break;
        }
        if (cp == '"' || cp == '\\') {
            out += '\\';
            out += static_cast<char>(cp);
        } else if (cp < 0x20 || cp >= 0x7F) {
            unicode_escape(out, cp);
        } else {
            out.append(text.substr(start, i - start));
        }
    }
    out += '"';
}

std::string_view phase_name(Phase phase) {
    switch (phase) {
    case Phase::construction: return "construction";
    case Phase::setup: return "setup";
    case Phase::body: return "body";
    case Phase::teardown: return "teardown";
    }
    return "unknown";
}

std::string_view kind_name(EventKind kind) {
    switch (kind) {
    case EventKind::assertion: return "assertion";
    case EventKind::exception: return "exception";
    case EventKind::skip: return "skip";
    }
    return "unknown";
}

void yaml_field(std::string& out, std::string_view key, std::string_view value) {
    out += "    ";
    out += key;
    out += ": ";
    yaml_string(out, value);
    out += '\n';
}

void yaml_location(std::string& out, std::string_view key, const SourceLocation& location) {
    out += "    ";
    out += key;
    out += ":\n      file: ";
    yaml_string(out, location.file);
    out += "\n      function: ";
    yaml_string(out, location.function);
    out += "\n      line: ";
    out += std::to_string(location.line);
    out += "\n      column: ";
    out += std::to_string(location.column);
    out += '\n';
}

bool known_location(const SourceLocation& location) {
    return !location.file.empty() || !location.function.empty() || location.line != 0 || location.column != 0;
}

bool relevant(const Event& event, Status status) {
    if (status == Status::skipped) return event.kind == EventKind::skip;
    if (status == Status::failed) {
        return event.kind == EventKind::exception ||
               (event.kind == EventKind::assertion && !event.passed);
    }
    return false;
}

void diagnostics(std::string& out, const TestResult& test) {
    out += "  ---\n    elapsed_ns: ";
    out += std::to_string(test.elapsed_ns);
    out += '\n';
    if (test.status == Status::failed || test.status == Status::skipped) {
        std::size_t count = 0;
        for (const auto& event : test.events) {
            if (!relevant(event, test.status)) continue;
            if (count++ >= event_limit) continue;
            if (count == 1) out += "    events:\n";
            out += "      - kind: ";
            yaml_string(out, kind_name(event.kind));
            out += "\n        phase: ";
            yaml_string(out, phase_name(event.phase));
            out += "\n        file: ";
            yaml_string(out, event.source.file);
            out += "\n        line: ";
            out += std::to_string(event.source.line);
            out += "\n        column: ";
            out += std::to_string(event.source.column);
            out += "\n        expression: ";
            yaml_string(out, event.expression);
            out += "\n        message: ";
            yaml_string(out, event.message);
            out += "\n        fatal: ";
            out += event.fatal ? "true\n" : "false\n";
        }
        if (count > event_limit) {
            out += "    omitted_events: ";
            out += std::to_string(count - event_limit);
            out += '\n';
        }
        if (!count) {
            yaml_field(out, "message", test.status == Status::skipped ? "Skipped" : "Test failed");
        }
    }
    out += "  ...\n";
}

void point(std::string& out, std::size_t index, bool passed, std::string_view label) {
    out += passed ? "ok " : "not ok ";
    out += std::to_string(index);
    out += " - ";
    description(out, label);
}

void run_failure(std::string& out, std::size_t index, std::string_view label,
                 std::string_view message) {
    point(out, index, false, label);
    out += "\n  ---\n";
    yaml_field(out, "message", message);
    out += "  ...\n";
}

} // namespace

std::string format_tap_report(const RunResult& result) {
    // The plan counts emitted points, including synthetic run-level failures.
    const bool run_error = !result.error.empty() &&
                           !(result.cancelled && result.error == "test run cancelled");
    const auto count = result.tests.size() + result.registration_issues.size() +
                       static_cast<std::size_t>(run_error) +
                       static_cast<std::size_t>(result.cancelled);
    std::string out = "TAP version 13\n1.." + std::to_string(count);
    if (!count) out += " # SKIP No tests ran";
    out += '\n';
    std::size_t index = 0;
    for (const auto& test : result.tests) {
        out += test.status == Status::failed ? "not ok " : "ok ";
        out += std::to_string(++index);
        out += " - ";
        if (!test.info.suite.empty()) {
            description(out, test.info.suite);
            out += '.';
        }
        description(out, test.info.name);
        out += " [";
        out += std::to_string(test.repetition);
        out += ']';
        if (test.status == Status::skipped) {
            out += " # SKIP";
            std::string_view reason = "Skipped";
            for (const auto& event : test.events) {
                if (event.kind == EventKind::skip && !event.message.empty()) {
                    reason = event.message;
                    break;
                }
            }
            out += ' ';
            // Bound skip reasons as well as diagnostic fields.
            description(out, reason, field_limit);
        }
        out += '\n';
        diagnostics(out, test);
    }
    for (const auto& issue : result.registration_issues) {
        point(out, ++index, false, "registration");
        out += "\n  ---\n";
        yaml_field(out, "message", issue.message);
        yaml_field(out, "id", issue.info.id);
        yaml_field(out, "suite", issue.info.suite);
        yaml_field(out, "name", issue.info.name);
        yaml_location(out, "source", issue.info.source);
        if (known_location(issue.previous_source))
            yaml_location(out, "previous_source", issue.previous_source);
        out += "  ...\n";
    }
    if (run_error) run_failure(out, ++index, "run", result.error);
    if (result.cancelled) run_failure(out, ++index, "run cancelled", "Run cancelled");
    return out;
}

} // namespace cx::test
