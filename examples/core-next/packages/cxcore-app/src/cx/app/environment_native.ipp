// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#include <cstring>
#endif

namespace cx::app::detail {
using NativeResult = std::expected<std::optional<std::string>, EnvironmentError>;

static bool has_nul(std::string_view s) noexcept { return s.find('\0') != s.npos; }
static EnvironmentError invalid(EnvironmentOperation op, EnvironmentErrorCode c,
                                std::size_t off = 0) noexcept { return {c, op, off}; }

#ifdef _WIN32
static std::expected<std::wstring, EnvironmentError> wide(std::string_view s, EnvironmentOperation op) {
    if (s.size() > static_cast<std::size_t>(INT_MAX)) return std::unexpected(invalid(op, EnvironmentErrorCode::too_large));
    int n = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n == 0 && !s.empty()) return std::unexpected(invalid(op, EnvironmentErrorCode::invalid_utf8));
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    if (n && ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n) != n)
        return std::unexpected(invalid(op, EnvironmentErrorCode::invalid_utf8));
    return out;
}
static std::expected<std::string, EnvironmentError> utf8(std::wstring_view s) {
    if (s.size() > static_cast<std::size_t>(INT_MAX)) return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::too_large));
    int n = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n == 0 && !s.empty()) return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::invalid_utf8));
    std::string out(static_cast<std::size_t>(n), '\0');
    if (n && ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr) != n)
        return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::invalid_utf8));
    return out;
}
#endif

NativeResult read_native(std::string_view name, std::size_t limit) {
#ifdef _WIN32
    auto wn = wide(name, EnvironmentOperation::read); if (!wn) return std::unexpected(wn.error());
    for (int attempt = 0; attempt != 4; ++attempt) {
        ::SetLastError(ERROR_SUCCESS);
        DWORD need = ::GetEnvironmentVariableW(wn->c_str(), nullptr, 0);
        DWORD e = ::GetLastError();
        if (need == 0) {
            if (e == ERROR_ENVVAR_NOT_FOUND) return std::optional<std::string>{};
            if (e != ERROR_SUCCESS) return std::unexpected(EnvironmentError(EnvironmentErrorCode::native_failure, EnvironmentOperation::read, 0, e));
            return std::optional<std::string>{std::string{}};
        }
        if (static_cast<std::size_t>(need - 1) > limit) return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::too_large));
        std::vector<wchar_t> buf(static_cast<std::size_t>(need));
        DWORD got = ::GetEnvironmentVariableW(wn->c_str(), buf.data(), need);
        if (got == 0) { e = ::GetLastError(); if (e == ERROR_ENVVAR_NOT_FOUND) return std::optional<std::string>{}; continue; }
        if (got >= need) continue;
        auto value = utf8(std::wstring_view(buf.data(), got)); if (!value) return std::unexpected(value.error());
        if (value->size() > limit) return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::too_large));
        return std::optional<std::string>{std::move(*value)};
    }
    return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::changed_during_read));
#else
    std::string key(name);
    const char *p = ::getenv(key.c_str());
    if (!p) return std::optional<std::string>{};
    std::size_t n = 0; while (n <= limit && p[n] != '\0') ++n;
    if (n > limit) return std::unexpected(invalid(EnvironmentOperation::read, EnvironmentErrorCode::too_large));
    return std::optional<std::string>{std::string(p, n)};
#endif
}

std::expected<void, EnvironmentError> write_native(std::string_view name, std::string_view value, bool remove) {
#ifdef _WIN32
    auto wn = wide(name, remove ? EnvironmentOperation::unset : EnvironmentOperation::set); if (!wn) return std::unexpected(wn.error());
    std::wstring wv;
    if (!remove) { auto v = wide(value, EnvironmentOperation::set); if (!v) return std::unexpected(v.error()); wv = std::move(*v); }
    if (!::SetEnvironmentVariableW(wn->c_str(), remove ? nullptr : wv.c_str())) {
        DWORD e = ::GetLastError(); return std::unexpected(EnvironmentError(EnvironmentErrorCode::native_failure, remove ? EnvironmentOperation::unset : EnvironmentOperation::set, 0, e));
    }
    return {};
#else
    std::string key(name), val(value);
    int rc = remove ? ::unsetenv(key.c_str()) : ::setenv(key.c_str(), val.c_str(), 1);
    if (rc != 0) { int e = errno; return std::unexpected(EnvironmentError(EnvironmentErrorCode::native_failure, remove ? EnvironmentOperation::unset : EnvironmentOperation::set, 0, static_cast<std::uint32_t>(e))); }
    return {};
#endif
}
} // namespace cx::app::detail
