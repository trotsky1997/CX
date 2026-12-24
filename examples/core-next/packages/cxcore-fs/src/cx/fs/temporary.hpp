#pragma once
// SPDX-License-Identifier: Apache-2.0
// Explicit ownership for temporary files and empty directories.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/fs/file.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#endif

namespace cx::fs {

enum class TemporaryErrorCode : std::uint8_t {
    invalid_parent,
    invalid_prefix,
    parent_not_directory,
    create_failed,
    attempts_exhausted,
    file_close_failed,
    remove_failed,
};

enum class TemporaryOperation : std::uint8_t { create_file, create_directory, cleanup_file, cleanup_directory };

class TemporaryError {
    TemporaryErrorCode code_;
    TemporaryOperation operation_;
    std::error_code native_error_;

  public:
    TemporaryError() = delete;
    constexpr TemporaryError(TemporaryErrorCode code, TemporaryOperation operation,
                             std::error_code native_error = {}) noexcept
        : code_(code), operation_(operation), native_error_(native_error) {}
    [[nodiscard]] constexpr TemporaryErrorCode code_id() const noexcept { return code_; }
    [[nodiscard]] constexpr TemporaryOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs.temporary"; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (code_) {
        case TemporaryErrorCode::invalid_parent: return "cx.fs.temporary.invalid_parent";
        case TemporaryErrorCode::invalid_prefix: return "cx.fs.temporary.invalid_prefix";
        case TemporaryErrorCode::parent_not_directory: return "cx.fs.temporary.parent_not_directory";
        case TemporaryErrorCode::create_failed: return "cx.fs.temporary.create_failed";
        case TemporaryErrorCode::attempts_exhausted: return "cx.fs.temporary.attempts_exhausted";
        case TemporaryErrorCode::file_close_failed: return "cx.fs.temporary.file_close_failed";
        case TemporaryErrorCode::remove_failed: return "cx.fs.temporary.remove_failed";
        }
        return "cx.fs.temporary.unknown";
    }
    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case TemporaryOperation::create_file: return "temporary_file";
        case TemporaryOperation::create_directory: return "temporary_directory";
        case TemporaryOperation::cleanup_file: return "TemporaryFile::close_and_remove";
        case TemporaryOperation::cleanup_directory: return "TemporaryDirectory::remove";
        }
        return "";
    }
    [[nodiscard]] const std::error_code &native_error() const noexcept { return native_error_; }
};

namespace temporary_detail {
inline constexpr std::uint32_t create_attempt_limit = 64;
inline std::atomic<std::uint64_t> next_name{0};

inline bool valid_prefix(std::string_view prefix) noexcept {
    if (prefix.empty()) return false;
    for (char c : prefix)
        if (c == '\0' || c == '/' || c == '\\') return false;
    return true;
}

inline Result<void, TemporaryError> validate_parent(const Path &parent, TemporaryOperation op) {
    if (parent.empty())
        return std::unexpected(TemporaryError{TemporaryErrorCode::invalid_parent, op});
    std::error_code ec;
    const bool directory = std::filesystem::is_directory(parent.native(), ec);
    if (ec) return std::unexpected(TemporaryError{TemporaryErrorCode::create_failed, op, ec});
    if (!directory)
        return std::unexpected(TemporaryError{TemporaryErrorCode::parent_not_directory, op});
    return {};
}

inline Result<Path, TemporaryError> candidate(const Path &parent, std::string_view prefix,
                                               TemporaryOperation op) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto serial = next_name.fetch_add(1, std::memory_order_relaxed);
    std::string name(prefix);
    name.push_back('-');
    name += std::to_string(ticks);
    name.push_back('-');
    name += std::to_string(serial);
    auto leaf = Path::from_utf8(name);
    if (!leaf) return std::unexpected(TemporaryError{TemporaryErrorCode::invalid_prefix, op});
    auto path = parent.join(*leaf);
    if (!path) return std::unexpected(TemporaryError{TemporaryErrorCode::invalid_parent, op});
    return std::move(*path);
}
} // namespace temporary_detail

class TemporaryFile {
    Path path_;
    File file_;
    bool owned_ = true;

    TemporaryFile(Path path, File file) noexcept : path_(std::move(path)), file_(std::move(file)) {}
  public:
    TemporaryFile() noexcept : owned_(false) {}
    TemporaryFile(const TemporaryFile &) = delete;
    TemporaryFile &operator=(const TemporaryFile &) = delete;
    TemporaryFile(TemporaryFile &&other) noexcept
        : path_(std::move(other.path_)), file_(std::move(other.file_)),
          owned_(std::exchange(other.owned_, false)) {}
    TemporaryFile &operator=(TemporaryFile &&) = delete;
    ~TemporaryFile() {
        if (owned_) (void)close_and_remove();
    }
    [[nodiscard]] File &file() & noexcept { return file_; }
    void file() && = delete;
    void file() const && = delete;
    [[nodiscard]] const Path &path() const & noexcept { return path_; }
    void path() && = delete;
    void path() const && = delete;
    [[nodiscard]] bool owns_file() const noexcept { return owned_; }

