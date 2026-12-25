// SPDX-License-Identifier: Apache-2.0
#include <cx/test/report.hpp>
#include <cx/test/merge.hpp>
#include <cx/test/junit_report.hpp>
#include <cx/test/tap_report.hpp>
#include <cx/test/jsonl_report.hpp>
#include <cx/test/detail/registration_report.hpp>

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace cx::test {
namespace {

std::string_view name(Status value) {
    switch (value) {
    case Status::passed: return "passed";
    case Status::failed: return "failed";
    case Status::skipped: return "skipped";
    }
    return "unknown";
}

std::string_view name(Phase value) {
    switch (value) {
    case Phase::construction: return "construction";
    case Phase::setup: return "setup";
    case Phase::body: return "body";
    case Phase::teardown: return "teardown";
    }
    return "unknown";
}

std::string_view name(EventKind value) {
    switch (value) {
    case EventKind::assertion: return "assertion";
    case EventKind::exception: return "exception";
    case EventKind::skip: return "skip";
    }
    return "unknown";
}

// Decode one Unicode scalar. On error consume exactly one byte.
std::uint32_t scalar(std::string_view s, std::size_t& i) {
    auto byte = [&](std::size_t p) { return static_cast<unsigned char>(s[p]); };
    const auto first = byte(i++);
    if (first < 0x80) return first;
    unsigned n = first >= 0xC2 && first <= 0xDF ? 2 :
                 first >= 0xE0 && first <= 0xEF ? 3 :
                 first >= 0xF0 && first <= 0xF4 ? 4 : 0;
    if (!n || s.size() - (i - 1) < n) return 0xFFFD;
    std::uint32_t cp = first & (0x7Fu >> n);
    for (unsigned k = 1; k < n; ++k) {
        const auto b = byte(i + k - 1);
        if ((b & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (b & 0x3F);
    }
    if ((n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) ||
        (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return 0xFFFD;
    i += n - 1;
    return cp;
}

void utf8(std::string& out, std::uint32_t cp) {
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

void byte_array(std::string& out,std::string_view bytes) {
    out += '[';
    bool first = true;
    for(unsigned char byte : bytes) {
        if(!first) out += ',';
        first = false;
        out += std::to_string(static_cast<unsigned>(byte));
    }
    out += ']';
}

void json_string(std::string& out, std::string_view s, bool display_line = false) {
    constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (std::size_t i = 0; i < s.size();) {
        auto cp = scalar(s, i);
        if (cp == '"' || cp == '\\') {
            out += '\\';
            out += static_cast<char>(cp);
        } else if (cp < 0x20 || (display_line && ((cp >= 0x7f && cp <= 0x9f) || cp == 0x2028 || cp == 0x2029))) {
            out += "\\u";
            out += hex[(cp >> 12) & 15];
            out += hex[(cp >> 8) & 15];
            out += hex[(cp >> 4) & 15];
            out += hex[cp & 15];
        } else utf8(out, cp);
    }
    out += '"';
}

// Safe for both XML attributes and element text. Character references preserve
// whitespace in attributes and carriage returns in text.
void xml_string(std::string& out, std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        auto cp = scalar(s, i);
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
            utf8(out, cp);
        }
    }
}

const char* boolean(bool b) { return b ? "true" : "false"; }

template<class T> void number(std::string& out, T n) { out += std::to_string(n); }

template<class T> void identifier(std::string& out, const T& id) {
    if constexpr (std::is_integral_v<T>) number(out, id);
    else json_string(out, id);
}

template<class Location> void location(std::string& out, const Location& loc) {
    out += "{\"file\":";
    json_string(out, loc.file);
    out += ",\"function\":";
    json_string(out, loc.function);
    out += ",\"line\":";
    number(out, loc.line);
    out += ",\"column\":";
    number(out, loc.column);
    out += '}';
}

template<class T> void optional_location(std::string& out, const T& loc) {
    if constexpr (requires { loc.has_value(); }) {
        if (loc) location(out, *loc);
        else out += "null";
    } else location(out, loc);
}

void info(std::string& out, const TestInfo& t) {
    out += "{\"suite\":";
    json_string(out, t.suite);
    out += ",\"name\":";
    json_string(out, t.name);
    out += ",\"id\":";
    identifier(out, t.id);
    out += ",\"source\":";
    location(out, t.source);
    out += ",\"tags\":[";
    bool comma = false;
    for (const auto& tag : t.tags) {
        if (comma) out += ',';
        comma = true;
        json_string(out, tag);
    }
    out += "]}";
}

void event(std::string& out, const Event& e) {
    out += "{\"kind\":";
    json_string(out, name(e.kind));
    out += ",\"phase\":";
    json_string(out, name(e.phase));
    out += ",\"source\":";
    location(out, e.source);
    out += ",\"expression\":";
    json_string(out, e.expression);
    out += ",\"message\":";
    json_string(out, e.message);
    out += ",\"passed\":";
    out += boolean(e.passed);
    out += ",\"fatal\":";
    out += boolean(e.fatal);
    out += '}';
}

std::string json(const RunResult& r) {
    std::string out = "{\"selected\":";
    number(out, r.selected);
    out += ",\"repeat\":";
    number(out, r.repeat);
    out += ",\"passed\":";
    number(out, r.passed);
    out += ",\"failed\":";
    number(out, r.failed);
    out += ",\"skipped\":";
    number(out, r.skipped);
    out += ",\"elapsed_ns\":";
    number(out,r.elapsed_ns);
    if (r.seed) { out += ",\"seed\":"; number(out,*r.seed); }
    out += ",\"cancelled\":";
    out += boolean(r.cancelled);
    out += ",\"ok\":";
    out += boolean(r.ok());
    out += ",\"exit_code\":";
    number(out, r.exit_code());
    out += ",\"error\":";
    json_string(out, r.error);
    out += ",\"tests\":[";
    bool comma = false;
    for (const auto& t : r.tests) {
        if (comma) out += ',';
        comma = true;
        out += "{\"info\":";
        info(out, t.info);
        out += ",\"repetition\":";
        number(out, t.repetition);
        out += ",\"elapsed_ns\":";
        number(out,t.elapsed_ns);
        if(t.output) {
            out += ",\"output\":{\"stdout\":"; json_string(out,t.output->stdout_bytes);
            out += ",\"stderr\":"; json_string(out,t.output->stderr_bytes);
            out += ",\"stdout_bytes\":"; byte_array(out,t.output->stdout_bytes);
            out += ",\"stderr_bytes\":"; byte_array(out,t.output->stderr_bytes);
            out += ",\"stdout_truncated\":"; out += boolean(t.output->stdout_truncated);
            out += ",\"stderr_truncated\":"; out += boolean(t.output->stderr_truncated);
            out += '}';
        }
        out += ",\"status\":";
        json_string(out, name(t.status));
        out += ",\"setup_started\":"; out += boolean(t.setup_started);
        out += ",\"setup_completed\":";
        out += boolean(t.setup_completed);
        out += ",\"body_started\":";
        out += boolean(t.body_started);
        out += ",\"body_completed\":"; out += boolean(t.body_completed);
        out += ",\"teardown_started\":";
        out += boolean(t.teardown_started);
        out += ",\"teardown_completed\":";
        out += boolean(t.teardown_completed);
        out += ",\"events\":[";
        bool next = false;
        for (const auto& e : t.events) {
            if (next) out += ',';
            next = true;
            event(out, e);
        }
        out += "]}";
    }
    out += "],\"registration_issues\":[";
    comma = false;
    for (const auto& issue : r.registration_issues) {
        if (comma) out += ',';
        comma = true;
        out += "{\"info\":";
        info(out, issue.info);
        out += ",\"message\":";
        json_string(out, issue.message);
        out += ",\"previous_source\":";
        optional_location(out, issue.previous_source);
        out += '}';
    }
    out += "]}";
    return out;
}

std::string event_text(const Event& e) {
    std::string s(name(e.phase));
    s += "/";
    s += name(e.kind);
    s += " at ";
    s += e.source.file;
    s += ':';
    s += std::to_string(e.source.line);
    if (!e.expression.empty()) { s += " "; s += e.expression; }
    if (!e.message.empty()) { s += ": "; s += e.message; }
    if (e.kind == EventKind::assertion && !e.passed) s += e.fatal ? " [fatal]" : " [nonfatal]";
    return s;
}

void attribute(std::string& out, std::string_view key, std::string_view value) {
    out += ' ';
    out += key;
    out += "=\"";
    xml_string(out, value);
    out += '"';
}

std::string seconds(std::uint64_t nanos) {
    auto fraction=std::to_string(nanos%1000000000u);
    return std::to_string(nanos/1000000000u)+"."+std::string(9-fraction.size(),'0')+fraction;
}

std::string junit(const RunResult& r,const std::vector<std::string>& names={}) {
    std::size_t failures = 0, skipped = 0;
    for (const auto& t : r.tests) {
        failures += t.status == Status::failed;
        skipped += t.status == Status::skipped;
    }
    const bool independent_error = !r.error.empty() &&
                                   (!r.cancelled || r.error != "test run cancelled");
    const auto errors = r.registration_issues.size() +
                        static_cast<std::size_t>(independent_error) +
                        static_cast<std::size_t>(r.cancelled);
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuite";
    attribute(out, "name", "cx-test");
    attribute(out, "tests", std::to_string(r.tests.size() + errors));
    attribute(out, "failures", std::to_string(failures));
    attribute(out, "skipped", std::to_string(skipped));
    attribute(out, "errors", std::to_string(errors));
    attribute(out,"time",seconds(r.elapsed_ns));
    out += ">\n";
    std::size_t case_index=0;
    for (const auto& t : r.tests) {
        out += "  <testcase";
        attribute(out, "classname", t.info.suite);
        // CI readers may deduplicate names. A repeated record's identity
        // includes the canonical stable ID and its own repetition.
        if (!names.empty() && !names.at(case_index).empty()) attribute(out,"name",names.at(case_index));
        else attribute(out, "name", r.repeat>1 ? stable_id(t.info.suite,t.info.name)+"#"+std::to_string(t.repetition)
                                           : t.info.name);
        ++case_index;
        attribute(out,"time",seconds(t.elapsed_ns));
        if (!t.info.source.file.empty()) attribute(out,"file",t.info.source.file);
        out += '>';
        if (t.status == Status::failed || t.status == Status::skipped) {
            const bool skip = t.status == Status::skipped;
            std::string detail;
            for (const auto& e : t.events) {
                if (skip ? e.kind != EventKind::skip :
                    (e.kind == EventKind::skip || (e.kind == EventKind::assertion && e.passed))) continue;
                if (!detail.empty()) detail += '\n';
                detail += event_text(e);
            }
            if (detail.empty()) detail = skip ? "Skipped" : "Test failed";
            out += skip ? "<skipped" : "<failure";
            attribute(out, "message", detail);
            out += '>';
            xml_string(out, detail);
            out += skip ? "</skipped>" : "</failure>";
        }
        if(t.output) {
            out += "<system-out>";
            xml_string(out,t.output->stdout_bytes);
            if(t.output->stdout_truncated) out += "&#10;[truncated]";
            out += "</system-out><system-err>";
            xml_string(out,t.output->stderr_bytes);
            if(t.output->stderr_truncated) out += "&#10;[truncated]";
            out += "</system-err>";
        }
        out += "</testcase>\n";
    }
    std::map<std::string,std::size_t> registration_cases;
    for (const auto& issue : r.registration_issues) {
        out += "  <testcase";
        attribute(out, "classname", "cx-test.registration");
        attribute(out, "name", detail::registration_case_name(issue,registration_cases));
        if (!issue.info.source.file.empty()) attribute(out, "file", issue.info.source.file);
        if (issue.info.source.line) attribute(out, "line", std::to_string(issue.info.source.line));
        out += "><error";
        attribute(out, "message", issue.message);
        out += ">";
        xml_string(out, detail::registration_details(issue,issue.message));
        out += "</error></testcase>\n";
    }
    if (independent_error) {
        out += "  <testcase classname=\"cx-test\" name=\"run\"><error";
        attribute(out, "message", r.error);
        out += '>';
        xml_string(out, r.error);
        out += "</error></testcase>\n";
    }
    if (r.cancelled)
        out += "  <testcase classname=\"cx-test\" name=\"cancelled\"><error message=\"Run cancelled\">Run cancelled</error></testcase>\n";
    out += "</testsuite>\n";
    return out;
}

std::string human(const RunResult& r) {
    std::string out;
    for (const auto& t : r.tests) {
        out += name(t.status);
        out += " ";
        out += t.info.suite;
        out += ".";
        out += t.info.name;
        out += " [";
        number(out, t.repetition);
        out += "] ";
        number(out,t.elapsed_ns);
        out += " ns";
        if (!t.info.id.empty()) { out += " id="; json_string(out,t.info.id); }
        out += '\n';
        if(t.output) {
            out += "  stdout: "; json_string(out,t.output->stdout_bytes);
            if(t.output->stdout_truncated) out += " [truncated]";
            out += "\n  stderr: "; json_string(out,t.output->stderr_bytes);
            if(t.output->stderr_truncated) out += " [truncated]";
            out += '\n';
        }
        for (const auto& e : t.events) {
            if (e.kind == EventKind::assertion && e.passed) continue;
            out += "  ";
            out += event_text(e);
            out += '\n';
        }
    }
    for (const auto& issue : r.registration_issues) {
        const auto field = [&](std::string_view value) {
            json_string(out,detail::registration_field(value),true);
        };
        out += "registration: id=";
        field(detail::registration_identity(issue));
        out += " suite=";
        field(issue.info.suite);
        out += " name=";
        field(issue.info.name);
        out += " message=";
        field(issue.message);
        out += '\n';
        const auto source = [&](std::string_view label,const SourceLocation& loc) {
            if(!detail::registration_source_known(loc)) return;
            out += "  ";
            out += label;
            out += ": file=";
            field(loc.file);
            out += " line=";
            number(out,loc.line);
            out += " column=";
            number(out,loc.column);
            out += " function=";
            field(loc.function);
            out += '\n';
        };
        source("source",issue.info.source);
        source("previous source",issue.previous_source);
    }
    if (!r.error.empty() && (!r.cancelled || r.error != "test run cancelled")) {
        out += "error: "; out += r.error; out += '\n';
    }
    if (r.cancelled) out += "Run cancelled\n";
    if (r.seed) { out += "seed: "; number(out,*r.seed); out += '\n'; }
    out += "run elapsed: "; number(out,r.elapsed_ns); out += " ns\n";
    number(out, r.passed);
    out += " passed, ";
    number(out, r.failed);
    out += " failed, ";
    number(out, r.skipped);
    out += " skipped\n";
    return out;
}

} // namespace

std::string format_report(const RunResult& result, ReportFormat format) {
    switch (format) {
    case ReportFormat::human: return human(result);
    case ReportFormat::json: return json(result);
    case ReportFormat::junit: return junit(result);
    case ReportFormat::junit_suites: return format_junit_report(result);
    case ReportFormat::tap: return format_tap_report(result);
    case ReportFormat::jsonl: return format_jsonl_report(result);
    }
    return {};
}

std::string AggregateResult::format(ReportFormat format) const {
    if (format == ReportFormat::junit || format == ReportFormat::junit_suites) {
        // Only XML display names require shard identity. Preserve raw stable
        // test IDs and actual local repetition values in the RunResult.
        std::vector<std::string> names(result.tests.size());
        for (std::size_t i=0; i<shard_ranges.size(); ++i) {
            const auto& shard=shard_ranges[i];
            for (std::size_t j=0;j<shard.test_count;++j) {
                const auto index=shard.test_begin+j;
                const auto& test=result.tests.at(index);
                names.at(index)=stable_id(test.info.suite,test.info.name)+"#"+
                    std::to_string(test.repetition)+"@shard"+std::to_string(i);
            }
        }
        return format == ReportFormat::junit ? junit(result,names)
                                              : detail::format_junit_report_named(result,names);
    }
    if (format == ReportFormat::jsonl) return detail::format_aggregate_jsonl_report(*this);
    if (format != ReportFormat::json) return format_report(result, format);
    auto out = json(result);
    out.pop_back();
    out += ",\"shards\":[";
    for (std::size_t i = 0; i < shard_ranges.size(); ++i) {
        if (i) out += ',';
        const auto& shard = shard_ranges[i];
        out += "{\"label\":";
        json_string(out, shard_labels.at(i));
        out += ",\"test_begin\":";
        number(out, shard.test_begin);
        out += ",\"test_count\":";
        number(out, shard.test_count);
        if (shard.seed) { out += ",\"seed\":"; number(out, *shard.seed); }
        if (shard.cancelled) out += ",\"cancelled\":true";
        out += '}';
    }
    out += "]}";
    return out;
}

} // namespace cx::test
