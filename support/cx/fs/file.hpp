#pragma once
// SPDX-License-Identifier: Apache-2.0
// Synchronous native-path file stream endpoints backed by C runtime stdio byte
// streams (fread/fwrite element size 1, ferror/feof, fflush/fclose, and
// out-of-line 64-bit cursor operations; Windows _wfopen with UTF-16 native
// paths and UCRT exclusive "wbx", POSIX std::fopen with raw native path bytes
// and "wbx").
// This is an initial C-runtime backend rather than a custom libc or syscall
// proof. Intentionally separate from support/cx/core.hpp so basic Core users
// do not parse or link stdio file stream headers.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/path.hpp>
#include <cx/core/stream.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#ifdef _WIN32
#include <cwchar>
#endif
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#endif

namespace cx::fs {

enum class WriteMode : std::uint8_t {
    // Creates a new file or immediately truncates an existing file to 0 bytes
    // upon open (even if no bytes are subsequently written).
    truncate,
    // Creates a new file or opens an existing file for appending at the end.
    append,
    // Atomically creates a new file via single exclusive open ("wbx" / L"wbx");
    // fails without modifying any existing file (never uses exists-then-open).
    create_new,
    // Open an existing file without truncation; sequential writes honor seek.
    update_existing,
};

enum class SeekOrigin : std::uint8_t {
    begin,
    current,
    end,
};

enum class FileErrorCode : std::uint8_t {
    open_failed,
    invalid_write_mode,
    closed,
    wrong_mode,
    read_failed,
    write_failed,
    flush_failed,
    close_failed,
    invalid_backend_count,
    identity_failed,
    identity_unsupported,
    position_failed,
    seek_failed,
    offset_out_of_range,
    invalid_seek_origin,
    read_at_failed,
};

enum class FileOperation : std::uint8_t {
    none,
    open_read,
    open_write,
    read_some,
    write_some,
    flush,
    close,
    identity,
    position,
    seek,
    read_at,
};

// Fixed-message typed error record for synchronous file stream operations.
// Preserves foundational 2-byte cx::Error ABI unchanged and never stores or
// echoes paths, handles, or file content.
class FileError {
    FileErrorCode kind_;
    FileOperation operation_;

  public:
    FileError() = delete;

    constexpr explicit FileError(FileErrorCode kind,
                                 FileOperation operation = FileOperation::none) noexcept
        : kind_(kind), operation_(operation) {}

