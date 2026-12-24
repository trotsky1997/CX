// SPDX-License-Identifier: Apache-2.0
#include <cx/app/environment.hpp>
#include <cx/app/environment_native.ipp>

namespace cx::app {
namespace detail {
using NativeResult = std::expected<std::optional<std::string>, EnvironmentError>;
NativeResult read_native(std::string_view name, std::size_t limit);
std::expected<void, EnvironmentError> write_native(std::string_view name, std::string_view value, bool remove);
}

Result<std::optional<Text>, EnvironmentError> env(TextView name, EnvReadOptions options) {
    const auto s = name.utf8();
    if (s.empty()) return std::unexpected(EnvironmentError(EnvironmentErrorCode::empty_name, EnvironmentOperation::read));
    if (s.find('=') != s.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::invalid_name, EnvironmentOperation::read, s.find('=')));
    if (s.find('\0') != s.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::embedded_nul, EnvironmentOperation::read, s.find('\0')));
    auto got = detail::read_native(s, options.max_bytes); if (!got) return std::unexpected(got.error());
    if (!*got) return std::optional<Text>{};
    auto text = Text::from_utf8(std::string_view(**got));
    if (!text) return std::unexpected(EnvironmentError(EnvironmentErrorCode::invalid_utf8, EnvironmentOperation::read, text.error().byte_offset()));
    return std::optional<Text>{std::move(*text)};
}

Result<void, EnvironmentError> set_env(TextView name, TextView value) {
    auto n = name.utf8(); auto v = value.utf8();
    if (n.empty()) return std::unexpected(EnvironmentError(EnvironmentErrorCode::empty_name, EnvironmentOperation::set));
    if (n.find('=') != n.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::invalid_name, EnvironmentOperation::set, n.find('=')));
    if (n.find('\0') != n.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::embedded_nul, EnvironmentOperation::set, n.find('\0')));
    if (v.find('\0') != v.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::embedded_nul, EnvironmentOperation::set, v.find('\0')));
    return detail::write_native(n, v, false);
}

Result<void, EnvironmentError> unset_env(TextView name) {
    auto n = name.utf8();
    if (n.empty()) return std::unexpected(EnvironmentError(EnvironmentErrorCode::empty_name, EnvironmentOperation::unset));
    if (n.find('=') != n.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::invalid_name, EnvironmentOperation::unset, n.find('=')));
    if (n.find('\0') != n.npos) return std::unexpected(EnvironmentError(EnvironmentErrorCode::embedded_nul, EnvironmentOperation::unset, n.find('\0')));
    return detail::write_native(n, {}, true);
}
} // namespace cx::app
