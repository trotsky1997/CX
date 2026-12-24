// SPDX-License-Identifier: Apache-2.0
#include "shared_memory.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <cstddef>
#include <cstdint>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif

namespace cx::ipc {
namespace {
Error native_error(const char* operation, DWORD code) {
    ErrorCode kind = ErrorCode::system;
    switch (code) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: kind = ErrorCode::not_found; break;
    case ERROR_ALREADY_EXISTS: kind = ErrorCode::already_exists; break;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD: kind = ErrorCode::permission; break;
    }
    return {kind, operation, std::system_category().message(static_cast<int>(code)),
            static_cast<int>(code)};
}

Result<std::wstring> mapping_name(std::string_view name, std::size_t size,
                                  SharedMemoryOptions options) {
    if (name.empty() || name.size() > 120)
        return std::unexpected(Error{ErrorCode::invalid_endpoint, "mapping_name", "Invalid name length"});
    std::wstring result = L"Local\\cx-ipc-shm-";
    for (unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'))
            return std::unexpected(Error{ErrorCode::invalid_endpoint, "mapping_name", "Invalid name character"});
        result.push_back(static_cast<wchar_t>(c));
    }
    if (!size || size > options.maximum_bytes)
        return std::unexpected(Error{ErrorCode::limit, "mapping_size", "Invalid mapping size"});
    return result;
}

struct Token {
    HANDLE handle = nullptr;
    ~Token() { if (handle) CloseHandle(handle); }
};
}

struct SharedMemory::Impl {
    HANDLE mapping = nullptr;
    void* view = nullptr;
    std::size_t length = 0;
    MappingAccess mode = MappingAccess::read_only;
    ~Impl() {
        if (view) UnmapViewOfFile(view);
        if (mapping) CloseHandle(mapping);
    }
};

SharedMemory::SharedMemory() = default;
SharedMemory::SharedMemory(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SharedMemory::~SharedMemory() = default;
SharedMemory::SharedMemory(SharedMemory&&) noexcept = default;
SharedMemory& SharedMemory::operator=(SharedMemory&&) noexcept = default;

Result<SharedMemory> SharedMemory::create(std::string_view name, std::size_t size,
                                         SharedMemoryOptions options) {
    auto full = mapping_name(name, size, options);
    if (!full) return std::unexpected(full.error());
    Token token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.handle))
        return std::unexpected(native_error("OpenProcessToken", GetLastError()));
    DWORD needed = 0;
    GetTokenInformation(token.handle, TokenUser, nullptr, 0, &needed);
    if (!needed) return std::unexpected(native_error("GetTokenInformation", GetLastError()));
    std::vector<std::byte> user_data(needed);
    if (!GetTokenInformation(token.handle, TokenUser, user_data.data(), needed, &needed))
        return std::unexpected(native_error("GetTokenInformation", GetLastError()));
    PSID sid = reinterpret_cast<TOKEN_USER*>(user_data.data())->User.Sid;
    const DWORD acl_size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + GetLengthSid(sid);
    std::vector<std::byte> acl_data(acl_size);
    auto* acl = reinterpret_cast<PACL>(acl_data.data());
    SECURITY_DESCRIPTOR descriptor{};
    if (!InitializeAcl(acl, acl_size, ACL_REVISION) ||
        !AddAccessAllowedAce(acl, ACL_REVISION, FILE_MAP_READ | FILE_MAP_WRITE, sid) ||
        !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorOwner(&descriptor, sid, FALSE) ||
        !SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE) ||
        !SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED))
        return std::unexpected(native_error("mapping_security", GetLastError()));
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor, FALSE};
    auto impl = std::make_unique<Impl>();
    const auto length = static_cast<std::uint64_t>(size);
    SetLastError(ERROR_SUCCESS);
    impl->mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE,
                                      static_cast<DWORD>(length >> 32), static_cast<DWORD>(length), full->c_str());
    const DWORD error = GetLastError();
    if (!impl->mapping) return std::unexpected(native_error("CreateFileMappingW", error));
    // CreateFileMapping can return a handle to an existing object. Never map it.
    if (error == ERROR_ALREADY_EXISTS)
        return std::unexpected(native_error("CreateFileMappingW", error));
    impl->view = MapViewOfFile(impl->mapping, FILE_MAP_WRITE, 0, 0, size);
    if (!impl->view) return std::unexpected(native_error("MapViewOfFile", GetLastError()));
    impl->length = size;
    impl->mode = MappingAccess::read_write;
    return SharedMemory(std::move(impl));
}

Result<SharedMemory> SharedMemory::open(std::string_view name, std::size_t size,
                                       MappingAccess access, SharedMemoryOptions options) {
    auto full = mapping_name(name, size, options);
    if (!full) return std::unexpected(full.error());
    if (access != MappingAccess::read_only && access != MappingAccess::read_write)
        return std::unexpected(Error{ErrorCode::invalid_endpoint, "open", "Invalid mapping access"});
    auto impl = std::make_unique<Impl>();
    const DWORD rights = access == MappingAccess::read_only ? FILE_MAP_READ : FILE_MAP_WRITE;
    impl->mapping = OpenFileMappingW(rights, FALSE, full->c_str());
    if (!impl->mapping) return std::unexpected(native_error("OpenFileMappingW", GetLastError()));
    impl->view = MapViewOfFile(impl->mapping, rights, 0, 0, size);
    if (!impl->view) return std::unexpected(native_error("MapViewOfFile", GetLastError()));
    impl->length = size;
    impl->mode = access;
    return SharedMemory(std::move(impl));
}

bool SharedMemory::valid() const noexcept { return impl_ && impl_->view; }
std::size_t SharedMemory::size() const noexcept { return valid() ? impl_->length : 0; }
MappingAccess SharedMemory::access() const noexcept {
    return valid() ? impl_->mode : MappingAccess::read_only;
}
::cx::Bytes SharedMemory::bytes() const & noexcept {
    if (!valid()) return {};
    return {static_cast<const std::byte*>(impl_->view), impl_->length};
}
Result<::cx::MutableBytes> SharedMemory::writable_bytes() & {
    if (!valid()) return std::unexpected(Error{ErrorCode::closed, "writable_bytes", "Mapping is closed"});
    if (impl_->mode != MappingAccess::read_write)
        return std::unexpected(Error{ErrorCode::permission, "writable_bytes", "Mapping is read-only"});
    return ::cx::MutableBytes{static_cast<std::byte*>(impl_->view), impl_->length};
}
// Windows has no unlink primitive for named mappings. The name remains until
// the last mapping handle and view are released. Each instance owns both.
void SharedMemory::close() noexcept { impl_.reset(); }

} // namespace cx::ipc
#endif
