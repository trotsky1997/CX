#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>
#include <cxc/system.h>

namespace cx {

enum class FsStatus {
    ok, invalid_path, invalid_handle, not_found, already_exists,
    capacity, not_regular, io_error, durability_error
};

// Actual calls and successful byte transfers (including an overflow probe).
// system_error/cleanup_error are positive Linux errno, zero when absent.
// published means rename succeeded, durable means the subsequent directory
// fsync succeeded. A failure after publication cannot undo that rename.
struct FsWork {
    int system_error = 0;
    int cleanup_error = 0;
    int bytes_read = 0;
    int bytes_written = 0;
    int open_calls = 0;
    int read_calls = 0;
    int write_calls = 0;
    int sync_calls = 0;
    int close_calls = 0;
    int rename_calls = 0;
    int cleanup_calls = 0;
    bool published = false;
    bool durable = false;
};

// One owned portable ASCII path component, not a slash-separated path.
// No ambient absolute path or parent traversal, embedded NUL or implicit
// truncation. A failed assignment preserves the old valid name.
class LeafName {
    char name_[64]{};
    int size_ = 0;
    friend class LocalDirectory;

    static bool allowed(unsigned int byte) noexcept {
        return (byte >= 'a' && byte <= 'z') ||
               (byte >= 'A' && byte <= 'Z') ||
               (byte >= '0' && byte <= '9') ||
               byte == '_' || byte == '-' || byte == '.';
    }

    bool same(const LeafName& other) const noexcept {
        if (size_ != other.size_) return false;
        for (int i = 0; i < size_; ++i)
            if (name_[i] != other.name_[i]) return false;
        return true;
    }

public:
    [[nodiscard]] bool assign(const ByteBuffer& input) noexcept {
        const int count = input.size();
        if (count < 1 || count > 63) return false;
        char staged[64]{};
        for (int i = 0; i < count; ++i) {
            unsigned int byte = 0;
            if (!input.try_read(i, byte) || !allowed(byte)) return false;
            staged[i] = static_cast<char>(byte);
        }
        if (staged[0] == '.' && (count == 1 || (count == 2 && staged[1] == '.')))
            return false;
        for (int i = 0; i < count; ++i) name_[i] = staged[i];
        name_[count] = 0;
        size_ = count;
        return true;
    }
    [[nodiscard]] bool valid() const noexcept { return size_ != 0; }
    [[nodiscard]] int size() const noexcept { return size_; }
};

namespace filesystem_detail {

inline FsStatus status(int code) noexcept {
    if (code == -2) return FsStatus::not_found;       // ENOENT
    if (code == -17) return FsStatus::already_exists; // EEXIST
    if (code == -20 || code == -21 || code == -22 || code == -40)
        return FsStatus::not_regular;                // ENOTDIR/EISDIR/EINVAL/ELOOP
    if (code == -9) return FsStatus::invalid_handle; // EBADF
    return FsStatus::io_error;
}

// Sole owner of a native descriptor. Linux close must not be retried on
// failure: the descriptor has already been released except for EBADF.
class Fd {
    int fd_ = -1;
public:
    Fd() noexcept = default;
    explicit Fd(int fd) noexcept : fd_(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& source) noexcept : fd_(source.fd_) { source.fd_ = -1; }

    Fd& operator=(Fd&& source) noexcept {
        if (this != &source) {
            (void)close();
            fd_ = source.fd_;
            source.fd_ = -1;
        }
        return *this;
    }

    ~Fd() { (void)close(); }
    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }
    [[nodiscard]] int get() const noexcept { return fd_; }
    void adopt(int fd) noexcept { fd_ = fd; }
    int close() noexcept {
        if (fd_ < 0) return 0;
        const int fd = fd_;
        fd_ = -1;
        return cx_sys_fs_close(fd);
    }
};

inline FsStatus report(int code, FsWork& work) noexcept {
    work.system_error = code < 0 ? -code : 0;
    return status(code);
}

inline int close_file(Fd& file, FsWork& work) noexcept {
    if (!file.valid()) return 0;
    ++work.close_calls;
    return file.close();
}

inline int sync_file(int fd, FsWork& work) noexcept {
    int result = -4; // EINTR
    for (int attempt = 0; attempt < 128; ++attempt) {
        ++work.sync_calls;
        result = cx_sys_fs_sync(fd);
        if (result != -4) break;
    }
    return result;
}

} // namespace filesystem_detail

