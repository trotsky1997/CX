// SPDX-License-Identifier: Apache-2.0
#include <cx/test/junit_report.hpp>
#include <cx/test/detail/registration_report.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace cx::test {
namespace {

// Decode one scalar, consuming exactly one byte on malformed input.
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

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 63));
        out += static_cast<char>(0x80 | ((cp >> 6) & 63));
        out += static_cast<char>(0x80 | (cp & 63));
    }
}

// Character references preserve whitespace in XML attributes and text.
void escape(std::string& out, std::string_view text) {
    for (std::size_t pos = 0; pos < text.size();) {
        auto cp = scalar(text, pos);
        switch (cp) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        case '\n': out += "&#10;"; break;
        case '\r': out += "&#13;"; break;
        case '\t': out += "&#9;"; break;
        default:
            if (cp < 0x20 || cp == 0xFFFE || cp == 0xFFFF) cp = 0xFFFD;
            append_utf8(out, cp);
        }
    }
}

void attribute(std::string& out, std::string_view key, std::string_view value) {
    out += ' ';
    out += key;
    out += "=\"";
    escape(out, value);
    out += '"';
}

// Integer arithmetic avoids locale dependence and preserves nanoseconds.
std::string seconds(std::uint64_t ns) {
    constexpr std::uint64_t billion = 1000000000;
    std::string out = std::to_string(ns / billion);
    auto fraction = ns % billion;
    if (fraction) {
        auto digits = std::to_string(fraction + billion).substr(1);
        while (digits.back() == '0') digits.pop_back();
        out += '.';
        out += digits;
    }
    return out;
}

struct Counts {
    std::size_t tests = 0, failures = 0, skipped = 0;
    std::uint64_t ns = 0;
    void add(const TestResult& test) {
        ++tests;
        failures += test.status == Status::failed;
        skipped += test.status == Status::skipped;
        // Saturate if caller-supplied durations exceed the representable sum.
        const auto max = UINT64_MAX;
        ns = test.elapsed_ns > max - ns ? max : ns + test.elapsed_ns;
    }
};

void counts(std::string& out, const Counts& c) {
    attribute(out, "tests", std::to_string(c.tests));
    attribute(out, "failures", std::to_string(c.failures));
    attribute(out, "skipped", std::to_string(c.skipped));
    attribute(out, "errors", "0");
    attribute(out, "time", seconds(c.ns));
}

bool failure_event(const Event& event) {
    return event.kind == EventKind::exception ||
           (event.kind == EventKind::assertion && !event.passed);
}

std::string event_message(const Event& event) {
    if (!event.message.empty()) return event.message;
    if (!event.expression.empty()) return event.expression;
    return event.kind == EventKind::exception ? "Exception" : "Assertion failed";
}

void write_case(std::string& out, const TestResult& test, bool repeated, std::string_view display_name) {
    out += "    <testcase";
    attribute(out, "classname", test.info.suite);
    if (!display_name.empty()) attribute(out,"name",display_name);
    else attribute(out, "name", repeated ? stable_id(test.info.suite,test.info.name)+"#"+std::to_string(test.repetition)
                                     : test.info.name);
    attribute(out, "time", seconds(test.elapsed_ns));
    if (!test.info.source.file.empty()) attribute(out, "file", test.info.source.file);
    out += '>';
    if (test.status == Status::failed) {
        std::string message;
        std::string details;
        for (const auto& event : test.events) {
            if (!failure_event(event)) continue;
            auto current = event_message(event);
            if (message.empty()) message = current;
            if (!details.empty()) details += '\n';
            if (!event.source.file.empty()) {
                details += event.source.file;
                if (event.source.line) {
                    details += ':';
                    details += std::to_string(event.source.line);
                }
                details += ": ";
            }
            details += current;
            if (event.kind == EventKind::assertion && !event.passed) {
                if (!event.expression.empty() && event.expression != current)
                    details += " (expression: " + event.expression + ")";
                details += event.fatal ? " [fatal]" : " [nonfatal]";
            }
        }
        if (message.empty()) message = "Test failed";
        if (details.empty()) details = message;
        out += "<failure";
        attribute(out, "message", message);
        out += '>';
        escape(out, details);
        out += "</failure>";
    } else if (test.status == Status::skipped) {
        std::string message = "Skipped";
        for (const auto& event : test.events) {
            if (event.kind == EventKind::skip && !event.message.empty()) {
                message = event.message;
                break;
            }
        }
        out += "<skipped";
        attribute(out, "message", message);
        out += "/>";
    }
    if (test.output) {
        out += "<system-out>";
        escape(out, test.output->stdout_bytes);
        if (test.output->stdout_truncated) out += "&#10;[truncated]";
        out += "</system-out><system-err>";
        escape(out, test.output->stderr_bytes);
        if (test.output->stderr_truncated) out += "&#10;[truncated]";
        out += "</system-err>";
    }
    out += "</testcase>\n";
}

