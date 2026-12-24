// SPDX-License-Identifier: Apache-2.0
#include "shared_memory.hpp"

#ifndef __linux__
#error "shared_memory_linux.cpp requires Linux"
#endif

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace cx::ipc {
namespace {

Error make_error(ErrorCode code, const char *operation, int native = 0,
                 const char *message = nullptr) {
    return {code, operation,
            message ? message : (native ? std::strerror(native) : "operation failed"), native};
}

Error system_error(const char *operation, int value = errno) {
    ErrorCode code = ErrorCode::system;
    switch (value) {
    case ENOENT: code = ErrorCode::not_found; break;
    case EEXIST: code = ErrorCode::already_exists; break;
    case EACCES:
    case EPERM: code = ErrorCode::permission; break;
    case EINTR: code = ErrorCode::interrupted; break;
    case ENOMEM:
    case EFBIG: code = ErrorCode::limit; break;
    default: break;
    }
    return make_error(code, operation, value);
}

Result<std::string> object_name(std::string_view name) {
    if (name.empty() || name.size() > 200)
        return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid shared-memory name length"));
    for (unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return std::unexpected(make_error(ErrorCode::invalid_endpoint, "name", 0, "invalid shared-memory name"));
    }
    return std::string("/cx-ipc-") + std::string(name);
}

Error size_error(const char *operation) {
    return make_error(ErrorCode::limit, operation, 0, "requested size is zero or exceeds the configured limit");
}

} // namespace

struct SharedMemory::Impl {
    int fd = -1;
    void *address = MAP_FAILED;
    std::size_t length = 0;
    MappingAccess mode = MappingAccess::read_only;
    std::string name;
    bool owner = false;
    dev_t device{};
    ino_t inode{};

    ~Impl() {
        if (address != MAP_FAILED) ::munmap(address, length);
        if (fd >= 0) ::close(fd);
        if (owner && !name.empty()) {
            struct stat current{};
            if (::shm_open(name.c_str(), O_RDONLY | O_CLOEXEC, 0) >= 0) {
                int check = ::shm_open(name.c_str(), O_RDONLY | O_CLOEXEC, 0);
                if (check >= 0) {
                    if (::fstat(check, &current) == 0 && current.st_dev == device && current.st_ino == inode)
                        ::shm_unlink(name.c_str());
                    ::close(check);
                }
            }
        }
    }
};

SharedMemory::SharedMemory() = default;
SharedMemory::SharedMemory(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SharedMemory::~SharedMemory() = default;
SharedMemory::SharedMemory(SharedMemory&&) noexcept = default;
SharedMemory& SharedMemory::operator=(SharedMemory&&) noexcept = default;

Result<SharedMemory> SharedMemory::create(std::string_view logical_name, std::size_t size,
                                          SharedMemoryOptions options) {
    auto named = object_name(logical_name);
    if (!named) return std::unexpected(named.error());
    if (!size || size > options.maximum_bytes || size > static_cast<std::size_t>(std::numeric_limits<off_t>::max()))
        return std::unexpected(size_error("create"));

    int fd = ::shm_open(named->c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return std::unexpected(system_error("shm_open"));
    auto fail = [&](Error error) -> Result<SharedMemory> {
        ::close(fd);
        ::shm_unlink(named->c_str());
        return std::unexpected(std::move(error));
    };
    if (::fchmod(fd, 0600) != 0) return fail(system_error("fchmod"));
    if (::ftruncate(fd, static_cast<off_t>(size)) != 0) return fail(system_error("ftruncate"));
    void *address = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (address == MAP_FAILED) return fail(system_error("mmap"));
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        auto error = system_error("fstat"); ::munmap(address, size); return fail(std::move(error));
    }
    auto impl = std::make_unique<Impl>();
    impl->fd = fd; impl->address = address; impl->length = size;
    impl->mode = MappingAccess::read_write; impl->name = std::move(*named);
    impl->owner = true; impl->device = info.st_dev; impl->inode = info.st_ino;
    return SharedMemory(std::move(impl));
}

Result<SharedMemory> SharedMemory::open(std::string_view logical_name, std::size_t size,
                                        MappingAccess access, SharedMemoryOptions options) {
    auto named = object_name(logical_name);
    if (!named) return std::unexpected(named.error());
    if (!size || size > options.maximum_bytes)
        return std::unexpected(size_error("open"));
    int flags = (access == MappingAccess::read_only ? O_RDONLY : O_RDWR) | O_CLOEXEC;
    int fd = ::shm_open(named->c_str(), flags, 0);
    if (fd < 0) return std::unexpected(system_error("shm_open"));
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        auto error = system_error("fstat"); ::close(fd); return std::unexpected(std::move(error));
    }
    if (info.st_size < 0 || static_cast<unsigned long long>(info.st_size) > options.maximum_bytes ||
        static_cast<unsigned long long>(info.st_size) < size) {
        ::close(fd);
        return std::unexpected(make_error(ErrorCode::limit, "fstat", 0, "requested length exceeds shared-memory region"));
    }
    int protection = PROT_READ | (access == MappingAccess::read_write ? PROT_WRITE : 0);
    void *address = ::mmap(nullptr, size, protection, MAP_SHARED, fd, 0);
    if (address == MAP_FAILED) {
        auto error = system_error("mmap"); ::close(fd); return std::unexpected(std::move(error));
    }
    auto impl = std::make_unique<Impl>();
    impl->fd = fd; impl->address = address; impl->length = size; impl->mode = access;
    return SharedMemory(std::move(impl));
}

bool SharedMemory::valid() const noexcept { return impl_ && impl_->address != MAP_FAILED; }
std::size_t SharedMemory::size() const noexcept { return valid() ? impl_->length : 0; }
MappingAccess SharedMemory::access() const noexcept {
    return valid() ? impl_->mode : MappingAccess::read_only;
}
::cx::Bytes SharedMemory::bytes() const & noexcept {
    return valid() ? ::cx::Bytes(static_cast<const std::byte*>(impl_->address), impl_->length) : ::cx::Bytes{};
}
Result<::cx::MutableBytes> SharedMemory::writable_bytes() & {
    if (!valid()) return std::unexpected(make_error(ErrorCode::closed, "writable_bytes"));
    if (impl_->mode != MappingAccess::read_write)
        return std::unexpected(make_error(ErrorCode::permission, "writable_bytes", 0, "mapping is read-only"));
    return ::cx::MutableBytes(static_cast<std::byte*>(impl_->address), impl_->length);
}
void SharedMemory::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
