// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/json_reader.hpp>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace cx::logging {
namespace {
using Code = JsonReaderErrorCode;

enum class Kind { null_value, boolean, number, string, array, object };
struct Value {
    Kind kind = Kind::null_value;
    std::size_t offset = 0;
    std::string text;
    std::vector<Value> children;
    std::vector<std::string> keys;
};

class Parser {
    std::string_view input_;
    const JsonReaderOptions& options_;
    std::size_t line_;
    std::size_t pos_ = 0;

    [[noreturn]] void fail(Code code, std::string message, std::size_t at) const {
        throw JsonReaderError{code, line_, at, std::move(message)};
    }
    [[noreturn]] void fail(Code code, std::string message) const {
        fail(code, std::move(message), pos_);
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    void space() {
        while (pos_ < input_.size()) {
            char c = input_[pos_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++pos_;
        }
    }
    bool take(char c) {
        if (pos_ < input_.size() && input_[pos_] == c) { ++pos_; return true; }
        return false;
    }
    void need(char c) {
        if (!take(c)) fail(pos_ == input_.size() ? Code::truncated : Code::syntax,
                           "Expected JSON delimiter");
    }
    void literal(std::string_view word) {
        for (char c : word) {
            if (pos_ == input_.size()) fail(Code::truncated, "Incomplete JSON literal");
            if (input_[pos_] != c) fail(Code::syntax, "Invalid JSON literal");
            ++pos_;
        }
    }
    unsigned hex_unit() {
        unsigned n = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ == input_.size()) fail(Code::truncated, "Incomplete Unicode escape");
            char c = input_[pos_++];
            unsigned d;
            if (c >= '0' && c <= '9') d = unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') d = unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = unsigned(c - 'A' + 10);
            else fail(Code::syntax, "Invalid Unicode escape", pos_ - 1);
            n = (n << 4u) | d;
        }
        return n;
    }
    static void append_scalar(std::string& out, unsigned n) {
        if (n < 0x80) out += static_cast<char>(n);
        else if (n < 0x800) {
            out += static_cast<char>(0xc0u | (n >> 6u));
            out += static_cast<char>(0x80u | (n & 63u));
        } else if (n < 0x10000) {
            out += static_cast<char>(0xe0u | (n >> 12u));
            out += static_cast<char>(0x80u | ((n >> 6u) & 63u));
            out += static_cast<char>(0x80u | (n & 63u));
        } else {
            out += static_cast<char>(0xf0u | (n >> 18u));
            out += static_cast<char>(0x80u | ((n >> 12u) & 63u));
            out += static_cast<char>(0x80u | ((n >> 6u) & 63u));
            out += static_cast<char>(0x80u | (n & 63u));
        }
    }
    std::string string_value() {
        need('"');
        std::string out;
        while (pos_ < input_.size()) {
            auto c = static_cast<unsigned char>(input_[pos_++]);
            if (c == '"') return out;
            if (c < 0x20) fail(Code::syntax, "Control character in string", pos_ - 1);
            if (c == '\\') {
                if (pos_ == input_.size()) fail(Code::truncated, "Incomplete escape");
                char e = input_[pos_++];
                switch (e) {
                case '"': case '\\': case '/': out += e; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned n = hex_unit();
                    if (n >= 0xd800 && n <= 0xdbff) {
                        need('\\'); need('u');
                        unsigned low = hex_unit();
                        if (low < 0xdc00 || low > 0xdfff) fail(Code::syntax, "Invalid surrogate pair");
                        n = 0x10000u + ((n - 0xd800u) << 10u) + (low - 0xdc00u);
                    } else if (n >= 0xdc00 && n <= 0xdfff) fail(Code::syntax, "Unpaired surrogate");
                    append_scalar(out, n);
                    break;
                }
                default: fail(Code::syntax, "Invalid string escape", pos_ - 1);
                }
            } else if (c < 0x80) out += static_cast<char>(c);
            else {
                unsigned count = c >= 0xc2 && c <= 0xdf ? 2u :
                                 c >= 0xe0 && c <= 0xef ? 3u :
                                 c >= 0xf0 && c <= 0xf4 ? 4u : 0u;
                if (!count) fail(Code::syntax, "Invalid UTF-8", pos_ - 1);
                if (input_.size() - pos_ < count - 1) fail(Code::truncated, "Incomplete UTF-8");
                unsigned n = c & (0x7fu >> count);
                std::size_t start = pos_ - 1;
                for (unsigned i = 1; i < count; ++i) {
                    auto b = static_cast<unsigned char>(input_[pos_++]);
                    if ((b & 0xc0u) != 0x80u) fail(Code::syntax, "Invalid UTF-8", pos_ - 1);
                    n = (n << 6u) | (b & 63u);
                }
                if ((count == 2 && n < 0x80) || (count == 3 && n < 0x800) ||
                    (count == 4 && n < 0x10000) || n > 0x10ffff ||
                    (n >= 0xd800 && n <= 0xdfff)) fail(Code::syntax, "Invalid UTF-8", start);
                out.append(input_.substr(start, count));
            }
        }
        fail(Code::truncated, "Unterminated string");
    }
    void digits() {
        if (pos_ == input_.size()) fail(Code::truncated, "Incomplete number");
        if (!digit(input_[pos_])) fail(Code::syntax, "Expected digit");
        while (pos_ < input_.size() && digit(input_[pos_])) ++pos_;
    }
    void number() {
        take('-');
        if (!take('0')) digits();
        if (take('.')) digits();
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            digits();
        }
    }
    Value value(std::size_t depth) {
        space();
        if (depth > options_.max_depth || depth > 256)
            fail(Code::limit, "JSON nesting limit exceeded");
        if (pos_ == input_.size()) fail(Code::truncated, "Expected JSON value");
        Value v;
        v.offset = pos_;
        char c = input_[pos_];
        if (c == '"') { v.kind = Kind::string; v.text = string_value(); }
        else if (c == 'n') { literal("null"); }
        else if (c == 't' || c == 'f') {
            v.kind = Kind::boolean;
            v.text = c == 't' ? "true" : "false";
            literal(v.text);
        } else if (c == '-' || digit(c)) {
            v.kind = Kind::number;
            number();
            v.text = input_.substr(v.offset, pos_ - v.offset);
        } else if (c == '[' || c == '{') {
            bool object = c == '{';
            v.kind = object ? Kind::object : Kind::array;
            ++pos_;
            space();
            char end = object ? '}' : ']';
            if (take(end)) return v;
            for (;;) {
                space();
                if (object) {
                    std::size_t key_at = pos_;
                    std::string key = string_value();
                    for (const auto& existing : v.keys)
                        if (existing == key) fail(Code::duplicate_field, "Duplicate object member", key_at);
                    v.keys.push_back(std::move(key));
                    space(); need(':');
                }
                v.children.push_back(value(depth + 1));
                space();
                if (take(end)) break;
                need(',');
            }
        } else fail(Code::syntax, "Unexpected JSON token");
        return v;
    }
    void require(const Value& v, Kind kind) const {
        if (v.kind != kind) fail(Code::schema, "Unexpected JSON value type", v.offset);
    }
    const Value& member(const Value& obj, std::string_view key) const {
        require(obj, Kind::object);
        for (std::size_t i = 0; i < obj.keys.size(); ++i)
            if (obj.keys[i] == key) return obj.children[i];
        fail(Code::schema, "Missing required member: " + std::string(key), obj.offset);
    }
    void keys(const Value& obj, std::initializer_list<std::string_view> allowed) const {
        require(obj, Kind::object);
        if (options_.ignore_unknown_fields) return;
        for (const auto& key : obj.keys) {
            bool found = false;
            for (auto name : allowed) if (key == name) { found = true; break; }
            if (!found) fail(Code::unknown_field, "Unknown object member: " + key, obj.offset);
        }
    }
    template<class T> T integer(const Value& v) const {
        require(v, Kind::number);
        T n{};
        auto r = std::from_chars(v.text.data(), v.text.data() + v.text.size(), n);
        if (r.ec != std::errc{} || r.ptr != v.text.data() + v.text.size())
            fail(Code::schema, "Invalid or out-of-range integer", v.offset);
        return n;
    }
    const std::string& string(const Value& v) const {
        require(v, Kind::string);
        return v.text;
    }
    FieldValue field_value(const Value& obj) const {
        const auto& type = string(member(obj, "type"));
        const auto& v = member(obj, "value");
        if (type == "null") { require(v, Kind::null_value); return std::monostate{}; }
        if (type == "bool") { require(v, Kind::boolean); return v.text == "true"; }
        if (type == "int64") return integer<std::int64_t>(v);
        if (type == "uint64") return integer<std::uint64_t>(v);
        if (type == "string") return string(v);
        if (type == "double") {
            if (v.kind == Kind::string) {
                if (v.text == "NaN") return std::numeric_limits<double>::quiet_NaN();
                if (v.text == "Infinity") return std::numeric_limits<double>::infinity();
                if (v.text == "-Infinity") return -std::numeric_limits<double>::infinity();
                fail(Code::schema, "Invalid nonfinite double", v.offset);
            }
            require(v, Kind::number);
            double n{};
            auto r = std::from_chars(v.text.data(), v.text.data() + v.text.size(), n);
            if (r.ec != std::errc{} || r.ptr != v.text.data() + v.text.size() || !std::isfinite(n))
                fail(Code::schema, "Invalid or out-of-range double", v.offset);
            return n;
        }
        fail(Code::schema, "Unknown field type", member(obj, "type").offset);
    }
    void size_limit(const Value& v, std::size_t size, std::size_t limit) const {
        if (size > limit) fail(Code::limit, "Event size limit exceeded", v.offset);
    }
