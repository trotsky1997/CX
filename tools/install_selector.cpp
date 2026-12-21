// SPDX-License-Identifier: Apache-2.0
// Immutable Windows selector: activate SDKs by replacing a small text record,
// never by overwriting the running CX/CXC application executable.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <cstdio>

namespace {
std::wstring quote(const std::wstring &value) {
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : value) {
        if (ch == L'\\') { ++slashes; continue; }
        result.append(ch == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        result += ch;
        slashes = 0;
    }
    result.append(2 * slashes, L'\\');
    return result + L'"';
}
int launch(const std::wstring &program, const std::vector<std::wstring> &args) {
    std::wstring command = quote(program);
    for (const auto &arg : args) command += L" " + quote(arg);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, 0,
                        nullptr, nullptr, &startup, &process)) {
        std::fprintf(stderr, "cx: could not start installed command (Windows error %lu)\n", GetLastError());
        return 1;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD status = 1;
    GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hProcess);
    return static_cast<int>(status);
}
}
int wmain(int argc, wchar_t **argv) {
    std::wstring file(32768, L'\0');
    DWORD size = GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    if (!size || size >= file.size()) return 1;
    file.resize(size);
    auto split = file.find_last_of(L"\\/");
    const auto name = file.substr(split + 1);
    auto bin = file.substr(0, split);
    auto root = bin.substr(0, bin.find_last_of(L"\\/"));
    const bool compiler = _wcsicmp(name.c_str(), L"cxc.exe") == 0;
    if (!compiler && argc > 1 && (std::wstring(argv[1]) == L"upgrade" || std::wstring(argv[1]) == L"uninstall")) {
        wchar_t system[32768];
        DWORD length = GetEnvironmentVariableW(L"SystemRoot", system, 32768);
        if (!length || length >= 32768) return 1;
        std::vector<std::wstring> args{L"-NoProfile", L"-ExecutionPolicy", L"Bypass", L"-File",
                                      root + L"\\libexec\\install.ps1", L"-Prefix", root};
        if (std::wstring(argv[1]) == L"uninstall") args.push_back(L"-Uninstall");
        for (int i = 2; i < argc; ++i) {
            const std::wstring value(argv[i]);
            if (value == L"--json") args.push_back(L"-Json");
            else if (value == L"--offline") args.push_back(L"-Offline");
            else if (value == L"--rollback") args.push_back(L"-Rollback");
            else if (value == L"--uninstall") args.push_back(L"-Uninstall");
            else if (value == L"--purge") args.push_back(L"-Purge");
            else if (value == L"--no-modify-path") args.push_back(L"-NoModifyPath");
            else if (value == L"--from" || value == L"--record-sha256" || value == L"--version" || value == L"--channel" ||
                     value == L"--index" || value == L"--index-sha256" || value == L"--archive") {
                if (++i == argc) return 1;
                args.push_back(value == L"--from" ? L"-From" : value == L"--record-sha256" ? L"-RecordSha256" :
                               value == L"--version" ? L"-Version" : value == L"--channel" ? L"-Channel" :
                               value == L"--index" ? L"-Index" : value == L"--index-sha256" ? L"-IndexSha256" : L"-Archive");
                args.push_back(argv[i]);
            } else {
                std::fprintf(stderr, "cx: unsupported installer option\n");
                return 1;
            }
        }
        return launch(std::wstring(system, length) + L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", args);
    }
    auto active = root + L"\\state\\active";
    HANDLE input = CreateFileW(active.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    char bytes[66]; DWORD read = 0;
    bool valid = input != INVALID_HANDLE_VALUE && ReadFile(input, bytes, sizeof(bytes), &read, nullptr);
    if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
    valid = valid && ((read == 65 && bytes[64] == '\n') ||
                      (read == 66 && bytes[64] == '\r' && bytes[65] == '\n'));
    std::wstring id;
    if (valid) for (unsigned i = 0; i < 64; ++i) {
        valid = valid && ((bytes[i] >= '0' && bytes[i] <= '9') || (bytes[i] >= 'a' && bytes[i] <= 'f'));
        id += static_cast<wchar_t>(bytes[i]);
    }
    if (!valid) { std::fprintf(stderr, "cx: no valid active installed SDK\n"); return 1; }
    SetEnvironmentVariableW(L"CX_SDK_STORE", (root + L"\\toolchains").c_str());
    wchar_t target[2];
    if (!GetEnvironmentVariableW(L"CX_TARGET_STORE", target, 2))
        SetEnvironmentVariableW(L"CX_TARGET_STORE", (root + L"\\targets").c_str());
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    return launch(root + L"\\toolchains\\" + id +
                  (compiler ? L"\\lib\\cxc\\bin\\cxc.exe" : L"\\bin\\cx.exe"), args);
}
