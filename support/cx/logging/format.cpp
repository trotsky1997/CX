// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/format.hpp>
#include <charconv>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace cx::logging {
namespace {

constexpr char hex[] = "0123456789abcdef";

void escape_unit(std::string& out, unsigned value) {
    out += "\\u";
    for (int shift = 12; shift >= 0; shift -= 4)
        out += hex[(value >> shift) & 15u];
}

// Quote UTF-8 for both JSON and text. Reject overlong encodings, surrogates,
// out-of-range scalars and incomplete sequences. Consume one byte on error.
void quoted(std::string& out, std::string_view input) {
    out += '"';
    for (std::size_t i = 0; i < input.size();) {
        const auto first = static_cast<unsigned char>(input[i]);
        if (first < 0x80) {
            ++i;
            switch (first) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            default:
                if (first < 0x20 || first == 0x7f) escape_unit(out, first);
                else out += static_cast<char>(first);
            }
            continue;
        }
        const unsigned count = first >= 0xc2 && first <= 0xdf ? 2u :
                               first >= 0xe0 && first <= 0xef ? 3u :
                               first >= 0xf0 && first <= 0xf4 ? 4u : 0u;
        bool valid = count != 0 && input.size() - i >= count;
        unsigned scalar = count ? first & (0x7fu >> count) : 0;
        if (valid) {
            for (unsigned j = 1; j < count; ++j) {
                const auto byte = static_cast<unsigned char>(input[i + j]);
                if ((byte & 0xc0u) != 0x80u) { valid = false; break; }
                scalar = (scalar << 6u) | (byte & 0x3fu);
            }
            valid = valid && (count != 2 || scalar >= 0x80) &&
                    (count != 3 || scalar >= 0x800) &&
                    (count != 4 || scalar >= 0x10000) && scalar <= 0x10ffff &&
                    !(scalar >= 0xd800 && scalar <= 0xdfff);
        }
        if (!valid) {
            escape_unit(out, 0xfffd);
            ++i;
        } else {
            if ((scalar >= 0x80 && scalar <= 0x9f) || scalar == 0x2028 || scalar == 0x2029)
                escape_unit(out, scalar);
            else out.append(input.data() + i, count);
            i += count;
        }
    }
    out += '"';
}

template<class T>
bool number(std::string& out, T value) {
    char buffer[128];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{}) return false;
    out.append(buffer, result.ptr);
    return true;
}

std::string_view field_type(const FieldValue& value) {
    switch (value.index()) {
    case 0: return "null";
    case 1: return "bool";
    case 2: return "int64";
    case 3: return "uint64";
    case 4: return "double";
    case 5: return "string";
    default: return {};
    }
}

bool field_value(std::string& out, const FieldValue& value) {
    if (value.valueless_by_exception()) return false;
    return std::visit([&](const auto& item) -> bool {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::monostate>) out += "null";
        else if constexpr (std::is_same_v<T, bool>) out += item ? "true" : "false";
        else if constexpr (std::is_same_v<T, std::string>) quoted(out, item);
        else if constexpr (std::is_same_v<T, double>) {
            if (std::isnan(item)) quoted(out, "NaN");
            else if (std::isinf(item)) quoted(out, std::signbit(item) ? "-Infinity" : "Infinity");
            else return number(out, item);
        } else return number(out, item);
        return true;
    }, value);
}

bool source_object(std::string& out, const Source& source) {
    out += "{\"file\":";
    quoted(out, source.file);
    out += ",\"function\":";
    quoted(out, source.function);
    out += ",\"line\":";
    if (!number(out, source.line)) return false;
    out += ",\"column\":";
    if (!number(out, source.column)) return false;
    out += '}';
    return true;
}

} // namespace

Result<std::string> format_event(const Event& event, Format format) {
    if (format != Format::text && format != Format::json_lines)
        return std::unexpected(Error{ErrorCode::invalid_event, "Unknown log format"});
    try {
        std::string out;
        const auto millis = std::chrono::floor<std::chrono::milliseconds>(event.time)
                                .time_since_epoch().count();
        if (format == Format::json_lines) {
            out += "{\"timestamp_ms\":";
            if (!number(out, millis)) goto numeric_error;
            out += ",\"sequence\":";
            if (!number(out, event.sequence)) goto numeric_error;
            out += ",\"level\":";
            quoted(out, level_name(event.level));
            out += ",\"category\":";
            quoted(out, event.category);
            out += ",\"message\":";
            quoted(out, event.message);
            out += ",\"source\":";
            if (!source_object(out, event.source)) goto numeric_error;
            out += ",\"fields\":[";
        } else {
            out += "timestamp_ms=";
            if (!number(out, millis)) goto numeric_error;
            out += " sequence=";
            if (!number(out, event.sequence)) goto numeric_error;
            out += " level=";
            out += level_name(event.level);
            out += " category=";
            quoted(out, event.category);
            out += " message=";
            quoted(out, event.message);
            out += " source=";
            if (!source_object(out, event.source)) goto numeric_error;
            out += " fields=[";
        }
        for (std::size_t i = 0; i < event.fields.size(); ++i) {
            const auto& field = event.fields[i];
            const auto type = field_type(field.value);
            if (type.empty())
                return std::unexpected(Error{ErrorCode::invalid_event, "Valueless log field"});
            if (i) out += ',';
            if (format == Format::json_lines) out += "{\"name\":";
            else out += "{name=";
            quoted(out, field.name);
            out += format == Format::json_lines ? ",\"type\":" : ",type=";
            quoted(out, type);
            out += format == Format::json_lines ? ",\"value\":" : ",value=";
            if (!field_value(out, field.value)) goto numeric_error;
            out += '}';
        }
        out += ']';
        if (format == Format::json_lines) out += '}';
        out += '\n';
        return out;

    numeric_error:
        return std::unexpected(Error{ErrorCode::invalid_event, "Numeric formatting failed"});
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "Allocation failed"});
    } catch (const std::length_error&) {
        return std::unexpected(Error{ErrorCode::limit, "Log record too large"});
    }
}

} // namespace cx::logging
