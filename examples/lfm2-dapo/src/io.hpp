// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "objective.hpp"
#include <cx/json.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace dapo {
namespace fs = std::filesystem;
using Json = cx::json::value;
using Object = cx::json::object;
using Array = cx::json::array;
using Tokens = std::vector<int>;

inline Json parse(std::string_view bytes, const std::string &where) {
    auto result = cx::json::parse(bytes);
    if (!result)
        throw std::runtime_error(where + " at byte " + std::to_string(result.error().offset) + " " +
                                 std::string(result.error().message));
    return std::move(*result);
}

inline void read_exact(std::ifstream &input, void *to, std::size_t n) {
    require(bool(input.read(static_cast<char *>(to), std::streamsize(n))),
            "unexpected end of binary input");
}

inline Json document(const fs::path &path, std::size_t maximum = 16U << 20) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    require(in.good(), "cannot open " + path.string());
    auto n = in.tellg();
    require(n > 0 && std::size_t(n) <= maximum, "document exceeds size limit or is empty");
    std::string text(std::size_t(n), '\0');
    in.seekg(0);
    require(bool(in.read(text.data(), n)), "incomplete document");
    return parse(text, path.string());
}

inline double number(const Json &x) {
    if (x.is<double>())
        return x.as<double>();
    return double(x.integer());
}

inline std::string encode(const Json &v) { return cx::json::stringify(v); }
inline Array numbers(std::span<const int> ids) {
    Array result;
    result.reserve(ids.size());
    for (int id : ids)
        result.emplace_back(id);
    return result;
}
inline std::string utf8_text(std::string_view bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes.size();) {
        auto c = static_cast<unsigned char>(bytes[i]);
        unsigned count = c < 128               ? 1
                         : c >= 194 && c < 224 ? 2
                         : c >= 224 && c < 240 ? 3
                         : c >= 240 && c < 245 ? 4
                                               : 0;
        bool good = count && i + count <= bytes.size();
        for (unsigned n = 1; good && n < count; n++)
            good = (static_cast<unsigned char>(bytes[i + n]) & 0xc0) == 0x80;
        if (good && count >= 3) {
            auto b = static_cast<unsigned char>(bytes[i + 1]);
            if ((c == 224 && b < 160) || (c == 237 && b > 159) || (c == 240 && b < 144) ||
                (c == 244 && b > 143))
                good = false;
        }
        if (good) {
            out.append(bytes.substr(i, count));
            i += count;
        } else {
            out += "\xef\xbf\xbd";
            ++i;
        }
    }
    return out;
}
} // namespace dapo