    [[nodiscard]] static Result<TemporaryFile, TemporaryError>
    create(const Path &parent, std::string_view prefix = "cx-tmp") {
        using namespace temporary_detail;
        if (!valid_prefix(prefix))
            return std::unexpected(TemporaryError{TemporaryErrorCode::invalid_prefix, TemporaryOperation::create_file});
        auto valid = validate_parent(parent, TemporaryOperation::create_file);
        if (!valid) return std::unexpected(valid.error());
        for (std::uint32_t i = 0; i < create_attempt_limit; ++i) {
            auto path = candidate(parent, prefix, TemporaryOperation::create_file);
            if (!path) return std::unexpected(path.error());
            auto file = open_write(*path, WriteMode::create_new);
            if (file) return TemporaryFile(std::move(*path), std::move(*file));
            std::error_code ec;
            const auto status = std::filesystem::symlink_status(path->native(), ec);
            if (!ec && status.type() != std::filesystem::file_type::not_found)
                continue;
            return std::unexpected(TemporaryError{TemporaryErrorCode::create_failed,
                                                   TemporaryOperation::create_file});
        }
        return std::unexpected(TemporaryError{TemporaryErrorCode::attempts_exhausted,
                                               TemporaryOperation::create_file});
    }

    [[nodiscard]] Result<void, TemporaryError> close_and_remove() & {
        if (!owned_) return {};
        bool close_failed = false;
        if (file_.is_open()) close_failed = !file_.close();
        std::error_code ec;
        const bool removed = std::filesystem::remove(path_.native(), ec);
        if (ec || !removed)
            return std::unexpected(TemporaryError{TemporaryErrorCode::remove_failed,
                TemporaryOperation::cleanup_file,
                ec ? ec : std::make_error_code(std::errc::no_such_file_or_directory)});
        owned_ = false;
        if (close_failed)
            return std::unexpected(TemporaryError{TemporaryErrorCode::file_close_failed,
                                                   TemporaryOperation::cleanup_file});
        return {};
    }
    void close_and_remove() && = delete;
    void close_and_remove() const && = delete;

    // keep() disables path cleanup but retains the stream until destruction.
    [[nodiscard]] const Path &keep() & noexcept { owned_ = false; return path_; }
    void keep() && = delete;
    void keep() const && = delete;
    // release() transfers the path and disables cleanup; the owned stream closes on destruction.
    [[nodiscard]] Path release() & noexcept { owned_ = false; return std::move(path_); }
    void release() && = delete;
    void release() const && = delete;
};

class TemporaryDirectory {
    Path path_;
    bool owned_ = true;
    TemporaryDirectory(Path path) noexcept : path_(std::move(path)) {}
  public:
    TemporaryDirectory() noexcept : owned_(false) {}
    TemporaryDirectory(const TemporaryDirectory &) = delete;
    TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;
    TemporaryDirectory(TemporaryDirectory &&other) noexcept
        : path_(std::move(other.path_)), owned_(std::exchange(other.owned_, false)) {}
    TemporaryDirectory &operator=(TemporaryDirectory &&) = delete;
    ~TemporaryDirectory() { if (owned_) (void)remove(); }
    [[nodiscard]] const Path &path() const & noexcept { return path_; }
    void path() && = delete;
    void path() const && = delete;
    [[nodiscard]] bool owns_directory() const noexcept { return owned_; }
    [[nodiscard]] static Result<TemporaryDirectory, TemporaryError>
    create(const Path &parent, std::string_view prefix = "cx-tmp") {
        using namespace temporary_detail;
        if (!valid_prefix(prefix))
            return std::unexpected(TemporaryError{TemporaryErrorCode::invalid_prefix, TemporaryOperation::create_directory});
        auto valid = validate_parent(parent, TemporaryOperation::create_directory);
        if (!valid) return std::unexpected(valid.error());
        for (std::uint32_t i = 0; i < create_attempt_limit; ++i) {
            auto path = candidate(parent, prefix, TemporaryOperation::create_directory);
            if (!path) return std::unexpected(path.error());
            std::error_code ec;
            if (std::filesystem::create_directory(path->native(), ec))
                return TemporaryDirectory(std::move(*path));
            if (ec == std::errc::file_exists) continue;
            return std::unexpected(TemporaryError{TemporaryErrorCode::create_failed,
                                                   TemporaryOperation::create_directory, ec});
        }
        return std::unexpected(TemporaryError{TemporaryErrorCode::attempts_exhausted,
                                               TemporaryOperation::create_directory});
    }
    [[nodiscard]] Result<void, TemporaryError> remove() & {
        if (!owned_) return {};
        std::error_code ec;
        const bool removed = std::filesystem::remove(path_.native(), ec);
        if (ec) return std::unexpected(TemporaryError{TemporaryErrorCode::remove_failed,
            TemporaryOperation::cleanup_directory, ec});
        if (!removed) return std::unexpected(TemporaryError{TemporaryErrorCode::remove_failed,
            TemporaryOperation::cleanup_directory, std::make_error_code(std::errc::no_such_file_or_directory)});
        owned_ = false;
        return {};
    }
    void remove() && = delete;
    void remove() const && = delete;
    [[nodiscard]] const Path &keep() & noexcept { owned_ = false; return path_; }
    void keep() && = delete;
    void keep() const && = delete;
    [[nodiscard]] Path release() & noexcept { owned_ = false; return std::move(path_); }
    void release() && = delete;
    void release() const && = delete;
};

} // namespace cx::fs
