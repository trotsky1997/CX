// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_values.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <utility>

namespace cx::debug {

Value::Value(std::string name, ValueKind kind, Data data, std::string reason)
    : name_(std::move(name)), kind_(kind), data_(std::move(data)),
      reason_(std::move(reason)) {}

Value Value::signed_integer(std::string n, std::int64_t v) {
    return {std::move(n), ValueKind::signed_integer, v};
}
Value Value::unsigned_integer(std::string n, std::uint64_t v) {
    return {std::move(n), ValueKind::unsigned_integer, v};
}
Value Value::floating(std::string n, double v) {
    return {std::move(n), ValueKind::floating, v};
}
Value Value::boolean(std::string n, bool v) {
    return {std::move(n), ValueKind::boolean, v};
}
Value Value::string(std::string n, std::string v) {
    return {std::move(n), ValueKind::string, std::move(v)};
}
Value Value::aggregate(std::string n, Children v) {
    return {std::move(n), ValueKind::aggregate, std::move(v)};
}
Value Value::array(std::string n, Children v) {
    return {std::move(n), ValueKind::array, std::move(v)};
}
Value Value::unavailable(std::string n, std::string reason) {
    return {std::move(n), ValueKind::unavailable, std::monostate{}, std::move(reason)};
}
Value Value::optimized_out(std::string n, std::string reason) {
    return {std::move(n), ValueKind::optimized_out, std::monostate{}, std::move(reason)};
}
const Value::Children* Value::children() const noexcept {
    return std::get_if<Children>(&data_);
}

namespace {
std::string bounded(std::string text, std::size_t limit) {
    if (text.size() <= limit) return text;
    if (limit <= 3) return text.substr(0, limit);
    text.resize(limit - 3);
    return text + "...";
}

// Escape non-ASCII bytes as well as controls so truncation cannot split UTF-8.
std::string quoted(std::string_view text, std::size_t limit) {
    constexpr char hex[] = "0123456789abcdef";
    if (limit < 2) return bounded("\"\"", limit);
    std::string out = "\"";
    for (unsigned char c : text) {
        std::string part;
        if (c == '"' || c == '\\') {
            part += '\\';
            part += static_cast<char>(c);
        } else if (c >= 32 && c < 127) {
            part += static_cast<char>(c);
        } else {
            part = "\\x";
            part += hex[c >> 4];
            part += hex[c & 15];
        }
        if (part.size() > limit - out.size() - 1) {
            if (limit - out.size() >= 4) out += "...";
            out += '"';
            return out;
        }
        out += part;
    }
    out += '"';
    return out;
}

std::string format_float(double value) {
    char buffer[128];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value,
                                      std::chars_format::general,
                                      std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) return "<format error>";
    return {buffer, result.ptr};
}
bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool digit(char c) { return c >= '0' && c <= '9'; }
} // namespace

ValueTable::ValueTable(ValueLimits limits) : limits_(limits) {}

void ValueTable::replace(Value::Children roots) {
    clear();
    roots_ = std::move(roots);
}
void ValueTable::clear() {
    references_.clear();
    identities_.clear();
    roots_.clear();
}
std::uint64_t ValueTable::reference_for(const Value& value, std::size_t depth) {
    const auto found = identities_.find(&value);
    if (found != identities_.end()) return found->second;
    if (next_reference_ == 0) throw std::overflow_error("value references exhausted");
    const auto id = next_reference_++;
    references_.emplace(id, Entry{&value, depth});
    try {
        identities_.emplace(&value, id);
    } catch (...) {
        references_.erase(id);
        throw;
    }
    return id;
}

Variable ValueTable::present(const Value& v, std::size_t depth, std::string name) {
    Variable out;
    out.name = std::move(name);
    switch (v.kind()) {
    case ValueKind::signed_integer:
        out.type = "int64";
        out.value = std::to_string(std::get<std::int64_t>(v.data()));
        break;
    case ValueKind::unsigned_integer:
        out.type = "uint64";
        out.value = std::to_string(std::get<std::uint64_t>(v.data()));
        break;
    case ValueKind::floating:
        out.type = "double";
        out.value = format_float(std::get<double>(v.data()));
        break;
    case ValueKind::boolean:
        out.type = "bool";
        out.value = std::get<bool>(v.data()) ? "true" : "false";
        break;
    case ValueKind::string:
        out.type = "string";
        out.value = quoted(std::get<std::string>(v.data()), limits_.max_text);
        break;
    case ValueKind::aggregate:
    case ValueKind::array: {
        const auto size = v.children()->size();
        const bool array = v.kind() == ValueKind::array;
        out.type = array ? "array" : "aggregate";
        out.value = out.type + " (" + std::to_string(size) + ")";
        out.child_count = depth < limits_.max_depth
            ? std::min(size, limits_.max_children) : 0;
        out.children_truncated = out.child_count < size;
        if (out.child_count) out.variables_reference = reference_for(v, depth);
        break;
    }
    case ValueKind::unavailable:
    case ValueKind::optimized_out:
        out.type = v.kind() == ValueKind::unavailable ? "unavailable" : "optimized-out";
        out.value = "<" + out.type;
        if (!v.reason().empty()) out.value += ": " + v.reason();
        out.value += '>';
        break;
    }
    out.value = bounded(std::move(out.value), limits_.max_text);
    return out;
}

