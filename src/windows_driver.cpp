#ifdef _WIN32
// MinGW-w64 GCC's configured sysroot is /ucrt64. Its prefix fallback can
// select a sibling named ucrt64 when the installed SDK has a different name.
// Always select the sysroot relative to this executable. Explicit user arguments
// are appended verbatim, so quoting, @response files and overrides are retained.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <string>

int wmain() {
    auto fail = [](const wchar_t *message) {
        auto code = GetLastError();
        std::fwprintf(stderr, L"cx[gcc] %ls (Windows error %lu)\n", message, code);
        return 125;
    };
    std::wstring file(32768, L'\0');
    auto size = GetModuleFileNameW(nullptr, file.data(), DWORD(file.size()));
    if (!size || size >= file.size())
        return fail(L"cannot locate compiler");
    file.resize(size);
    auto dir = file.substr(0, file.find_last_of(L"\\/"));
    auto name = file.substr(dir.size() + 1);
    bool cxx = !_wcsicmp(name.c_str(), L"g++.exe") || !_wcsicmp(name.c_str(), L"c++.exe");
    auto compiler = dir + (cxx ? L"\\x86_64-w64-mingw32-g++.exe" : L"\\x86_64-w64-mingw32-gcc.exe");
    auto sysroot = dir.substr(0, dir.find_last_of(L"\\/"));
    for (auto &c : sysroot)
        if (c == L'\\')
            c = L'/';
    auto rest = GetCommandLineW();
    bool quoted = false;
    while (*rest) {
        if (*rest == L'"')
            quoted = !quoted;
        if (!quoted && (*rest == L' ' || *rest == L'\t'))
            break;
        ++rest;
    }
    auto command = L"\"" + compiler + L"\" \"--sysroot=" + sysroot + L"\"" + rest;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(compiler.c_str(), command.data(), nullptr, nullptr, TRUE, 0, nullptr,
                        nullptr, &startup, &child))
        return fail(L"cannot run the packaged GCC driver");
    CloseHandle(child.hThread);
    DWORD status = 125;
    if (WaitForSingleObject(child.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(child.hProcess, &status)) {
        auto result = fail(L"cannot read compiler result");
        CloseHandle(child.hProcess);
        return result;
    }
    CloseHandle(child.hProcess);
    return int(status);
}
#endif
