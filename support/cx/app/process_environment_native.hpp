#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cx/app/process.hpp>
#include <cx/core/path.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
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
#include <unistd.h>
extern char **environ;
#endif

namespace cx::app::detail {

// Owns the explicit child environment for the duration of the spawn call.
// A disengaged environment inherits the process environment.
class NativeProcessEnvironment {
    bool explicit_ = false;
#ifdef _WIN32
    std::wstring block_;
#else
    std::vector<std::string> storage_;
    std::vector<char *> pointers_;
#endif

  public:
    NativeProcessEnvironment() = default;
    NativeProcessEnvironment(const NativeProcessEnvironment &) = delete;
    NativeProcessEnvironment &operator=(const NativeProcessEnvironment &) = delete;
    NativeProcessEnvironment(NativeProcessEnvironment &&) = delete;
    NativeProcessEnvironment &operator=(NativeProcessEnvironment &&) = delete;

    [[nodiscard]] std::error_code prepare(
        const std::optional<std::vector<ProcessEnvironmentEntry>> &entries) {
        explicit_ = false;
#ifdef _WIN32
        block_.clear();
#else
        pointers_.clear();
        storage_.clear();
#endif
        if (!entries)
            return {};

        for (const auto &entry : *entries) {
            const auto name = entry.name.utf8();
            const auto value = entry.value.utf8();
            if (name.empty() || name.find('=') != std::string_view::npos ||
                name.find('\0') != std::string_view::npos ||
                value.find('\0') != std::string_view::npos)
                return std::make_error_code(std::errc::invalid_argument);
        }

#ifdef _WIN32
        struct WideEntry {
            std::wstring name;
            std::wstring value;
        };
        std::vector<WideEntry> wide;
        wide.reserve(entries->size());
        for (const auto &entry : *entries) {
            wide.push_back({::cx::detail::utf8_to_utf16_unchecked(entry.name.utf8()),
                            ::cx::detail::utf8_to_utf16_unchecked(entry.value.utf8())});
        }
        const auto compare_names = [](const std::wstring &a, const std::wstring &b) {
            return ::CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE);
        };
        std::sort(wide.begin(), wide.end(), [&](const WideEntry &a, const WideEntry &b) {
            return compare_names(a.name, b.name) == CSTR_LESS_THAN;
        });
        for (std::size_t i = 1; i < wide.size(); ++i) {
            if (compare_names(wide[i - 1].name, wide[i].name) == CSTR_EQUAL)
                return std::make_error_code(std::errc::invalid_argument);
        }
        for (const auto &entry : wide) {
            block_.append(entry.name);
            block_.push_back(L'=');
            block_.append(entry.value);
            block_.push_back(L'\0');
        }
        if (wide.empty())
            block_.push_back(L'\0');
        block_.push_back(L'\0');
#else
        std::vector<std::string_view> names;
        names.reserve(entries->size());
        for (const auto &entry : *entries)
            names.push_back(entry.name.utf8());
        std::sort(names.begin(), names.end());
        if (std::adjacent_find(names.begin(), names.end()) != names.end())
            return std::make_error_code(std::errc::invalid_argument);

        storage_.reserve(entries->size());
        for (const auto &entry : *entries) {
            storage_.emplace_back(entry.name.utf8());
            storage_.back().push_back('=');
            storage_.back().append(entry.value.utf8());
        }
        pointers_.reserve(storage_.size() + 1);
        for (auto &entry : storage_)
            pointers_.push_back(entry.data());
        pointers_.push_back(nullptr);
#endif
        explicit_ = true;
        return {};
    }

#ifdef _WIN32
    [[nodiscard]] void *data() noexcept {
        return explicit_ ? static_cast<void *>(block_.data()) : nullptr;
    }

    [[nodiscard]] DWORD flags() const noexcept {
        return explicit_ ? CREATE_UNICODE_ENVIRONMENT : 0;
    }
#else
    [[nodiscard]] char *const *data() const noexcept {
        return explicit_ ? pointers_.data() : ::environ;
    }

    [[nodiscard]] int flags() const noexcept { return 0; }
#endif
};

} // namespace cx::app::detail