    [[nodiscard]] constexpr FileErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr FileOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case FileErrorCode::open_failed:
            return "cx.fs.open_failed";
        case FileErrorCode::invalid_write_mode:
            return "cx.fs.invalid_write_mode";
        case FileErrorCode::closed:
            return "cx.fs.closed";
        case FileErrorCode::wrong_mode:
            return "cx.fs.wrong_mode";
        case FileErrorCode::read_failed:
            return "cx.fs.read_failed";
        case FileErrorCode::write_failed:
            return "cx.fs.write_failed";
        case FileErrorCode::flush_failed:
            return "cx.fs.flush_failed";
        case FileErrorCode::close_failed:
            return "cx.fs.close_failed";
        case FileErrorCode::invalid_backend_count:
            return "cx.fs.invalid_backend_count";
        case FileErrorCode::identity_failed:
            return "cx.fs.identity_failed";
        case FileErrorCode::identity_unsupported:
            return "cx.fs.identity_unsupported";
        case FileErrorCode::position_failed:
            return "cx.fs.position_failed";
        case FileErrorCode::seek_failed:
            return "cx.fs.seek_failed";
        case FileErrorCode::offset_out_of_range:
            return "cx.fs.offset_out_of_range";
        case FileErrorCode::invalid_seek_origin:
            return "cx.fs.invalid_seek_origin";
        case FileErrorCode::read_at_failed:
            return "cx.fs.read_at_failed";
        }
        return "cx.fs.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case FileOperation::none:
            return "";
        case FileOperation::open_read:
            return "open_read";
        case FileOperation::open_write:
            return "open_write";
        case FileOperation::read_some:
            return "File::read_some";
        case FileOperation::write_some:
            return "File::write_some";
        case FileOperation::flush:
            return "File::flush";
        case FileOperation::close:
            return "File::close";
        case FileOperation::identity:
            return "File::identity";
        case FileOperation::position:
            return "File::position";
        case FileOperation::seek:
            return "File::seek";
        case FileOperation::read_at:
            return "File::read_at";
        }
        return "";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        switch (kind_) {
        case FileErrorCode::open_failed:
            return "Failed to open file";
        case FileErrorCode::invalid_write_mode:
            return "Invalid file write mode";
        case FileErrorCode::closed:
            return "File stream is closed";
        case FileErrorCode::wrong_mode:
            return "File stream does not support this operation mode";
        case FileErrorCode::read_failed:
            return "Failed to read from file stream";
        case FileErrorCode::write_failed:
            return "Failed to write to file stream";
        case FileErrorCode::flush_failed:
            return "Failed to flush file stream buffer";
        case FileErrorCode::close_failed:
            return "Failed to close file stream";
        case FileErrorCode::invalid_backend_count:
            return "File backend returned an out-of-range byte count";
        case FileErrorCode::identity_failed:
            return "Failed to query file identity";
        case FileErrorCode::identity_unsupported:
            return "File identity query is unsupported on this filesystem or handle";
        case FileErrorCode::position_failed:
            return "Failed to query file stream position";
        case FileErrorCode::seek_failed:
            return "Failed to seek file stream";
        case FileErrorCode::offset_out_of_range:
            return "File stream offset is outside the supported range";
        case FileErrorCode::invalid_seek_origin:
            return "Invalid file seek origin";
        case FileErrorCode::read_at_failed:
            return "Failed to read at explicit file offset";
        }
        return "Unknown file stream error";
    }

    constexpr bool operator==(const FileError &) const noexcept = default;
};

enum class FileIdentityDomain : std::uint8_t {
    posix_dev_ino,
    windows_file_id_128,
};

// Fixed-size owning value identifying an already-open file resource for
// comparing simultaneously open handles (e.g. same-file detection).
// Includes platform domain, volume/device identifier, and full 16-byte file
// identifier (POSIX dev/inode or Windows FILE_ID_INFO VolumeSerialNumber +
// 128-bit FILE_ID_128).
// This is NOT a content hash, timestamp, durable path lookup token,
// cross-reboot identifier, or snapshot.
class FileIdentity {
    FileIdentityDomain domain_;
    std::uint64_t volume_;
    std::array<std::byte, 16> file_id_;

    constexpr FileIdentity(FileIdentityDomain domain, std::uint64_t volume,
                           std::array<std::byte, 16> file_id) noexcept
        : domain_(domain), volume_(volume), file_id_(file_id) {}

    friend class File;

  public:
    FileIdentity() = delete;

    [[nodiscard]] constexpr FileIdentityDomain domain() const noexcept { return domain_; }

    [[nodiscard]] constexpr std::uint64_t volume() const noexcept { return volume_; }

    [[nodiscard]] constexpr std::array<std::byte, 16> file_id() const noexcept { return file_id_; }

    constexpr bool operator==(const FileIdentity &) const noexcept = default;
};

class File;

[[nodiscard]] inline Result<File, FileError> open_read(const Path &path);
[[nodiscard]] inline Result<File, FileError> open_write(const Path &path, WriteMode mode);

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_FS_PRIVATE_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_FS_PRIVATE_UNSAFE_FFI
#endif
#else
#define CX_FS_PRIVATE_UNSAFE_FFI
#endif

// Move-only synchronous native-path file stream endpoint backed by C stdio.
// Satisfies cx::io Reader (in read mode) and Writer (in write mode) protocols.
// All raw FILE* primitives and audited [[cx::unsafe("ffi")]] calls are strictly
// private to File (accessible only to File methods and friend factories).
// Exposes no raw FILE*, get()/release(), or OS handle. Buffered write
// acceptance is not disk durability, and flush() calls std::fflush (not fsync).
// Explicit close() transitions the File to closed/inactive before calling
// std::fclose so failures never trigger a retry or double close; destructor
// cleanup is best-effort fallback.
class File {
    enum class FileMode : std::uint8_t {
        closed,
        read,
        write,
    };

