// SPDX-License-Identifier: Apache-2.0
#include "named_mutex.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <cstddef>
#include <thread>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif

namespace cx::ipc {
namespace {
struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value) CloseHandle(value); }
};

Error failure(ErrorCode code, const char* operation, const char* message, DWORD native = 0) {
    return {code, operation, message, static_cast<int>(native)};
}

Error win_failure(const char* operation, DWORD native) {
    ErrorCode code = ErrorCode::system;
    if (native == ERROR_ACCESS_DENIED) code = ErrorCode::permission;
    else if (native == ERROR_FILE_NOT_FOUND || native == ERROR_PATH_NOT_FOUND)
        code = ErrorCode::not_found;
    else if (native == ERROR_ALREADY_EXISTS) code = ErrorCode::already_exists;
    return failure(code, operation, "Windows mutex operation failed", native);
}

Result<std::wstring> mutex_name(std::string_view name, const char* operation) {
    if (name.empty() || name.size() > 180)
        return std::unexpected(failure(ErrorCode::invalid_endpoint, operation, "Invalid logical name"));
    std::wstring result = L"Local\\cx.mutex.";
    for (unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return std::unexpected(failure(ErrorCode::invalid_endpoint, operation, "Invalid logical name"));
        result.push_back(static_cast<wchar_t>(c));
    }
    return result;
}

struct UserSecurity {
    Handle token;
    std::vector<std::byte> token_data;
    std::vector<std::byte> acl_data;
    SECURITY_DESCRIPTOR descriptor{};
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor, FALSE};

    Result<void> initialize() {
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value))
            return std::unexpected(win_failure("create", GetLastError()));
        DWORD size = 0;
        GetTokenInformation(token.value, TokenUser, nullptr, 0, &size);
        if (!size) return std::unexpected(win_failure("create", GetLastError()));
        token_data.resize(size);
        if (!GetTokenInformation(token.value, TokenUser, token_data.data(), size, &size))
            return std::unexpected(win_failure("create", GetLastError()));
        PSID sid = reinterpret_cast<TOKEN_USER*>(token_data.data())->User.Sid;
        DWORD acl_size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + GetLengthSid(sid);
        acl_data.resize(acl_size);
        auto acl = reinterpret_cast<PACL>(acl_data.data());
        if (!InitializeAcl(acl, acl_size, ACL_REVISION) ||
            !AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_ALL_ACCESS, sid) ||
            !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
            !SetSecurityDescriptorOwner(&descriptor, sid, FALSE) ||
            !SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE) ||
            !SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED))
            return std::unexpected(win_failure("create", GetLastError()));
        return {};
    }
};
} // namespace

struct NamedMutex::Impl {
    Handle handle;
    bool owned = false;
    std::thread::id owner;

    ~Impl() {
        if (owned && owner == std::this_thread::get_id())
            ReleaseMutex(handle.value);
    }
};

NamedMutex::NamedMutex() = default;
NamedMutex::NamedMutex(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedMutex::~NamedMutex() = default;
NamedMutex::NamedMutex(NamedMutex&& other) noexcept : impl_(std::move(other.impl_)) {}
NamedMutex& NamedMutex::operator=(NamedMutex&& other) noexcept {
    if (this != &other) {
        impl_.reset();
        impl_ = std::move(other.impl_);
    }
    return *this;
}
bool NamedMutex::valid() const noexcept { return impl_ && impl_->handle.value; }
bool NamedMutex::owns_lock() const noexcept {
    return valid() && impl_->owned && impl_->owner == std::this_thread::get_id();
}
void NamedMutex::close() noexcept { impl_.reset(); }

Result<NamedMutex> NamedMutex::create(std::string_view name) {
    auto wide = mutex_name(name, "create");
    if (!wide) return std::unexpected(wide.error());
    UserSecurity security;
    auto prepared = security.initialize();
    if (!prepared) return std::unexpected(prepared.error());
    auto impl = std::make_unique<Impl>();
    SetLastError(ERROR_SUCCESS);
    impl->handle.value = CreateMutexW(&security.attributes, FALSE, wide->c_str());
    DWORD error = GetLastError();
    if (!impl->handle.value) return std::unexpected(win_failure("create", error));
    if (error == ERROR_ALREADY_EXISTS) return std::unexpected(win_failure("create", error));
    return NamedMutex(std::move(impl));
}

Result<NamedMutex> NamedMutex::open(std::string_view name) {
    auto wide = mutex_name(name, "open");
    if (!wide) return std::unexpected(wide.error());
    auto impl = std::make_unique<Impl>();
    impl->handle.value = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, wide->c_str());
    if (!impl->handle.value) return std::unexpected(win_failure("open", GetLastError()));
    return NamedMutex(std::move(impl));
}

Result<MutexAcquire> NamedMutex::lock_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return std::unexpected(failure(ErrorCode::closed, "lock_for", "Mutex closed"));
    if (timeout.count() < 0)
        return std::unexpected(failure(ErrorCode::limit, "lock_for", "Negative timeout"));
    if (impl_->owned)
        return std::unexpected(failure(ErrorCode::would_block, "lock_for", "Instance already owns mutex"));
    const auto start = std::chrono::steady_clock::now();
    for (;;) {
        if (stop.stop_requested())
            return std::unexpected(failure(ErrorCode::interrupted, "lock_for", "Wait cancelled"));
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        auto remaining = elapsed >= timeout ? std::chrono::milliseconds::zero() : timeout - elapsed;
        DWORD slice = remaining.count() > 20 ? 20 : static_cast<DWORD>(remaining.count());
        DWORD result = WaitForSingleObject(impl_->handle.value, slice);
        if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) {
            impl_->owned = true;
            impl_->owner = std::this_thread::get_id();
            return result == WAIT_ABANDONED ? MutexAcquire::acquired_after_owner_exit : MutexAcquire::acquired;
        }
        if (result == WAIT_FAILED) return std::unexpected(win_failure("lock_for", GetLastError()));
        if (result != WAIT_TIMEOUT)
            return std::unexpected(failure(ErrorCode::system, "lock_for", "Unexpected wait result", result));
        if (remaining.count() == 0 ||
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start) >= timeout) {
            if (stop.stop_requested())
                return std::unexpected(failure(ErrorCode::interrupted, "lock_for", "Wait cancelled"));
            return MutexAcquire::timeout;
        }
    }
}

Result<void> NamedMutex::unlock() {
    if (!valid()) return std::unexpected(failure(ErrorCode::closed, "unlock", "Mutex closed"));
    if (!impl_->owned)
        return std::unexpected(failure(ErrorCode::permission, "unlock", "Instance does not own mutex"));
    if (impl_->owner != std::this_thread::get_id())
        return std::unexpected(failure(ErrorCode::permission, "unlock", "Mutex owned by another thread"));
    if (!ReleaseMutex(impl_->handle.value))
        return std::unexpected(win_failure("unlock", GetLastError()));
    impl_->owned = false;
    impl_->owner = {};
    return {};
}
} // namespace cx::ipc
