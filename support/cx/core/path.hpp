#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx {

enum class PathErrorCode : std::uint8_t {
    embedded_nul,
    invalid_utf8,
    invalid_encoding,
    non_relative_join,
};

enum class PathOperation : std::uint8_t {
    none,
    path_native,
    path_from_utf8,
    path_to_text,
    path_join,
};

// Fixed-size owning error value for path validation, encoding conversion, and
// lexical join rejection. Preserves cx::Error and cx::TextError ABI unchanged.
// Never allocates and never stores or echoes path bytes, pointers, or strings.
class PathError {
    std::size_t offset_;
    PathErrorCode kind_;
    PathOperation operation_;
    bool has_offset_;

  public:
    PathError() = delete;

    constexpr explicit PathError(PathErrorCode kind,
                                 PathOperation operation = PathOperation::none) noexcept
        : offset_(0), kind_(kind), operation_(operation), has_offset_(false) {}

    constexpr explicit PathError(PathErrorCode kind, std::size_t offset,
                                 PathOperation operation = PathOperation::none) noexcept
        : offset_(offset), kind_(kind), operation_(operation), has_offset_(true) {}

    [[nodiscard]] static constexpr PathError
    embedded_nul(std::size_t code_unit_offset,
                 PathOperation operation = PathOperation::none) noexcept {
        return PathError(PathErrorCode::embedded_nul, code_unit_offset, operation);
    }

    [[nodiscard]] static constexpr PathError
    invalid_utf8(std::size_t byte_offset,
                 PathOperation operation = PathOperation::none) noexcept {
        return PathError(PathErrorCode::invalid_utf8, byte_offset, operation);
    }

    [[nodiscard]] static constexpr PathError
    invalid_encoding(std::size_t code_unit_offset,
                     PathOperation operation = PathOperation::none) noexcept {
        return PathError(PathErrorCode::invalid_encoding, code_unit_offset, operation);
    }

    [[nodiscard]] static constexpr PathError
    non_relative_join(PathOperation operation = PathOperation::none) noexcept {
        return PathError(PathErrorCode::non_relative_join, operation);
    }

    [[nodiscard]] constexpr PathErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr PathOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr bool has_offset() const noexcept { return has_offset_; }

    [[nodiscard]] constexpr std::size_t offset() const noexcept { return offset_; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case PathErrorCode::embedded_nul:
            return "cx.path.embedded_nul";
        case PathErrorCode::invalid_utf8:
            return "cx.path.invalid_utf8";
        case PathErrorCode::invalid_encoding:
            return "cx.path.invalid_encoding";
        case PathErrorCode::non_relative_join:
            return "cx.path.non_relative_join";
        }
        return "cx.path.unknown";
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.path"; }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case PathOperation::none:
            return "";
        case PathOperation::path_native:
            return "Path::native";
        case PathOperation::path_from_utf8:
            return "Path::from_utf8";
        case PathOperation::path_to_text:
            return "Path::to_text";
        case PathOperation::path_join:
            return "Path::join";
        }
        return "";
    }

    constexpr bool operator==(const PathError &) const noexcept = default;
};

namespace detail {

[[nodiscard]] inline std::size_t
find_first_nul_in_native(const std::filesystem::path::string_type &raw) noexcept {
    using NativeChar = std::filesystem::path::value_type;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == NativeChar{0})
            return i;
    }
    return raw.size();
}

[[nodiscard]] inline std::size_t find_first_nul_in_utf8(std::string_view input) noexcept {
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\0')
            return i;
    }
    return input.size();
}

// Locale-independent conversion from validated RFC 3629 UTF-8 to native UTF-16
// std::wstring (Windows). Caller guarantees input is valid, NUL-free UTF-8.
inline std::wstring utf8_to_utf16_unchecked(std::string_view input) {
    std::wstring out;
    out.reserve(input.size());
    std::size_t i = 0;
    const std::size_t n = input.size();
    while (i < n) {
        const auto b0 = static_cast<std::uint32_t>(static_cast<unsigned char>(input[i]));
        std::uint32_t cp = 0;
        if (b0 <= 0x7Fu) {
            cp = b0;
            i += std::size_t{1};
        } else if (b0 <= 0xDFu) {
            const auto b1 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{1}]));
            cp = ((b0 & 0x1Fu) << 6u) | (b1 & 0x3Fu);
            i += std::size_t{2};
        } else if (b0 <= 0xEFu) {
            const auto b1 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{1}]));
            const auto b2 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{2}]));
            cp = ((b0 & 0x0Fu) << 12u) | ((b1 & 0x3Fu) << 6u) | (b2 & 0x3Fu);
            i += std::size_t{3};
        } else {
            const auto b1 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{1}]));
            const auto b2 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{2}]));
            const auto b3 =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + std::size_t{3}]));
            cp = ((b0 & 0x07u) << 18u) | ((b1 & 0x3Fu) << 12u) | ((b2 & 0x3Fu) << 6u) |
                 (b3 & 0x3Fu);
            i += std::size_t{4};
        }
        if (cp <= 0xFFFFu) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            const std::uint32_t v = cp - 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u | (v >> 10u)));
            out.push_back(static_cast<wchar_t>(0xDC00u | (v & 0x3FFu)));
        }
    }
    return out;
}