public:
    Parser(std::string_view input, const JsonReaderOptions& options, std::size_t line)
        : input_(input), options_(options), line_(line) {}

    Event parse() {
        if (input_.size() > options_.max_line_bytes) fail(Code::limit, "Line byte limit exceeded", 0);
        space();
        if (pos_ == input_.size()) fail(Code::empty, "Empty log record");
        Value root = value(0);
        space();
        if (pos_ != input_.size()) fail(Code::syntax, "Trailing data after log record");
        keys(root, {"timestamp_ms", "sequence", "level", "category", "message", "source", "fields"});
        Event event{};
        const auto& timestamp = member(root, "timestamp_ms");
        auto ms = integer<std::int64_t>(timestamp);
        using Clock = std::chrono::system_clock;
        using Millis = std::chrono::milliseconds;
        const auto min_ms = std::chrono::ceil<Millis>(Clock::duration::min()).count();
        const auto max_ms = std::chrono::floor<Millis>(Clock::duration::max()).count();
        if (ms < min_ms || ms > max_ms) fail(Code::schema, "Timestamp outside system clock range", timestamp.offset);
        event.time = Clock::time_point{std::chrono::duration_cast<Clock::duration>(Millis{ms})};
        event.sequence = integer<std::uint64_t>(member(root, "sequence"));
        const auto& level = member(root, "level");
        const auto& name = string(level);
        bool found = false;
        for (Level l : {Level::trace, Level::debug, Level::info, Level::warn,
                        Level::error, Level::fatal, Level::off}) {
            if (level_name(l) == name) { event.level = l; found = true; break; }
        }
        if (!found) fail(Code::schema, "Unknown log level", level.offset);
        const auto& category = member(root, "category");
        const auto& message = member(root, "message");
        event.category = string(category);
        event.message = string(message);
        size_limit(category, event.category.size(), options_.event_limits.max_category_bytes);
        size_limit(message, event.message.size(), options_.event_limits.max_message_bytes);
        const auto& source = member(root, "source");
        keys(source, {"file", "function", "line", "column"});
        const auto& file = member(source, "file");
        const auto& function = member(source, "function");
        event.source.file = string(file);
        event.source.function = string(function);
        size_limit(file, event.source.file.size(), options_.event_limits.max_source_bytes);
        size_limit(function, event.source.function.size(), options_.event_limits.max_source_bytes);
        event.source.line = integer<std::uint_least32_t>(member(source, "line"));
        event.source.column = integer<std::uint_least32_t>(member(source, "column"));
        const auto& fields = member(root, "fields");
        require(fields, Kind::array);
        size_limit(fields, fields.children.size(), options_.event_limits.max_fields);
        for (const auto& f : fields.children) {
            keys(f, {"name", "type", "value"});
            const auto& field_name = member(f, "name");
            Field field{string(field_name), field_value(f)};
            size_limit(field_name, field.name.size(), options_.event_limits.max_field_bytes);
            if (auto p = std::get_if<std::string>(&field.value))
                size_limit(member(f, "value"), p->size(), options_.event_limits.max_field_bytes);
            event.fields.push_back(std::move(field));
        }
        return event;
    }
};

