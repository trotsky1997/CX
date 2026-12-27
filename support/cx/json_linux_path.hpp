// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <cstddef>
#if !defined(__linux__)
#error "CX counted POSIX JSON path bridge requires Linux"
#endif
namespace cx::detail::json_linux_path {
// The standard Linux char path owns its native byte spelling. No encoding
// conversion, generic separator normalization or physical filesystem access.
// A nonempty input must be a live readable extent; empty requires no access.
inline std::filesystem::path path_from_bytes(const char* bytes,std::size_t size) {
    if(size==0)return {};
    return std::filesystem::path(std::string_view(bytes,size));
}
// Only a live path lvalue; vendor JSON consumes the bytes synchronously into
// an owned JSON string. No reference may escape the path's lifetime/mutation.
inline const std::string& path_bytes(const std::filesystem::path& value) noexcept {
    return value.native();
}
const std::string& path_bytes(std::filesystem::path&&)=delete;
const std::string& path_bytes(const std::filesystem::path&&)=delete;
}