    struct StdioReadOutcome {
        std::size_t count;
        bool err;
        bool eof;
    };

    struct StdioWriteOutcome {
        std::size_t count;
        bool err;
    };

    // Audited private C-runtime FFI primitives. Each block wraps only the
    // narrow extern "C" stdio call; all public File methods remain outside
    // unsafe blocks and external callers cannot access these private helpers.
    [[nodiscard]] static int stdio_close(std::FILE *fp) noexcept {
        if (fp == nullptr)
            return 0;
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: fp is a uniquely owned, non-null FILE* detached from its
            // RAII owner before closing so it cannot be closed twice.
            return std::fclose(fp);
        }
    }

    struct FileCloser {
        void operator()(std::FILE *fp) const noexcept {
            if (fp != nullptr) {
                (void)stdio_close(fp);
            }
        }
    };

    using OwnedFile = std::unique_ptr<std::FILE, FileCloser>;

    // Opens a native path for binary reading. Rejects empty paths before
    // invoking C runtime open so Windows UCRT's invalid parameter handler is
    // never triggered.
    [[nodiscard]] static OwnedFile open_stdio_read(const Path &path) noexcept {
        if (path.empty())
            return OwnedFile{};
        std::FILE *fp = nullptr;
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: path.native().c_str() is a non-empty, NUL-terminated
            // native path string (Path guarantees no embedded NUL), and mode is
            // a static binary mode literal without ccs translation.
#ifdef _WIN32
            fp = ::_wfopen(path.native().c_str(), L"rb");
#else
            fp = std::fopen(path.native().c_str(), "rb");
#endif
        }
        return OwnedFile(fp);
    }

    // Opens a native path for binary writing with explicit WriteMode.
    // Defensively refuses any unknown WriteMode without calling open or
    // truncating any target. Uses binary modes without ccs Unicode translation
    // or locale changes.
    [[nodiscard]] static OwnedFile open_stdio_write(const Path &path, WriteMode mode) noexcept {
        if (path.empty())
            return OwnedFile{};
        std::FILE *fp = nullptr;
#ifdef _WIN32
        const wchar_t *mode_str = nullptr;
        switch (mode) {
        case WriteMode::truncate:
            mode_str = L"wb";
            break;
        case WriteMode::append:
            mode_str = L"ab";
            break;
        case WriteMode::update_existing:
            mode_str = L"r+b";
            break;
        case WriteMode::create_new:
            mode_str = L"wbx";
            break;
        default:
            return OwnedFile{};
        }
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: path.native().c_str() is a non-empty, NUL-terminated
            // UTF-16 path string and mode_str is a validated static binary mode
            // literal ("wbx" uses UCRT exclusive _O_EXCL).
            fp = ::_wfopen(path.native().c_str(), mode_str);
        }
#else
        const char *mode_str = nullptr;
        switch (mode) {
        case WriteMode::truncate:
            mode_str = "wb";
            break;
        case WriteMode::append:
            mode_str = "ab";
            break;
        case WriteMode::update_existing:
            mode_str = "r+b";
            break;
        case WriteMode::create_new:
            mode_str = "wbx";
            break;
        default:
            return OwnedFile{};
        }
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: path.native().c_str() is a non-empty, NUL-terminated
            // native byte path and mode_str is a validated static binary mode
            // literal.
            fp = std::fopen(path.native().c_str(), mode_str);
        }