inline void append_utf8_scalar(std::string &out, std::uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

// Locale-independent strict UTF-16 to UTF-8 conversion (Windows).
// Rejects any lone or unpaired surrogate code unit with its exact UTF-16
// code-unit offset rather than substituting U+FFFD.
[[nodiscard]] inline Result<std::string, PathError> utf16_to_utf8_strict(const std::wstring &raw) {
    std::string out;
    out.reserve(raw.size());
    std::size_t i = 0;
    const std::size_t n = raw.size();
    while (i < n) {
        const auto u0 = static_cast<std::uint32_t>(static_cast<std::uint16_t>(raw[i]));
        if (u0 == 0u) {
            return std::unexpected(PathError::embedded_nul(i, PathOperation::path_to_text));
        }
        if (u0 >= 0xDC00u && u0 <= 0xDFFFu) {
            return std::unexpected(PathError::invalid_encoding(i, PathOperation::path_to_text));
        }
        if (u0 >= 0xD800u && u0 <= 0xDBFFu) {
            if (n - i < std::size_t{2}) {
                return std::unexpected(
                    PathError::invalid_encoding(i, PathOperation::path_to_text));
            }
            const auto u1 =
                static_cast<std::uint32_t>(static_cast<std::uint16_t>(raw[i + std::size_t{1}]));
            if (u1 < 0xDC00u || u1 > 0xDFFFu) {
                return std::unexpected(
                    PathError::invalid_encoding(i, PathOperation::path_to_text));
            }
            const std::uint32_t cp =
                0x10000u + (((u0 - 0xD800u) << 10u) | (u1 - 0xDC00u));
            append_utf8_scalar(out, cp);
            i += std::size_t{2};
            continue;
        }
        append_utf8_scalar(out, u0);
        i += std::size_t{1};
    }
    return out;
}

[[nodiscard]] inline std::filesystem::path
utf8_to_native_path_for(std::type_identity<char>, std::string_view input) {
    return std::filesystem::path(std::string(input));
}

template <class W = wchar_t>
    requires(std::same_as<W, wchar_t> && sizeof(W) == 2)
[[nodiscard]] inline std::filesystem::path
utf8_to_native_path_for(std::type_identity<W>, std::string_view input) {
    return std::filesystem::path(utf8_to_utf16_unchecked(input));
}

[[nodiscard]] inline Result<Text, PathError> native_string_to_text(const std::string &raw) {
    auto txt = Text::from_utf8(std::string_view(raw));
    if (!txt) {
        return std::unexpected(
            PathError::invalid_utf8(txt.error().byte_offset(), PathOperation::path_to_text));
    }
    return std::move(*txt);
}

template <class W = wchar_t>
    requires(std::same_as<W, wchar_t> && sizeof(W) == 2)
[[nodiscard]] inline Result<Text, PathError>
native_string_to_text(const std::basic_string<W> &raw) {
    auto utf8 = utf16_to_utf8_strict(raw);
    if (!utf8) {
        return std::unexpected(utf8.error());
    }
    auto txt = Text::from_utf8(std::string_view(*utf8));
    if (!txt) {
        return std::unexpected(
            PathError::invalid_utf8(txt.error().byte_offset(), PathOperation::path_to_text));
    }
    return std::move(*txt);
}

} // namespace detail

// Owning checked native filesystem path representation.
// Privately owns std::filesystem::path and guarantees no embedded native NUL
// code units. Preserves platform-native encoding (raw bytes on POSIX, UTF-16
// on Windows) and platform-native separator semantics without automatic
// normalization or filesystem queries.
// Result<..., PathError> reports validation, encoding, and lexical join errors
// and does not imply noexcept: standard allocation failures propagate normally.
class Path {
    std::filesystem::path path_;