struct Suite {
    std::string name;
    std::vector<const TestResult*> tests;
    Counts counts;
};

// Registry::add always assigns an ID. Caller-built reports can instead
// supply just suite and name. Keep their dotted label when unambiguous.
std::string registration_label(const TestInfo& info) {
    if (!info.id.empty() || info.suite.empty() || info.name.empty()) return {};
    auto label = info.suite + "." + info.name;
    // Reserve '#' for the canonical registration ordinals.
    if (label.find('#') != std::string::npos) return {};
    return label;
}

std::string xml_key(std::string_view label) {
    std::string key;
    escape(key, label);
    return key;
}

void run_failure(std::string& out, std::string_view name, std::string_view message,
                 const RegistrationIssue* registration = nullptr) {
    out += "    <testcase";
    attribute(out, "classname", "cx::test");
    attribute(out, "name", name);
    attribute(out, "time", "0");
    if(registration) {
        if(!registration->info.source.file.empty()) attribute(out,"file",registration->info.source.file);
        if(registration->info.source.line) attribute(out,"line",std::to_string(registration->info.source.line));
    }
    out += "><failure";
    attribute(out, "message", message);
    out += '>';
    escape(out, registration ? detail::registration_details(*registration,message) : std::string(message));
    out += "</failure></testcase>\n";
}

} // namespace

std::string detail::format_junit_report_named(const RunResult& result,const std::vector<std::string>& names) {
    std::vector<Suite> suites;
    for (const auto& test : result.tests) {
        std::size_t i = 0;
        while (i < suites.size() && suites[i].name != test.info.suite) ++i;
        if (i == suites.size()) suites.push_back({test.info.suite, {}, {}});
        suites[i].tests.push_back(&test);
        suites[i].counts.add(test);
    }
    Counts total;
    for (const auto& test : result.tests) total.add(test);
    const bool run_error = !result.error.empty() &&
                           !(result.cancelled && result.error == "test run cancelled");
    const auto run_errors = result.registration_issues.size() +
                            static_cast<std::size_t>(run_error) +
                            static_cast<std::size_t>(result.cancelled);
    total.tests += run_errors;
    total.failures += run_errors;
    total.ns = result.elapsed_ns;
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuites";
    counts(out, total);
    out += ">\n";
    for (const auto& suite : suites) {
        out += "  <testsuite";
        attribute(out, "name", suite.name);
        counts(out, suite.counts);
        out += ">\n";
        for (const auto* test : suite.tests) {
            const auto index=static_cast<std::size_t>(test-result.tests.data());
            write_case(out,*test,result.repeat>1,names.empty()?std::string_view{}:std::string_view(names.at(index)));
        }
        out += "  </testsuite>\n";
    }
    if (run_errors) {
        out += "  <testsuite name=\"cx::test\"";
        counts(out, Counts{run_errors, run_errors, 0, 0});
        out += ">\n";
        std::map<std::string,std::size_t> label_counts;
        for (const auto& issue : result.registration_issues) {
            const auto label = registration_label(issue.info);
            if (!label.empty()) ++label_counts[xml_key(label)];
        }
        std::map<std::string,std::size_t> registration_cases;
        for (const auto& issue : result.registration_issues) {
            auto label = registration_label(issue.info);
            if (label.empty() || label_counts.at(xml_key(label)) != 1)
                label = detail::registration_case_name(issue, registration_cases);
            run_failure(out, label,
                        issue.message.empty() ? "Registration failed" : issue.message,&issue);
        }
        if (run_error) run_failure(out, "run", result.error);
        if (result.cancelled) run_failure(out, "cancelled", "Run cancelled");
        out += "  </testsuite>\n";
    }
    out += "</testsuites>\n";
    return out;
}

std::string format_junit_report(const RunResult& result) {
    return detail::format_junit_report_named(result,{});
}
} // namespace cx::test
