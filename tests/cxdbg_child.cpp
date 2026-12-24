// SPDX-License-Identifier: Apache-2.0
// Native engine fixture only. It is never started by source-only session tests.
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
    std::vector<std::string> arguments;
#ifdef _WIN32
    (void)argc; (void)argv;
    _setmode(_fileno(stdout), _O_BINARY); _setmode(_fileno(stderr), _O_BINARY);
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return 3;
    for (int i = 1; i < count; ++i) {
        const auto size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        if (size <= 0) { LocalFree(wide); return 3; }
        std::string value(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, value.data(), size, nullptr, nullptr);
        value.pop_back(); arguments.push_back(std::move(value));
    }
    LocalFree(wide);
#else
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
#endif
    std::fputs("child stdout\nContent-Length: 999\r\n\r\n", stdout);
    std::fputs("child stderr \xF0\x9F\x98\x80\n", stderr);
    std::fputs(std::getchar() == EOF ? "stdin:eof\n" : "stdin:inherited\n", stdout);
    bool hold = false;
    for (const auto& argument : arguments) {
        if (argument == "--hold") hold = true;
        std::fputs("argument:", stdout);
        std::fwrite(argument.data(), 1, argument.size(), stdout); std::fputc('\n', stdout);
    }
    std::fflush(stdout); std::fflush(stderr);
    while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return 0;
}