#endif
        return OwnedFile(fp);
    }

    [[nodiscard]] static StdioReadOutcome stdio_read_bytes(std::FILE *fp,
                                                           MutableBytes destination) noexcept {
        std::size_t got = 0;
        bool has_err = false;
        bool has_eof = false;
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: fp is a live owned read-mode FILE*, and destination
            // provides writable storage of destination.size() bytes for
            // element size 1.
            got = std::fread(destination.data(), std::size_t{1}, destination.size(), fp);
            has_err = (std::ferror(fp) != 0);
            has_eof = (std::feof(fp) != 0);
        }
        return StdioReadOutcome{got, has_err, has_eof};
    }

    [[nodiscard]] static StdioWriteOutcome stdio_write_bytes(std::FILE *fp,
                                                             Bytes source) noexcept {
        std::size_t wrote = 0;
        bool has_err = false;
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: fp is a live owned write-mode FILE*, and source provides
            // readable storage of source.size() bytes for element size 1.
            wrote = std::fwrite(source.data(), std::size_t{1}, source.size(), fp);
            has_err = (std::ferror(fp) != 0);
        }
        return StdioWriteOutcome{wrote, has_err};
    }

    [[nodiscard]] static bool stdio_flush(std::FILE *fp) noexcept {
        int rc = -1;
        bool has_err = true;
        CX_FS_PRIVATE_UNSAFE_FFI {
            // SAFETY: fp is a live owned write-mode FILE*.
            rc = std::fflush(fp);
            has_err = (std::ferror(fp) != 0);
        }
        return rc == 0 && !has_err;
    }

    [[nodiscard]] static Result<std::uint64_t, FileError>
    stdio_position(std::FILE *fp, FileOperation operation) noexcept;

    [[nodiscard]] static Result<void, FileError>
    stdio_seek(std::FILE *fp, std::int64_t offset, SeekOrigin origin) noexcept;

    OwnedFile handle_{};
    FileMode mode_ = FileMode::closed;
    std::optional<FileErrorCode> latched_error_{};
    bool eof_reached_ = false;

    explicit File(OwnedFile handle, FileMode mode) noexcept
        : handle_(), mode_(mode), latched_error_(), eof_reached_(false) {
        handle_.swap(handle);
    }

    friend Result<File, FileError> open_read(const Path &path);
    friend Result<File, FileError> open_write(const Path &path, WriteMode mode);

  public:
    // Default-constructed File is closed/inactive.
    File() noexcept = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;

    // Moves transfer ownership and explicitly leave the source closed/inactive.
    File(File &&other) noexcept
        : handle_(), mode_(FileMode::closed), latched_error_(), eof_reached_(false) {
        handle_.swap(other.handle_);
        mode_ = std::exchange(other.mode_, FileMode::closed);
        latched_error_ = std::exchange(other.latched_error_, std::nullopt);
        eof_reached_ = std::exchange(other.eof_reached_, false);
    }

    File &operator=(File &&other) noexcept {
        if (this != &other) {
            OwnedFile transferred{};
            transferred.swap(other.handle_);
            handle_.swap(transferred);
            mode_ = std::exchange(other.mode_, FileMode::closed);
            latched_error_ = std::exchange(other.latched_error_, std::nullopt);
            eof_reached_ = std::exchange(other.eof_reached_, false);
        }
        return *this;
    }

    ~File() = default;

    [[nodiscard]] bool is_open() const noexcept {
        return handle_ != nullptr && mode_ != FileMode::closed;
    }

    // Queries the native identity of this already-open file without changing
    // mode, cursor, buffered data, pending error state, or ownership.
    // Closed handles fail with FileErrorCode::closed without any native call.
    // Defined out of line in support/cx/fs/file_identity.ipp so platform
    // headers never leak into consumers of file.hpp.
    [[nodiscard]] Result<FileIdentity, FileError> identity() const &;
    void identity() && = delete;
    void identity() const && = delete;

    // Returns the current byte-stream cursor without changing it. Closed
    // handles and any latched stream error fail before a native call. Defined
    // out of line in support/cx/fs/file_position.ipp so platform declarations
    // never leak into consumers of file.hpp.
    [[nodiscard]] Result<std::uint64_t, FileError> position() const &;
    void position() && = delete;
    void position() const && = delete;

    // Moves the byte-stream cursor relative to begin/current/end and returns
    // its resulting non-negative position. Closed handles and any latched
    // stream error fail without a native call. A successful seek clears the
    // wrapper's EOF state; stdio may flush buffered output during the seek.
    [[nodiscard]] Result<std::uint64_t, FileError>
    seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::begin) &;
    void seek(std::int64_t, SeekOrigin) && = delete;
    void seek(std::int64_t, SeekOrigin) const && = delete;

    // Reads exact bytes via std::fread(dst.data(), 1, dst.size(), fp).
    // - Closed/wrong-mode requests fail with zero I/O.
    // - Empty destination returns Read{0, false} without probing EOF.
    // - Positive partial reads return the confirmed prefix first and latch any
    //   accompanying ferror for the next nonempty call.
    // - EOF is reported only from std::feof(fp); count 0 with neither EOF nor
    //   error returns Read{0, false} (no_progress) without fabricating EOF.
    [[nodiscard]] Result<io::Read, FileError> read_some(MutableBytes destination) & {
        if (!handle_ || mode_ == FileMode::closed)
            return std::unexpected(FileError{FileErrorCode::closed, FileOperation::read_some});
        if (mode_ != FileMode::read)
            return std::unexpected(FileError{FileErrorCode::wrong_mode, FileOperation::read_some});
        if (destination.empty())
            return io::Read{0, false};
        if (latched_error_)
            return std::unexpected(FileError{*latched_error_, FileOperation::read_some});
        if (eof_reached_)
            return io::Read{0, true};

        const std::size_t requested = destination.size();
        const StdioReadOutcome out = stdio_read_bytes(handle_.get(), destination);
        if (out.count > requested) {
            latched_error_ = FileErrorCode::invalid_backend_count;
            return std::unexpected(
                FileError{FileErrorCode::invalid_backend_count, FileOperation::read_some});
        }

        if (out.count > 0) {
            if (out.err) {
                latched_error_ = FileErrorCode::read_failed;
                return io::Read{out.count, false};
            }
            if (out.eof) {
                eof_reached_ = true;
                return io::Read{out.count, true};
            }
            return io::Read{out.count, false};
        }

        if (out.err) {
            latched_error_ = FileErrorCode::read_failed;
            return std::unexpected(
                FileError{FileErrorCode::read_failed, FileOperation::read_some});
        }
        if (out.eof) {
            eof_reached_ = true;
            return io::Read{0, true};
        }
        return io::Read{0, false};
    }
    void read_some(MutableBytes) && = delete;
    void read_some(MutableBytes) const && = delete;

    // Reads at an explicit absolute offset without advancing the sequential
    // wrapper cursor. Windows uses serialized stdio save/seek/read/restore and
    // therefore does not promise parallel cursor isolation.
    [[nodiscard]] Result<io::Read, FileError> read_at(std::uint64_t offset,
                                                       MutableBytes destination) &;
    void read_at(std::uint64_t, MutableBytes) && = delete;
    void read_at(std::uint64_t, MutableBytes) const && = delete;

    // Writes exact bytes via std::fwrite(src.data(), 1, src.size(), fp).
    // - Closed/wrong-mode requests fail with zero I/O.
    // - Empty source returns 0 without flushing or touching the stream.
    // - Positive partial writes return the confirmed accepted prefix first and
    //   latch write_failed for the next nonempty call / flush / close.
    // - Zero-byte write on nonempty source latches and fails with zero new
    //   progress.
    [[nodiscard]] Result<std::size_t, FileError> write_some(Bytes source) & {
        if (!handle_ || mode_ == FileMode::closed)
            return std::unexpected(FileError{FileErrorCode::closed, FileOperation::write_some});
        if (mode_ != FileMode::write)
            return std::unexpected(
                FileError{FileErrorCode::wrong_mode, FileOperation::write_some});
        if (source.empty())
            return std::size_t{0};
        if (latched_error_)
            return std::unexpected(FileError{*latched_error_, FileOperation::write_some});

        const std::size_t requested = source.size();
        const StdioWriteOutcome out = stdio_write_bytes(handle_.get(), source);
        if (out.count > requested) {
            latched_error_ = FileErrorCode::invalid_backend_count;
            return std::unexpected(
                FileError{FileErrorCode::invalid_backend_count, FileOperation::write_some});
        }

        if (out.count > 0) {
            if (out.err || out.count < requested) {
                latched_error_ = FileErrorCode::write_failed;
            }
            return out.count;
        }

        latched_error_ = FileErrorCode::write_failed;
        return std::unexpected(FileError{FileErrorCode::write_failed, FileOperation::write_some});
    }
    void write_some(Bytes) && = delete;
    void write_some(Bytes) const && = delete;

    // Flushes the C stdio userspace buffer via std::fflush. Does NOT provide
    // OS disk durability (not fsync / FlushFileBuffers).
    [[nodiscard]] Result<void, FileError> flush() & {
        if (!handle_ || mode_ == FileMode::closed)
            return std::unexpected(FileError{FileErrorCode::closed, FileOperation::flush});
        if (mode_ != FileMode::write)
            return std::unexpected(FileError{FileErrorCode::wrong_mode, FileOperation::flush});
        if (latched_error_)
            return std::unexpected(FileError{*latched_error_, FileOperation::flush});
        if (!stdio_flush(handle_.get())) {
            latched_error_ = FileErrorCode::flush_failed;
            return std::unexpected(FileError{FileErrorCode::flush_failed, FileOperation::flush});
        }
        return {};
    }
    void flush() && = delete;
    void flush() const && = delete;

    // Explicitly closes the file stream and reports failure. Marks File
    // closed/inactive and detaches the handle BEFORE calling std::fclose so
    // failures can never cause a retry or double close.
    [[nodiscard]] Result<void, FileError> close() & {
        if (!handle_ || mode_ == FileMode::closed)
            return std::unexpected(FileError{FileErrorCode::closed, FileOperation::close});
        const FileMode closing_mode = std::exchange(mode_, FileMode::closed);
        const std::optional<FileErrorCode> prior_error =
            std::exchange(latched_error_, std::nullopt);
        eof_reached_ = false;
        std::FILE *fp = handle_.release();
        const int rc = stdio_close(fp);
        if (rc != 0 || (closing_mode == FileMode::write && prior_error.has_value())) {
            return std::unexpected(FileError{FileErrorCode::close_failed, FileOperation::close});
        }
        return {};
    }
    void close() && = delete;
    void close() const && = delete;
};

