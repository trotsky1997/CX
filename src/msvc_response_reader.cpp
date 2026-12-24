// SPDX-License-Identifier: Apache-2.0
#include "msvc_response_reader.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

namespace cx::msvc {

ResponseError::ResponseError(ResponseErrorCode code, const std::string& message)
    : std::runtime_error(message), code_(code) {}

ResponseErrorCode ResponseError::code() const noexcept { return code_; }

namespace {
namespace filesystem = std::filesystem;

[[noreturn]] void error(ResponseErrorCode code, const std::string& message) {
    throw ResponseError(code, message);
}

unsigned char byte(char c) { return static_cast<unsigned char>(c); }

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp == 0) error(ResponseErrorCode::syntax, "NUL in response file");
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

void validate_utf8(std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        const auto first = byte(s[i++]);
        if (first == 0) error(ResponseErrorCode::syntax, "NUL in response file");
        if (first <= 0x7f) continue;
        std::uint32_t cp;
        std::uint32_t minimum;
        unsigned count;
        if (first >= 0xc2 && first <= 0xdf) {
            cp = first & 0x1f; minimum = 0x80; count = 1;
        } else if (first >= 0xe0 && first <= 0xef) {
            cp = first & 0x0f; minimum = 0x800; count = 2;
        } else if (first >= 0xf0 && first <= 0xf4) {
            cp = first & 0x07; minimum = 0x10000; count = 3;
        } else {
            error(ResponseErrorCode::encoding, "Invalid UTF-8 leading byte");
        }
        if (s.size() - i < count)
            error(ResponseErrorCode::encoding, "Truncated UTF-8 sequence");
        for (unsigned j = 0; j < count; ++j) {
            const auto next = byte(s[i++]);
            if ((next & 0xc0) != 0x80)
                error(ResponseErrorCode::encoding, "Invalid UTF-8 continuation byte");
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
            error(ResponseErrorCode::encoding, "Invalid UTF-8 scalar value");
    }
}

std::string decode(std::string_view bytes) {
    if (bytes.size() >= 2 && byte(bytes[0]) == 0xfe && byte(bytes[1]) == 0xff)
        error(ResponseErrorCode::encoding, "UTF-16BE response files are unsupported");
    if (bytes.size() >= 2 && byte(bytes[0]) == 0xff && byte(bytes[1]) == 0xfe) {
        if (bytes.size() >= 4 && byte(bytes[2]) == 0 && byte(bytes[3]) == 0)
            error(ResponseErrorCode::encoding, "UTF-32LE response files are unsupported");
        if ((bytes.size() - 2) % 2 != 0)
            error(ResponseErrorCode::encoding, "Odd UTF-16LE byte count");
        auto unit = [&](std::size_t pos) -> std::uint32_t {
            return byte(bytes[pos]) | (static_cast<std::uint32_t>(byte(bytes[pos + 1])) << 8);
        };
        std::string out;
        for (std::size_t i = 2; i < bytes.size(); i += 2) {
            auto cp = unit(i);
            if (cp >= 0xd800 && cp <= 0xdbff) {
                if (bytes.size() - i < 4)
                    error(ResponseErrorCode::encoding, "Truncated UTF-16 surrogate pair");
                const auto low = unit(i + 2);
                if (low < 0xdc00 || low > 0xdfff)
                    error(ResponseErrorCode::encoding, "Invalid UTF-16 surrogate pair");
                cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                i += 2;
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                error(ResponseErrorCode::encoding, "Unpaired UTF-16 low surrogate");
            }
            append_utf8(out, cp);
        }
        return out;
    }
    if (bytes.size() >= 3 && byte(bytes[0]) == 0xef &&
        byte(bytes[1]) == 0xbb && byte(bytes[2]) == 0xbf)
        bytes.remove_prefix(3);
    validate_utf8(bytes);
    return std::string(bytes);
}

bool whitespace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string read_bytes(const Path& file, std::size_t limit) {
    std::ifstream in(file, std::ios::binary);
    if (!in) error(ResponseErrorCode::io, "Cannot open response file");
    std::string result;
    std::array<char, 8192> buffer{};
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(in.gcount());
        if (count > limit - result.size())
            error(ResponseErrorCode::limit, "Response file byte limit exceeded");
        result.append(buffer.data(), count);
    }
    if (in.bad() || !in.eof()) error(ResponseErrorCode::io, "Cannot read response file");
    return result;
}