// Explicitly selected local directory. It owns and pins the directory
// descriptor, and all data names are single validated leaf components.
// Ordinary Native external C ABI only: not a general Strict proof or a
// defense against a hostile concurrently modified directory.
class LocalDirectory {
    filesystem_detail::Fd directory_;

    FsStatus open_root(const char* name, int& error) noexcept {
        error = 0;
        if (directory_.valid()) return FsStatus::invalid_handle;
        const int fd = cx_sys_fs_open_dir(name);
        if (fd < 0) {
            error = -fd;
            return filesystem_detail::status(fd);
        }
        directory_.adopt(fd);
        return FsStatus::ok;
    }

    FsStatus cleanup(filesystem_detail::Fd& file, const LeafName& temporary,
                     FsStatus failure, FsWork& work) noexcept {
        const int close_result = filesystem_detail::close_file(file, work);
        if (close_result < 0) work.cleanup_error = -close_result;
        ++work.cleanup_calls;
        const int removed = cx_sys_fs_unlink(directory_.get(), temporary.name_);
        if (removed < 0 && work.cleanup_error == 0) work.cleanup_error = -removed;
        return failure;
    }

public:
    LocalDirectory() noexcept = default;
    LocalDirectory(const LocalDirectory&) = delete;
    LocalDirectory& operator=(const LocalDirectory&) = delete;
    LocalDirectory(LocalDirectory&& source) noexcept
        : directory_(static_cast<filesystem_detail::Fd&&>(source.directory_)) {}
    LocalDirectory& operator=(LocalDirectory&& source) noexcept {
        directory_ = static_cast<filesystem_detail::Fd&&>(source.directory_);
        return *this;
    }

    [[nodiscard]] bool valid() const noexcept { return directory_.valid(); }

    // The root is explicitly current working directory or a single child
    // of it. Open a new handle only when closed, preserving prior ownership.
    [[nodiscard]] FsStatus open_current(int& error) noexcept {
        return open_root(".", error);
    }
    [[nodiscard]] FsStatus open(const LeafName& leaf, int& error) noexcept {
        error = 0;
        if (!leaf.valid()) return FsStatus::invalid_path;
        return open_root(leaf.name_, error);
    }
    [[nodiscard]] FsStatus close(int& error) noexcept {
        const int result = directory_.close();
        error = result < 0 ? -result : 0;
        return result == 0 ? FsStatus::ok : filesystem_detail::status(result);
    }

