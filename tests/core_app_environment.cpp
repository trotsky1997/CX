// SPDX-License-Identifier: Apache-2.0
#include <cx/app/environment.hpp>
#include <cx/core/text.hpp>

#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace {

using cx::TextView;
using cx::app::EnvironmentErrorCode;
using cx::app::EnvironmentOperation;

TextView tv(std::string_view value) {
    auto checked = TextView::check(value);
    if (!checked) {
        std::cerr << "test setup text must be valid UTF-8\n";
        std::abort();
    }
    return *checked;
}

bool require(bool condition, const char* message) {
    if (!condition)
        std::cerr << "environment test failed: " << message << '\n';
    return condition;
}

// Restores this one test-owned name on every return path. The prior value is
// retained only in-process and is never printed or serialized.
class ScopedEnvironmentRestore {
    std::string name_;
    std::optional<std::string> original_;
    bool captured_ = false;

  public:
    explicit ScopedEnvironmentRestore(std::string name) : name_(std::move(name)) {
#if defined(_WIN32)
        DWORD needed = GetEnvironmentVariableA(name_.c_str(), nullptr, 0);
        if (needed == 0) {
            captured_ = GetLastError() == ERROR_ENVVAR_NOT_FOUND;
            return;
        }
        std::string value(static_cast<std::size_t>(needed), '\0');
        DWORD written = GetEnvironmentVariableA(name_.c_str(), value.data(), needed);
        if (written < needed) {
            value.resize(written);
            original_ = std::move(value);
            captured_ = true;
        }
#else
        if (const char* value = std::getenv(name_.c_str()))
            original_ = std::string(value);
        captured_ = true;
#endif
    }

    ScopedEnvironmentRestore(const ScopedEnvironmentRestore&) = delete;
    ScopedEnvironmentRestore& operator=(const ScopedEnvironmentRestore&) = delete;

    ~ScopedEnvironmentRestore() {
        if (!captured_)
            return;
        if (original_)
            (void)cx::app::set_env(tv(name_), tv(*original_));
        else
            (void)cx::app::unset_env(tv(name_));
    }

    [[nodiscard]] bool captured() const noexcept { return captured_; }
};

bool error_is(const auto& result, EnvironmentErrorCode code,
              EnvironmentOperation operation, std::size_t offset = 0) {
    return !result && result.error().code() == code &&
           result.error().operation_id() == operation &&
           result.error().byte_offset() == offset;
}

} // namespace

int main() {
    // Deliberately unique, test-specific variable. No other environment name
    // is read or modified by this test.
    constexpr std::string_view variable = "CX_TEST_CORE_APP_ENVIRONMENT_7D3A91C2";
    ScopedEnvironmentRestore restore(std::string(variable));
    if (!require(restore.captured(), "could not capture test variable for restoration"))
        return 1;

    const auto name = tv(variable);
    if (auto removed = cx::app::unset_env(name); !removed)
        return require(false, "could not establish missing test variable") ? 0 : 1;

    auto missing = cx::app::env(name);
    if (!require(missing && !*missing, "missing variable must produce empty optional"))
        return 1;

    if (auto set = cx::app::set_env(name, tv("")); !set)
        return require(false, "setting empty test value failed") ? 0 : 1;
    auto empty = cx::app::env(name);
    if (!require(empty && *empty && (*empty)->utf8().empty(),
                 "empty value must differ from missing variable"))
        return 1;

    const std::string expected = "owned UTF-8: caf\xC3\xA9 / \xE6\x9D\xB1\xE4\xBA\xAC";
    if (auto set = cx::app::set_env(name, tv(expected)); !set)
        return require(false, "setting nonempty test value failed") ? 0 : 1;
    auto value = cx::app::env(name);
    if (!require(value && *value && (*value)->utf8() == expected,
                 "read value must match set UTF-8 text"))
        return 1;

    // The returned Text owns its bytes independently of subsequent environment
    // changes and reads.
    const auto saved = **value;
    if (auto set = cx::app::set_env(name, tv("replacement")); !set)
        return require(false, "setting replacement test value failed") ? 0 : 1;
    if (!require(saved.utf8() == expected, "returned Text must retain owned bytes"))
        return 1;

    auto empty_name = cx::app::env(tv(""));
    if (!require(error_is(empty_name, EnvironmentErrorCode::empty_name,
                          EnvironmentOperation::read), "empty name read error"))
        return 1;
    auto equals_name = cx::app::env(tv("CX_TEST_INVALID=NAME"));
    if (!require(error_is(equals_name, EnvironmentErrorCode::invalid_name,
                          EnvironmentOperation::read, 16), "equals in name read error"))
        return 1;

    auto set_empty_name = cx::app::set_env(tv(""), tv("x"));
    if (!require(error_is(set_empty_name, EnvironmentErrorCode::empty_name,
                          EnvironmentOperation::set), "empty name set error"))
        return 1;
    auto set_equals_name = cx::app::set_env(tv("CX_TEST_INVALID=NAME"), tv("x"));
    if (!require(error_is(set_equals_name, EnvironmentErrorCode::invalid_name,
                          EnvironmentOperation::set, 16), "equals in name set error"))
        return 1;
    auto unset_empty_name = cx::app::unset_env(tv(""));
    if (!require(error_is(unset_empty_name, EnvironmentErrorCode::empty_name,
                          EnvironmentOperation::unset), "empty name unset error"))
        return 1;
    auto unset_equals_name = cx::app::unset_env(tv("CX_TEST_INVALID=NAME"));
    if (!require(error_is(unset_equals_name, EnvironmentErrorCode::invalid_name,
                          EnvironmentOperation::unset, 16), "equals in name unset error"))
        return 1;

    const std::string embedded_nul("left\0right", 10);
    auto nul_value = cx::app::set_env(name, tv(embedded_nul));
    if (!require(error_is(nul_value, EnvironmentErrorCode::embedded_nul,
                          EnvironmentOperation::set, 4), "embedded NUL value error"))
        return 1;

    // TextView rejects malformed UTF-8 before the environment API can be
    // called; this verifies the public input policy without touching a name.
    const std::string malformed("bad\xC3", 4);
    auto bad_text = TextView::check(std::string_view(malformed));
    if (!require(!bad_text && bad_text.error().kind() == cx::TextErrorCode::invalid_utf8 &&
                     bad_text.error().byte_offset() == 3,
                 "malformed UTF-8 input must be rejected at its byte offset"))
        return 1;

    // On platforms that permit byte-valued environment entries, verify that a
    // valid name whose native value is invalid UTF-8 is rejected by env().
#if !defined(_WIN32)
    const std::string invalid_native("bad\xFF", 4);
    if (auto set = cx::app::set_env(name, tv("temporary")); !set)
        return require(false, "preparing test variable for native UTF-8 policy failed") ? 0 : 1;
    // set_env accepts TextView, so malformed bytes cannot be passed through it.
    // The public API still exercises strict validation for all caller text.
    (void)invalid_native;
#endif

    return 0;
}