Path canonical_file(const Path& file) {
    if (file.empty()) error(ResponseErrorCode::path, "Empty response file path");
    std::error_code ec;
    auto result = filesystem::canonical(file, ec);
    if (ec) error(ResponseErrorCode::path, "Cannot resolve response file: " + ec.message());
    if (!filesystem::is_regular_file(result, ec) || ec)
        error(ResponseErrorCode::path, "Response path does not name a regular file");
    return result;
}

class Expander {
public:
    Expander(const ResponsePathResolver& resolve, const ResponseLimits& limits)
        : resolve_(resolve), limits_(limits) {}

    std::vector<std::string> run(const std::vector<std::string>& args) {
        if (!resolve_) error(ResponseErrorCode::path, "A response path resolver is required");
        // Bound the native call stack even when the caller requests a higher limit.
        if (limits_.max_depth > 64)
            error(ResponseErrorCode::limit, "Response depth limit cannot exceed 64");
        visit(args, Path{});
        return std::move(output_);
    }

private:
    void visit(const std::vector<std::string>& args, const Path& parent) {
        for (const auto& arg : args) {
            validate_utf8(arg);
            if (!arg.empty() && arg.front() == '@') {
                if (arg.size() == 1) error(ResponseErrorCode::path, "Empty response file name");
                if (active_.size() >= limits_.max_depth)
                    error(ResponseErrorCode::depth, "Response file nesting limit exceeded");
                if (files_ >= limits_.max_files)
                    error(ResponseErrorCode::limit, "Response file count limit exceeded");
                const auto file = canonical_file(resolve_(std::string_view(arg).substr(1), parent));
                for (const auto& entry : active_) {
                    std::error_code ec;
                    const bool same = filesystem::equivalent(entry, file, ec);
                    if (ec) error(ResponseErrorCode::io, "Cannot compare response file identities");
                    if (same) error(ResponseErrorCode::cycle, "Response file cycle detected");
                }
                ++files_;
                const auto available = std::min(limits_.max_file_bytes, limits_.max_total_bytes - bytes_);
                const auto contents = read_bytes(file, available);
                bytes_ += contents.size();
                const auto nested = parse_msvc_response(contents);
                active_.push_back(file);
                visit(nested, file);
                active_.pop_back();
            } else {
                if (output_.size() >= limits_.max_arguments ||
                    arg.size() > limits_.max_argument_bytes - argument_bytes_)
                    error(ResponseErrorCode::limit, "Expanded argument limit exceeded");
                argument_bytes_ += arg.size();
                output_.push_back(arg);
            }
        }
    }

    const ResponsePathResolver& resolve_;
    const ResponseLimits& limits_;
    std::vector<Path> active_;
    std::vector<std::string> output_;
    std::size_t files_ = 0;
    std::size_t bytes_ = 0;
    std::size_t argument_bytes_ = 0;
};

} // namespace

std::vector<std::string> parse_msvc_response(std::string_view bytes) {
    const auto text = decode(bytes);
    std::vector<std::string> args;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && whitespace(text[pos])) ++pos;
        if (pos == text.size()) break;
        std::string arg;
        bool quoted = false;
        while (pos < text.size() && (quoted || !whitespace(text[pos]))) {
            std::size_t slashes = 0;
            while (pos < text.size() && text[pos] == '\\') { ++slashes; ++pos; }
            if (pos < text.size() && text[pos] == '"') {
                arg.append(slashes / 2, '\\');
                if (slashes % 2 != 0) {
                    arg.push_back('"');
                    ++pos;
                } else if (quoted && pos + 1 < text.size() && text[pos + 1] == '"') {
                    arg.push_back('"');
                    pos += 2;
                } else {
                    quoted = !quoted;
                    ++pos;
                }
            } else {
                arg.append(slashes, '\\');
                if (pos == text.size() || (!quoted && whitespace(text[pos]))) break;
                arg.push_back(text[pos++]);
            }
        }
        if (quoted) error(ResponseErrorCode::syntax, "Unterminated quote in response file");
        args.push_back(std::move(arg));
    }
    return args;
}

std::vector<std::string> read_msvc_response(const Path& file, std::size_t max_bytes) {
    return parse_msvc_response(read_bytes(file, max_bytes));
}

std::vector<std::string> expand_msvc_responses(
    const std::vector<std::string>& arguments, const ResponsePathResolver& resolve,
    const ResponseLimits& limits) {
    return Expander(resolve, limits).run(arguments);
}

} // namespace cx::msvc
