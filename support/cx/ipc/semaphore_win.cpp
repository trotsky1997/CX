// SPDX-License-Identifier: Apache-2.0
#include "semaphore.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <climits>
#include <cstddef>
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
    else if (native == ERROR_TOO_MANY_POSTS) code = ErrorCode::limit;
    return failure(code, operation, "Windows semaphore operation failed", native);
}

Result<std::wstring> semaphore_name(std::string_view name, const char* operation) {
    if (name.empty() || name.size() > 180)
        return std::unexpected(failure(ErrorCode::invalid_endpoint, operation, "Invalid logical name"));
    std::wstring result = L"Local\\cx.sem.";
    for (unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return std::unexpected(failure(ErrorCode::invalid_endpoint, operation, "Invalid logical name"));
        result.push_back(static_cast<wchar_t>(c));
    }
    return result;
}

bool valid_maximum(unsigned maximum) { return maximum > 0 && maximum <= INT_MAX; }

// Keep the token SID and ACL alive through CreateSemaphoreW.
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
        auto sid = reinterpret_cast<TOKEN_USER*>(token_data.data())->User.Sid;
        DWORD acl_size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + GetLengthSid(sid);
        acl_data.resize(acl_size);
        auto acl = reinterpret_cast<PACL>(acl_data.data());
        if (!InitializeAcl(acl, acl_size, ACL_REVISION) ||
            !AddAccessAllowedAce(acl, ACL_REVISION, SEMAPHORE_ALL_ACCESS, sid) ||
            !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
            !SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE))
            return std::unexpected(win_failure("create", GetLastError()));
        return {};
    }
};
} // namespace

struct NamedSemaphore::Impl {
    Handle handle;
    unsigned maximum = 0;
};

NamedSemaphore::NamedSemaphore() = default;
NamedSemaphore::NamedSemaphore(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
NamedSemaphore::~NamedSemaphore() = default;
NamedSemaphore::NamedSemaphore(NamedSemaphore&&) noexcept = default;
NamedSemaphore& NamedSemaphore::operator=(NamedSemaphore&&) noexcept = default;
bool NamedSemaphore::valid() const noexcept { return impl_ && impl_->handle.value; }
void NamedSemaphore::close() noexcept { impl_.reset(); }

unsigned NamedSemaphore::platform_maximum() noexcept { return static_cast<unsigned>((std::numeric_limits<LONG>::max)()); }

Result<NamedSemaphore> NamedSemaphore::create(std::string_view name, unsigned initial, unsigned maximum) {
    if (!valid_maximum(maximum) || initial > maximum)
        return std::unexpected(failure(ErrorCode::limit, "create", "Invalid semaphore count"));
    auto wide = semaphore_name(name, "create");
    if (!wide) return std::unexpected(wide.error());
    UserSecurity security;
    auto prepared = security.initialize();
    if (!prepared) return std::unexpected(prepared.error());
    auto impl = std::make_unique<Impl>();
    impl->maximum = maximum;
    SetLastError(ERROR_SUCCESS);
    impl->handle.value = CreateSemaphoreW(&security.attributes, static_cast<LONG>(initial),
                                          static_cast<LONG>(maximum), wide->c_str());
    DWORD error = GetLastError();
    if (!impl->handle.value) return std::unexpected(win_failure("create", error));
    if (error == ERROR_ALREADY_EXISTS)
        return std::unexpected(win_failure("create", error));
    return NamedSemaphore(std::move(impl));
}

Result<NamedSemaphore> NamedSemaphore::open(std::string_view name, unsigned maximum) {
    if (!valid_maximum(maximum))
        return std::unexpected(failure(ErrorCode::limit, "open", "Invalid maximum"));
    auto wide = semaphore_name(name, "open");
    if (!wide) return std::unexpected(wide.error());
    auto impl = std::make_unique<Impl>();
    impl->maximum = maximum;
    impl->handle.value = OpenSemaphoreW(SYNCHRONIZE | SEMAPHORE_MODIFY_STATE, FALSE, wide->c_str());
    if (!impl->handle.value) return std::unexpected(win_failure("open", GetLastError()));
    return NamedSemaphore(std::move(impl));
}

Result<bool> NamedSemaphore::wait_for(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!valid()) return std::unexpected(failure(ErrorCode::closed, "wait_for", "Semaphore closed"));
    if (timeout.count() < 0)
        return std::unexpected(failure(ErrorCode::limit, "wait_for", "Negative timeout"));
    const auto start = std::chrono::steady_clock::now();
    for (;;) {
        if (stop.stop_requested())
            return std::unexpected(failure(ErrorCode::interrupted, "wait_for", "Wait cancelled"));
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        auto remaining = elapsed >= timeout ? std::chrono::milliseconds::zero() : timeout - elapsed;
        DWORD slice = remaining.count() > 20 ? 20 : static_cast<DWORD>(remaining.count());
        DWORD result = WaitForSingleObject(impl_->handle.value, slice);
        // A successful wait consumes a permit even if cancellation races with it.
        if (result == WAIT_OBJECT_0) return true;
        if (result == WAIT_FAILED) return std::unexpected(win_failure("wait_for", GetLastError()));
        if (result != WAIT_TIMEOUT)
            return std::unexpected(failure(ErrorCode::system, "wait_for", "Unexpected wait result", result));
        if (remaining.count() == 0 ||
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start) >= timeout) {
            if (stop.stop_requested())
                return std::unexpected(failure(ErrorCode::interrupted, "wait_for", "Wait cancelled"));
            return false;
        }
    }
}

Result<void> NamedSemaphore::post(unsigned count) {
    if (!valid()) return std::unexpected(failure(ErrorCode::closed, "post", "Semaphore closed"));
    if (!count || count > impl_->maximum)
        return std::unexpected(failure(ErrorCode::limit, "post", "Invalid release count"));
    // ReleaseSemaphore leaves the count unchanged if the maximum would be exceeded.
    if (!ReleaseSemaphore(impl_->handle.value, static_cast<LONG>(count), nullptr))
        return std::unexpected(win_failure("post", GetLastError()));
    return {};
}
} // namespace cx::ipc