bool blank(std::string_view s) {
    return s.find_first_not_of(" \t\r") == std::string_view::npos;
}
} // namespace

JsonReaderResult<Event> read_json_event(std::string_view input, const JsonReaderOptions& options) {
    if (!input.empty() && input.back() == '\n') {
        input.remove_suffix(1);
        if (!input.empty() && input.back() == '\r') input.remove_suffix(1);
    }
    try {
        auto newline = input.find('\n');
        if (newline != std::string_view::npos)
            return std::unexpected(JsonReaderError{Code::syntax, 1, newline, "Multiple lines in single record"});
        return Parser(input, options, 1).parse();
    } catch (const JsonReaderError& error) {
        return std::unexpected(error);
    } catch (const std::bad_alloc&) {
        return std::unexpected(JsonReaderError{Code::allocation, 1, 0, "Allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(JsonReaderError{Code::limit, 1, 0, "Record too large"});
    }
}

JsonReaderResult<std::vector<Event>> read_json_events(std::string_view input,
                                                      const JsonReaderOptions& options) {
    std::size_t pos = 0, line = 1;
    try {
        std::vector<Event> events;
        while (pos < input.size()) {
            auto end = input.find('\n', pos);
            bool terminated = end != std::string_view::npos;
            if (!terminated) end = input.size();
            auto record = input.substr(pos, end - pos);
            if (terminated && !record.empty() && record.back() == '\r') record.remove_suffix(1);
            if (record.size() > options.max_line_bytes)
                return std::unexpected(JsonReaderError{Code::limit, line, 0, "Line byte limit exceeded"});
            if (!(options.skip_blank_lines && blank(record))) {
                if (events.size() >= options.max_events)
                    return std::unexpected(JsonReaderError{Code::limit, line, 0, "Event count limit exceeded"});
                events.push_back(Parser(record, options, line).parse());
            }
            if (!terminated) break;
            pos = end + 1;
            ++line;
        }
        return events;
    } catch (const JsonReaderError& error) {
        return std::unexpected(error);
    } catch (const std::bad_alloc&) {
        return std::unexpected(JsonReaderError{Code::allocation, line, 0, "Allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(JsonReaderError{Code::limit, line, 0, "Input too large"});
    }
}
} // namespace cx::logging
