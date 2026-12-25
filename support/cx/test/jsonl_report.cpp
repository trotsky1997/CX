// SPDX-License-Identifier: Apache-2.0
#include <cx/test/jsonl_report.hpp>
#include <cx/test/merge.hpp>

#include <cstdint>
#include <string_view>

namespace cx::test {
namespace {

std::string_view status_name(Status value) {
    switch (value) {
    case Status::passed: return "passed";
    case Status::failed: return "failed";
    case Status::skipped: return "skipped";
    }
    return "unknown";
}

std::string_view phase_name(Phase value) {
    switch (value) {
    case Phase::construction: return "construction";
    case Phase::setup: return "setup";
    case Phase::body: return "body";
    case Phase::teardown: return "teardown";
    }
    return "unknown";
}

std::string_view kind_name(EventKind value) {
    switch (value) {
    case EventKind::assertion: return "assertion";
    case EventKind::exception: return "exception";
    case EventKind::skip: return "skip";
    }
    return "unknown";
}

// Read at most the remaining input. A malformed sequence consumes one byte.
std::uint32_t read_scalar(std::string_view input, std::size_t& pos) {
    const auto first = static_cast<unsigned char>(input[pos++]);
    if (first < 0x80) return first;
    const unsigned length = first >= 0xC2 && first <= 0xDF ? 2 :
                            first >= 0xE0 && first <= 0xEF ? 3 :
                            first >= 0xF0 && first <= 0xF4 ? 4 : 0;
    if (!length || input.size() - pos < length - 1) return 0xFFFD;
    std::uint32_t cp = first & (0x7Fu >> length);
    for (unsigned k = 0; k < length - 1; ++k) {
        const auto byte = static_cast<unsigned char>(input[pos + k]);
        if ((byte & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (byte & 0x3F);
    }
    if ((length == 3 && cp < 0x800) || (length == 4 && cp < 0x10000) ||
        (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return 0xFFFD;
    pos += length - 1;
    return cp;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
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

void json_string(std::string& out, std::string_view input) {
    constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (std::size_t pos = 0; pos < input.size();) {
        const auto cp = read_scalar(input, pos);
        if (cp == '"' || cp == '\\') {
            out += '\\';
            out += static_cast<char>(cp);
        } else if (cp < 0x20) {
            out += "\\u00";
            out += hex[cp >> 4];
            out += hex[cp & 15];
        } else {
            append_utf8(out, cp);
        }
    }
    out += '"';
}

const char* boolean(bool value) { return value ? "true" : "false"; }

template<class T> void number(std::string& out, T value) {
    out += std::to_string(value);
}

void location(std::string& out, const SourceLocation& source) {
    out += "{\"file\":";
    json_string(out, source.file);
    out += ",\"function\":";
    json_string(out, source.function);
    out += ",\"line\":";
    number(out, source.line);
    out += ",\"column\":";
    number(out, source.column);
    out += '}';
}

void info(std::string& out, const TestInfo& test) {
    out += "{\"suite\":";
    json_string(out, test.suite);
    out += ",\"name\":";
    json_string(out, test.name);
    out += ",\"id\":";
    json_string(out, test.id);
    out += ",\"source\":";
    location(out, test.source);
    out += ",\"tags\":[";
    bool comma = false;
    for (const auto& tag : test.tags) {
        if (comma) out += ',';
        comma = true;
        json_string(out, tag);
    }
    out += "]}";
}

void byte_array(std::string& out, std::string_view bytes) {
    out += '[';
    bool comma = false;
    for (unsigned char byte : bytes) {
        if (comma) out += ',';
        comma = true;
        number(out, static_cast<unsigned>(byte));
    }
    out += ']';
}

void output(std::string& out, const TestOutput& captured) {
    out += "{\"stdout\":";
    json_string(out, captured.stdout_bytes);
    out += ",\"stderr\":";
    json_string(out, captured.stderr_bytes);
    out += ",\"stdout_bytes\":";
    byte_array(out, captured.stdout_bytes);
    out += ",\"stderr_bytes\":";
    byte_array(out, captured.stderr_bytes);
    out += ",\"stdout_truncated\":";
    out += boolean(captured.stdout_truncated);
    out += ",\"stderr_truncated\":";
    out += boolean(captured.stderr_truncated);
    out += '}';
}

// The index identifies the position in RunResult::tests, including repeats.
void record_prefix(std::string& out, std::string_view type, std::size_t index) {
    out += "{\"type\":";
    json_string(out, type);
    out += ",\"test_index\":";
    number(out, index);
}

void test_record(std::string& out, const TestResult& test, std::size_t index) {
    record_prefix(out, "test", index);
    out += ",\"info\":";
    info(out, test.info);
    out += ",\"repetition\":";
    number(out, test.repetition);
    out += ",\"elapsed_ns\":";
    number(out, test.elapsed_ns);
    out += ",\"status\":";
    json_string(out, status_name(test.status));
    out += ",\"setup_started\":";
    out += boolean(test.setup_started);
    out += ",\"setup_completed\":";
    out += boolean(test.setup_completed);
    out += ",\"body_started\":";
    out += boolean(test.body_started);
    out += ",\"body_completed\":";
    out += boolean(test.body_completed);
    out += ",\"teardown_started\":";
    out += boolean(test.teardown_started);
    out += ",\"teardown_completed\":";
    out += boolean(test.teardown_completed);
    if (test.output) {
        out += ",\"output\":";
        output(out, *test.output);
    }
    out += "}\n";
}

void event_record(std::string& out, const Event& event, std::size_t test_index,
                  std::size_t event_index) {
    record_prefix(out, "event", test_index);
    out += ",\"event_index\":";
    number(out, event_index);
    out += ",\"kind\":";
    json_string(out, kind_name(event.kind));
    out += ",\"phase\":";
    json_string(out, phase_name(event.phase));
    out += ",\"source\":";
    location(out, event.source);
    out += ",\"expression\":";
    json_string(out, event.expression);
    out += ",\"message\":";
    json_string(out, event.message);
    out += ",\"passed\":";
    out += boolean(event.passed);
    out += ",\"fatal\":";
    out += boolean(event.fatal);
    out += "}\n";
}

std::string render_jsonl(const RunResult& result,const AggregateResult* aggregate) {
    std::string out;
    for (std::size_t i = 0; i < result.tests.size(); ++i) {
        const auto& test = result.tests[i];
        test_record(out, test, i);
        for (std::size_t j = 0; j < test.events.size(); ++j)
            event_record(out, test.events[j], i, j);
    }
    for (const auto& issue : result.registration_issues) {
        out += "{\"type\":\"registration_issue\",\"info\":";
        info(out, issue.info);
        out += ",\"message\":";
        json_string(out, issue.message);
        out += ",\"previous_source\":";
        location(out, issue.previous_source);
        out += "}\n";
    }
    if(aggregate) {
        // These ranges refer to the unchanged global test_index sequence.
        // Empty shards retain their ordinal and zero-width range.
        for(std::size_t index=0; index<aggregate->shard_ranges.size(); ++index) {
            const auto& shard=aggregate->shard_ranges[index];
            out += "{\"type\":\"shard\",\"shard_index\":";
            number(out,index);
            out += ",\"label\":";
            json_string(out,aggregate->shard_labels.at(index));
            out += ",\"test_begin\":";
            number(out,shard.test_begin);
            out += ",\"test_count\":";
            number(out,shard.test_count);
            if(shard.seed) {
                out += ",\"seed\":";
                number(out,*shard.seed);
            }
            if(shard.cancelled) out += ",\"cancelled\":true";
            out += "}\n";
        }
    }
    out += "{\"type\":\"run\",\"selected\":";
    number(out, result.selected);
    out += ",\"repeat\":";
    number(out, result.repeat);
    out += ",\"passed\":";
    number(out, result.passed);
    out += ",\"failed\":";
    number(out, result.failed);
    out += ",\"skipped\":";
    number(out, result.skipped);
    out += ",\"elapsed_ns\":";
    number(out, result.elapsed_ns);
    if (result.seed) {
        out += ",\"seed\":";
        number(out, *result.seed);
    }
    out += ",\"cancelled\":";
    out += boolean(result.cancelled);
    out += ",\"ok\":";
    out += boolean(result.ok());
    out += ",\"exit_code\":";
    number(out, result.exit_code());
    out += ",\"error\":";
    json_string(out, result.error);
    out += "}\n";
    return out;
}

} // namespace

std::string format_jsonl_report(const RunResult& result) {
    return render_jsonl(result,nullptr);
}

std::string detail::format_aggregate_jsonl_report(const AggregateResult& result) {
    return render_jsonl(result.result,&result);
}

} // namespace cx::test