    explicit Path(std::filesystem::path path) noexcept : path_(std::move(path)) {}

  public:
    Path() noexcept = default;
    Path(const Path &) = default;
    Path &operator=(const Path &) = default;

    // Move construction and assignment explicitly empty the moved-from Path
    // via swap so both source and destination remain valid, NUL-free paths.
    Path(Path &&other) noexcept : path_() { path_.swap(other.path_); }

    Path &operator=(Path &&other) noexcept {
        if (this != &other) {
            std::filesystem::path transferred{};
            transferred.swap(other.path_);
            path_.swap(transferred);
        }
        return *this;
    }

    ~Path() = default;

    // Adopt a platform-native path after rejecting embedded native NUL.
    // Preserves non-UTF-8 POSIX byte names and native Windows UTF-16 verbatim.
    [[nodiscard]] static Result<Path, PathError> native(std::filesystem::path input) {
        const std::size_t nul_at = detail::find_first_nul_in_native(input.native());
        if (nul_at != input.native().size()) {
            return std::unexpected(PathError::embedded_nul(nul_at, PathOperation::path_native));
        }
        return Path(std::move(input));
    }

    // Construct a native path from strict UTF-8 without embedded NUL.
    // Uses locale-independent conversion (raw bytes on POSIX, UTF-16 on Windows).
    [[nodiscard]] static Result<Path, PathError> from_utf8(std::string_view input) {
        const std::size_t nul_at = detail::find_first_nul_in_utf8(input);
        if (nul_at != input.size()) {
            return std::unexpected(PathError::embedded_nul(nul_at, PathOperation::path_from_utf8));
        }
        const std::size_t invalid_at = detail::find_first_invalid_utf8(input);
        if (invalid_at != input.size()) {
            return std::unexpected(
                PathError::invalid_utf8(invalid_at, PathOperation::path_from_utf8));
        }
        return Path(detail::utf8_to_native_path_for(
            std::type_identity<std::filesystem::path::value_type>{}, input));
    }

    // Bounded arrays keep interior NUL; owning results copy before return.
    template <std::size_t N>
        requires(N > 0)
    [[nodiscard]] static Result<Path, PathError> from_utf8(const char (&input)[N]) {
        const std::size_t size = input[N - 1] == '\0' ? N - 1 : N;
        return from_utf8(std::string_view(input, size));
    }

    static void from_utf8(std::nullptr_t) = delete;

    // Lossless locale-independent conversion to validated owning UTF-8 Text.
    // Rejects non-UTF-8 POSIX byte names (cx.path.invalid_utf8) and ill-formed
    // Windows UTF-16 surrogates (cx.path.invalid_encoding) rather than replacing.
    [[nodiscard]] Result<Text, PathError> to_text() const {
        return detail::native_string_to_text(path_.native());
    }

    // Lvalue-only read-only borrow of the native std::filesystem::path.
    // Rvalue and const-rvalue borrows are deleted to prevent dangling references.
    [[nodiscard]] const std::filesystem::path &native() const & noexcept { return path_; }
    void native() && = delete;
    void native() const && = delete;

    [[nodiscard]] bool empty() const noexcept { return path_.empty(); }

    [[nodiscard]] bool is_absolute() const noexcept { return path_.is_absolute(); }

    // Lexical join rejecting any operand with a root name, root directory, or
    // absolute prefix (including Windows drive-relative paths like C:foo).
    // Does not normalize, resolve symlinks, query the filesystem, or prove
    // directory containment (e.g. ".." segments are preserved lexically).
    [[nodiscard]] Result<Path, PathError> join(const Path &relative) const {
        if (relative.path_.has_root_name() || relative.path_.has_root_directory() ||
            relative.path_.is_absolute()) {
            return std::unexpected(PathError::non_relative_join(PathOperation::path_join));
        }
        return Path(path_ / relative.path_);
    }

    // Lexical parent path (may return empty Path; never queries the filesystem).
    [[nodiscard]] Path parent() const { return Path(path_.parent_path()); }

    // Lexical filename component (may return empty Path; never queries the filesystem).
    [[nodiscard]] Path filename() const { return Path(path_.filename()); }

    // Exact native representation equality (no implicit lexical normalization).
    bool operator==(const Path &other) const noexcept {
        return path_.native() == other.path_.native();
    }
};

} // namespace cx