#undef CX_FS_PRIVATE_UNSAFE_FFI

// Opens an existing native path for binary reading without narrow-string
// roundtrips or global locale codecvt.
[[nodiscard]] inline Result<File, FileError> open_read(const Path &path) {
    File::OwnedFile handle = File::open_stdio_read(path);
    if (!handle)
        return std::unexpected(FileError{FileErrorCode::open_failed, FileOperation::open_read});
    return File(std::move(handle), File::FileMode::read);
}

// Opens a native path for binary writing with explicit WriteMode semantics:
// - truncate: creates or immediately truncates existing target to 0 bytes.
// - append: creates or appends to existing target.
// - create_new: single atomic exclusive open ("wbx" / L"wbx"); fails without
//   modifying any existing target.
// Any other underlying WriteMode value fails with invalid_write_mode before I/O.
[[nodiscard]] inline Result<File, FileError> open_write(const Path &path, WriteMode mode) {
    switch (mode) {
    case WriteMode::truncate:
    case WriteMode::append:
    case WriteMode::update_existing:
    case WriteMode::create_new:
        break;
    default:
        return std::unexpected(
            FileError{FileErrorCode::invalid_write_mode, FileOperation::open_write});
    }
    File::OwnedFile handle = File::open_stdio_write(path, mode);
    if (!handle)
        return std::unexpected(FileError{FileErrorCode::open_failed, FileOperation::open_write});
    return File(std::move(handle), File::FileMode::write);
}

} // namespace cx::fs
