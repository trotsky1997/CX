// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_PROCESS_NATIVE_HEADERS_INCLUDED
#define CX_APP_PROCESS_NATIVE_HEADERS_INCLUDED
#include <cx/app/process.hpp>
#include "process_environment_native.hpp"
#include <cerrno>
#include <string>
#include <vector>
#if defined(__has_cpp_attribute) && __has_cpp_attribute(cx::unsafe)
#define CX_APP_PROCESS_UNSAFE [[cx::unsafe("ffi")]]
#else
#define CX_APP_PROCESS_UNSAFE
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <spawn.h>
#endif
extern char **environ;
#endif
#endif

namespace cx::app::detail {
#ifdef _WIN32
inline void append_quoted(std::wstring &out, const std::wstring &arg) {
    out.push_back(L'"');
    std::size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
}

[[nodiscard]] Result<ProcessStatus, ProcessError> process_run_native(const ProcessCommand &cmd) {
    NativeProcessEnvironment environment;
    if (const auto error = environment.prepare(cmd.environment))
        return std::unexpected(ProcessError(ProcessStage::validate, error));
    std::wstring exe = ::cx::detail::utf8_to_utf16_unchecked(cmd.executable.utf8());
    std::wstring line;
    append_quoted(line, exe);
    for (const auto &arg : cmd.argv) {
        line.push_back(L' ');
        append_quoted(line, ::cx::detail::utf8_to_utf16_unchecked(arg.utf8()));
    }
    std::wstring cwd;
    if (cmd.cwd) cwd = cmd.cwd->native().native();
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    BOOL created = 0; DWORD error = ERROR_SUCCESS;
    CX_APP_PROCESS_UNSAFE {
        // SAFETY: strings are NUL-free and remain alive; CreateProcessW receives writable command storage.
        created = ::CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, environment.flags(), environment.data(),
                                   cmd.cwd ? cwd.c_str() : nullptr, &si, &pi);
        if (!created) error = ::GetLastError();
    }
    if (!created) return std::unexpected(ProcessError(ProcessStage::spawn,
        std::error_code(static_cast<int>(error), std::system_category())));
    DWORD wait_result = WAIT_FAILED; error = ERROR_SUCCESS;
    CX_APP_PROCESS_UNSAFE {
        // SAFETY: handles are valid from successful CreateProcessW and closed exactly once below.
        wait_result = ::WaitForSingleObject(pi.hProcess, INFINITE);
        if (wait_result != WAIT_OBJECT_0) error = ::GetLastError();
    }
    DWORD code = 0; BOOL got_code = 0;
    if (wait_result == WAIT_OBJECT_0) {
        CX_APP_PROCESS_UNSAFE {
            // SAFETY: process handle remains open and code points to writable storage.
            got_code = ::GetExitCodeProcess(pi.hProcess, &code);
            if (!got_code) error = ::GetLastError();
        }
    }
    CX_APP_PROCESS_UNSAFE {
        // SAFETY: both handles were returned by CreateProcessW and each is closed once.
        ::CloseHandle(pi.hThread); ::CloseHandle(pi.hProcess);
    }
    if (!got_code) return std::unexpected(ProcessError(wait_result == WAIT_OBJECT_0 ? ProcessStage::reap : ProcessStage::wait,
        std::error_code(static_cast<int>(error), std::system_category())));
    return ProcessStatus{ProcessTermination::exited, static_cast<int>(code)};
}
#else
[[nodiscard]] Result<ProcessStatus, ProcessError> process_run_native(const ProcessCommand &cmd) {
    NativeProcessEnvironment environment;
    if (const auto error = environment.prepare(cmd.environment))
        return std::unexpected(ProcessError(ProcessStage::validate, error));
    std::vector<std::string> storage;
    storage.reserve(cmd.argv.size() + 1);
    storage.emplace_back(cmd.executable.utf8());
    for (const auto &a : cmd.argv) storage.emplace_back(a.utf8());
    std::vector<char *> argv; argv.reserve(storage.size() + 1);
    for (auto &s : storage) argv.push_back(s.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc != 0) return std::unexpected(ProcessError(ProcessStage::spawn, {rc, std::generic_category()}));
    if (cmd.cwd) {
#if defined(__linux__)
        rc = posix_spawn_file_actions_addchdir_np(&actions, cmd.cwd->native().c_str());
#else
        rc = ENOTSUP;
#endif
    }
    pid_t pid = -1;
    if (rc == 0) rc = posix_spawnp(&pid, storage[0].c_str(), &actions, nullptr, argv.data(), environment.data());
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) return std::unexpected(ProcessError(ProcessStage::spawn, {rc, std::generic_category()}));
    int status = 0; pid_t waited;
    do { CX_APP_PROCESS_UNSAFE {
        // SAFETY: waitpid targets only the child created above and writes to valid status storage.
        waited = ::waitpid(pid, &status, 0);
    } } while (waited < 0 && errno == EINTR);
    if (waited < 0) return std::unexpected(ProcessError(ProcessStage::wait, {errno, std::generic_category()}));
    if (WIFEXITED(status)) return ProcessStatus{ProcessTermination::exited, WEXITSTATUS(status)};
    if (WIFSIGNALED(status)) return ProcessStatus{ProcessTermination::signaled, WTERMSIG(status)};
    return std::unexpected(ProcessError(ProcessStage::reap, {ECHILD, std::generic_category()}));
}
#endif
} // namespace cx::app::detail
#undef CX_APP_PROCESS_UNSAFE