std::vector<Variable> ValueTable::roots() {
    std::vector<Variable> result;
    const auto count = std::min(roots_.size(), limits_.max_children);
    for (std::size_t i = 0; i < count; ++i)
        result.push_back(present(roots_[i], 0, roots_[i].name()));
    return result;
}

std::optional<std::vector<Variable>> ValueTable::children(
    std::uint64_t reference, std::size_t start, std::optional<std::size_t> count) {
    const auto found = references_.find(reference);
    if (found == references_.end()) return std::nullopt;
    const auto entry = found->second;
    const auto& values = *entry.value->children();
    const auto visible = std::min(values.size(), limits_.max_children);
    std::vector<Variable> result;
    if (start >= visible) return result;
    const auto length = std::min(visible - start, count.value_or(visible - start));
    const bool array = entry.value->kind() == ValueKind::array;
    for (std::size_t i = start; i < start + length; ++i) {
        auto name = array ? "[" + std::to_string(i) + "]" : values[i].name();
        result.push_back(present(values[i], entry.depth + 1, std::move(name)));
    }
    return result;
}

std::optional<Variable> ValueTable::evaluate(std::string_view expr, std::string& error) {
    error.clear();
    auto fail = [&](std::string message) -> std::optional<Variable> {
        error = std::move(message);
        return std::nullopt;
    };
    if (expr.empty() || expr.size() > limits_.max_expression)
        return fail("Empty or oversized expression");
    std::size_t pos = 0;
    auto identifier = [&]() -> std::string_view {
        const auto begin = pos;
        if (pos == expr.size() || !letter(expr[pos])) return {};
        ++pos;
        while (pos < expr.size() && (letter(expr[pos]) || digit(expr[pos]))) ++pos;
        return expr.substr(begin, pos - begin);
    };
    auto root = identifier();
    if (root.empty()) return fail("Expected root identifier");
    const Value* current = nullptr;
    for (const auto& value : roots_) {
        if (value.name() == root) {
            if (current) return fail("Ambiguous root identifier");
            current = &value;
        }
    }
    if (!current) return fail("Unknown root identifier");
    std::size_t depth = 0;
    std::string name = current->name();
    while (pos < expr.size()) {
        if (depth >= limits_.max_depth) return fail("Maximum value depth exceeded");
        if (current->kind() == ValueKind::unavailable || current->kind() == ValueKind::optimized_out)
            return fail(current->reason().empty() ? "Value unavailable" : current->reason());
        const auto* values = current->children();
        if (expr[pos] == '.') {
            ++pos;
            auto field = identifier();
            if (field.empty()) return fail("Expected field identifier");
            if (current->kind() != ValueKind::aggregate) return fail("Value is not an aggregate");
            const Value* match = nullptr;
            for (const auto& value : *values) {
                if (value.name() == field) {
                    if (match) return fail("Ambiguous field identifier");
                    match = &value;
                }
            }
            if (!match) return fail("Unknown field identifier");
            current = match;
            name = current->name();
        } else if (expr[pos] == '[') {
            const auto begin = ++pos;
            while (pos < expr.size() && digit(expr[pos])) ++pos;
            if (begin == pos || pos == expr.size() || expr[pos] != ']')
                return fail("Expected decimal index and closing bracket");
            std::size_t index = 0;
            const auto parsed = std::from_chars(expr.data() + begin, expr.data() + pos, index);
            if (parsed.ec != std::errc{}) return fail("Index out of range");
            ++pos;
            if (current->kind() != ValueKind::array) return fail("Value is not an array");
            if (index >= values->size()) return fail("Index out of range");
            current = &(*values)[index];
            name = "[" + std::to_string(index) + "]";
        } else {
            return fail("Unsupported expression syntax");
        }
        ++depth;
    }
    return present(*current, depth, std::move(name));
}

} // namespace cx::debug