    // Whole-file bounded read. Reserve the caller's logical capacity, read
    // at most that many bytes plus one overflow-probe byte, and publish only
    // after EOF and successful close. Partial reads/EINTR are handled without
    // unbounded attempts. Output's previous bytes/capacity survive refusal.
    [[nodiscard]] FsStatus read(const LeafName& leaf, ByteBuffer& output,
                                FsWork& work) const noexcept {
        work = FsWork{};
        if (!leaf.valid()) return FsStatus::invalid_path;
        if (!directory_.valid()) return FsStatus::invalid_handle;
        ++work.open_calls;
        const int opened = cx_sys_fs_open_read(directory_.get(), leaf.name_);
        if (opened < 0) return filesystem_detail::report(opened, work);
        filesystem_detail::Fd file(opened);

        unsigned char bytes[64]{};
        unsigned char extra = 0;
        const int limit = output.capacity();
        int count = 0;
        bool eof = false;
        FsStatus failure = FsStatus::ok;
        for (int attempt = 0; attempt < 128; ++attempt) {
            const bool probe = count == limit;
            const unsigned int amount = probe ? 1u : static_cast<unsigned int>(limit - count);
            unsigned char* target = probe ? &extra : bytes + count;
            ++work.read_calls;
            const int got = cx_sys_fs_read(file.get(), target, amount);
            if (got == -4) continue; // EINTR
            if (got < 0) {
                failure = filesystem_detail::report(got, work);
                break;
            }
            if (got == 0) { eof = true; break; }
            if (static_cast<unsigned int>(got) > amount) {
                failure = FsStatus::io_error;
                break;
            }
            work.bytes_read += got;
            if (probe) { failure = FsStatus::capacity; break; }
            count += got;
        }
        const int closed = filesystem_detail::close_file(file, work);
        if (closed < 0) {
            if (failure == FsStatus::ok) failure = filesystem_detail::report(closed, work);
            else work.cleanup_error = -closed;
        }
        if (failure != FsStatus::ok) return failure;
        if (!eof) return FsStatus::io_error;

        ByteBuffer staged;
        if (!staged.try_set_capacity(limit)) return FsStatus::capacity;
        for (int i = 0; i < count; ++i)
            if (!staged.try_append(bytes[i])) return FsStatus::capacity;
        return output.try_replace(staged) ? FsStatus::ok : FsStatus::capacity;
    }

    // Atomic replacement in the selected directory: exclusive temp, actual
    // bounded writes and sync, close, atomic rename, then directory sync.
    // Existing temp is never removed; prepublication failure cleans up only
    // a temp actually acquired by this call. If cleanup fails, report it.
    [[nodiscard]] FsStatus atomic_replace(const LeafName& target, const LeafName& temporary,
                                          const ByteBuffer& input, FsWork& work) noexcept {
        work = FsWork{};
        if (!target.valid() || !temporary.valid() || target.same(temporary))
            return FsStatus::invalid_path;
        if (!directory_.valid()) return FsStatus::invalid_handle;

        unsigned char bytes[64]{};
        const int length = input.size();
        for (int i = 0; i < length; ++i) {
            unsigned int byte = 0;
            if (!input.try_read(i, byte)) return FsStatus::io_error;
            bytes[i] = static_cast<unsigned char>(byte);
        }
        ++work.open_calls;
        const int opened = cx_sys_fs_open_exclusive(directory_.get(), temporary.name_);
        if (opened < 0) return filesystem_detail::report(opened, work);
        filesystem_detail::Fd file(opened);

        int done = 0;
        for (int attempt = 0; done < length && attempt < 128; ++attempt) {
            const unsigned int amount = static_cast<unsigned int>(length - done);
            ++work.write_calls;
            const int written = cx_sys_fs_write(file.get(), bytes + done, amount);
            if (written == -4) continue;
            if (written < 0)
                return cleanup(file, temporary, filesystem_detail::report(written, work), work);
            if (written == 0 || static_cast<unsigned int>(written) > amount)
                return cleanup(file, temporary, FsStatus::io_error, work);
            done += written;
            work.bytes_written += written;
        }
        if (done != length) return cleanup(file, temporary, FsStatus::io_error, work);
        const int synced = filesystem_detail::sync_file(file.get(), work);
        if (synced < 0)
            return cleanup(file, temporary, filesystem_detail::report(synced, work), work);
        const int closed = filesystem_detail::close_file(file, work);
        if (closed < 0)
            return cleanup(file, temporary, filesystem_detail::report(closed, work), work);

        ++work.rename_calls;
        const int renamed = cx_sys_fs_rename(directory_.get(), temporary.name_, target.name_);
        if (renamed < 0)
            return cleanup(file, temporary, filesystem_detail::report(renamed, work), work);
        work.published = true;
        const int dir_synced = filesystem_detail::sync_file(directory_.get(), work);
        if (dir_synced < 0) {
            work.system_error = -dir_synced;
            return FsStatus::durability_error;
        }
        work.durable = true;
        return FsStatus::ok;
    }
};

} // namespace cx
