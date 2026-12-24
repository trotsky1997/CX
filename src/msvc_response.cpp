// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include "backend_extensions.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace cx::msvc {
namespace {

std::vector<std::uint32_t> decode_utf8(std::string_view value) {
    std::vector<std::uint32_t> points;
    points.reserve(value.size());
    for (std::size_t i = 0; i < value.size();) {
        const auto first = static_cast<unsigned char>(value[i]);
        std::uint32_t point = 0;
        std::size_t count = 0;
        if (first <= 0x7f) {
            point = first;
            count = 1;
        } else if (first >= 0xc2 && first <= 0xdf) {
            point = first & 0x1f;
            count = 2;
        } else if (first >= 0xe0 && first <= 0xef) {
            point = first & 0x0f;
            count = 3;
        } else if (first >= 0xf0 && first <= 0xf4) {
            point = first & 0x07;
            count = 4;
        } else {
            fail("msvc-response-utf8", "Response action contains invalid UTF-8");
        }
        if (i + count > value.size())
            fail("msvc-response-utf8", "Response action contains truncated UTF-8");
        for (std::size_t j = 1; j < count; ++j) {
            const auto next = static_cast<unsigned char>(value[i + j]);
            if ((next & 0xc0) != 0x80)
                fail("msvc-response-utf8", "Response action contains invalid UTF-8 continuation byte");
            point = (point << 6) | (next & 0x3f);
        }
        if ((count == 2 && point < 0x80) || (count == 3 && point < 0x800) ||
            (count == 4 && point < 0x10000) || point > 0x10ffff ||
            (point >= 0xd800 && point <= 0xdfff))
            fail("msvc-response-utf8", "Response action contains non-canonical UTF-8");
        points.push_back(point);
        i += count;
    }
    return points;
}

std::vector<std::uint16_t> to_utf16(std::string_view value) {
    const auto points = decode_utf8(value);
    std::vector<std::uint16_t> units;
    units.reserve(points.size());
    for (const auto point : points) {
        if (point <= 0xffff) {
            units.push_back(static_cast<std::uint16_t>(point));
        } else {
            const auto adjusted = point - 0x10000;
            units.push_back(static_cast<std::uint16_t>(0xd800 + (adjusted >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xdc00 + (adjusted & 0x3ff)));
        }
    }
    return units;
}

std::string quote_windows_argument(const std::string& value) {
    // Quote ASCII delimiters while retaining complete UTF-8 scalar sequences.
    // Conversion to UTF-16 happens only when measuring or writing the result.
    std::string result = "\"";
    std::size_t slashes = 0;
    for (const char byte : value) {
        if (byte == '\\') { ++slashes; continue; }
        if (byte == '"') {
            result.append(slashes * 2 + 1, '\\');
            result.push_back('"');
        } else {
            result.append(slashes, '\\');
            result.push_back(byte);
        }
        slashes = 0;
    }
    result.append(slashes * 2, '\\');
    result.push_back('"');
    return result;
}
std::size_t windows_command_length(const std::string& program, const Json& arguments) {
    std::size_t length = quote_windows_argument(program).size();
    // Windows command length is measured in UTF-16 code units, not UTF-8 bytes.
    length = to_utf16(quote_windows_argument(program)).size();
    for (const auto& item : arguments) {
        const auto quoted = quote_windows_argument(item.get_ref<const std::string&>());
        const auto units = to_utf16(quoted).size();
        if (length > std::numeric_limits<std::size_t>::max() - units - 1)
            fail("msvc-response-size", "Estimated Windows command line length overflowed");
        length += 1 + units;
    }
    return length;
}

bool supported_kind(const std::string& kind) {
    return kind == "compile" || kind == "syntax-check" || kind == "archive" || kind == "link" ||
           kind == "resource" || kind == "manifest";
}

Path normalized_identity(const Path& path_value) {
    std::error_code ec;
    auto absolute = fs::absolute(path_value, ec);
    if (ec) return path_value.lexically_normal();
    auto canonical = fs::weakly_canonical(absolute, ec);
    return (ec ? absolute.lexically_normal() : canonical).lexically_normal();
}

} // namespace

Json response_action(const Json& action, const Path& response_file, std::size_t threshold) {
    if (!action.is_object()) fail("msvc-response-action", "Action must be a JSON object");
    if (!action.contains("program") || !action["program"].is_string() ||
        !action.contains("arguments") || !action["arguments"].is_array() ||
        !action.contains("kind") || !action["kind"].is_string())
        fail("msvc-response-action", "Action must contain string kind and program and an arguments array");

    const auto program = action["program"].get<std::string>();
    if (program.empty()) fail("msvc-response-action", "Action program must not be empty");
    const auto& arguments = action["arguments"];
    for (const auto& item : arguments) {
        if (!item.is_string()) fail("msvc-response-argument", "Every action argument must be a string");
        const auto& argument = item.get_ref<const std::string&>();
        if (argument.find_first_of("\0\r\n", 0, 3) != std::string::npos)
            fail("msvc-response-argument", "Response arguments cannot contain NUL, CR, or LF");
        (void)to_utf16(argument);
    }
    const auto original_length = windows_command_length(program, arguments);
    if (original_length <= threshold) return action;

    const auto kind = action["kind"].get<std::string>();
    if (!supported_kind(kind))
        fail("msvc-response-unsupported-kind", "This MSVC action kind is not known to support response files");
    if (response_file.empty() || response_file.filename().empty())
        fail("msvc-response-path", "Response file path must name a file");

    std::error_code ec;
    const auto absolute_response = fs::absolute(response_file, ec);
    if (ec) fail("msvc-response-path", "Could not resolve response file path: " + ec.message());
    const auto parent = absolute_response.parent_path();
    if (parent.empty() || !fs::is_directory(parent, ec) || ec)
        fail("msvc-response-parent", "Response file parent directory must already exist");
    if (fs::is_directory(absolute_response, ec) && !ec)
        fail("msvc-response-path", "Response file path names a directory");

    const auto response_identity = normalized_identity(absolute_response);
    if (action.contains("inputs")) {
        if (!action["inputs"].is_array()) fail("msvc-response-action", "Action inputs must be an array");
        for (const auto& input : action["inputs"]) {
            if (!input.is_string()) fail("msvc-response-action", "Action input entries must be strings");
            const auto input_text = input.get<std::string>();
            if (input_text.empty()) continue;
            if (normalized_identity(path(input_text)) == response_identity)
                fail("msvc-response-alias", "Response file path aliases an action input");
        }
    }

    std::string contents;
    contents.reserve(3 + arguments.size() * 32);
    contents.push_back(static_cast<char>(0xff));
    contents.push_back(static_cast<char>(0xfe));
    for (const auto& item : arguments) {
        const auto quoted = quote_windows_argument(item.get_ref<const std::string&>());
        const auto units = to_utf16(quoted);
        if (units.size() > (16u * 1024u * 1024u - contents.size() - 2) / 2)
            fail("msvc-response-too-large", "UTF-16 response file would exceed 16 MiB");
        for (const auto unit : units) {
            contents.push_back(static_cast<char>(unit & 0xff));
            contents.push_back(static_cast<char>((unit >> 8) & 0xff));
        }
        contents.push_back('\r'); contents.push_back('\0');
        contents.push_back('\n'); contents.push_back('\0');
    }

    std::ofstream output(absolute_response, std::ios::binary | std::ios::trunc);
    if (!output) fail("msvc-response-write", "Could not open response file for writing");
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    output.close();
    if (!output) fail("msvc-response-write", "Could not write complete response file");

    Json result = action;
    if (!result.contains("metadata")) result["metadata"] = Json::object();
    result["metadata"]["originalArguments"] = arguments;
    result["metadata"]["responseFile"] = {{"path", u8(absolute_response)}, {"encoding", "utf-16le-bom"}};
    result["arguments"] = Json::array({"@" + u8(absolute_response)});
    if (!result.contains("inputs")) result["inputs"] = Json::array();
    result["inputs"].push_back(u8(absolute_response));
    return result;
}

} // namespace cx::msvc

