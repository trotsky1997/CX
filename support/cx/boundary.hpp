#pragma once
// Native transport for the bounded byte interface. Each worker serves
// one frame. All words are little-endian uint32_t. No C++ object crosses a pipe.
#include <array>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <io.h>
#include <fcntl.h>
#else
#include <dlfcn.h>
#endif
#include <iostream>
#include <string>
#include <string_view>
#ifndef _WIN32
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <vector>

namespace cx::boundary {
using byte = std::uint8_t;
using word = std::uint32_t;
using adapter = word (*)(const byte *, word, byte *, word, word *, word) noexcept;

inline word unpack(const char *data) {
    auto p = reinterpret_cast<const byte *>(data);
    return word(p[0]) | word(p[1]) << 8 | word(p[2]) << 16 | word(p[3]) << 24;
}
inline void append(std::string &packet, word value) {
    for (unsigned n = 0; n < 32; n += 8)
        packet.push_back(static_cast<char>((value >> n) & 255u));
}
inline bool read_exact(int fd, char *out, std::size_t size) {
    while (size) {
        auto n = ::read(fd, out, size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        out += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}
inline bool read_frame(int fd, bool request, std::string &packet) {
    constexpr word limit = 4194304;
    auto header = request ? 16u : 12u;
    packet.resize(header);
    if (!read_exact(fd, packet.data(), header))
        return false;
    if (packet.compare(0, 4, request ? "CXB1" : "CXR1"))
        return false;
    auto size = unpack(packet.data() + 8);
    auto code = unpack(packet.data() + 4);
    if (size > limit || (request && (code > 1 || unpack(packet.data() + 12) > limit)) ||
        (!request && (code > 3 || (code && size))))
        return false;
    packet.resize(header + size);
    if (!read_exact(fd, packet.data() + header, size))
        return false;
    // The v1 protocol is one frame per stream. Reject trailing bytes.
    char extra;
    std::ptrdiff_t n;
    do {
        n = ::read(fd, &extra, 1);
    } while (n < 0 && errno == EINTR);
    return n == 0;
}
inline bool send_frame(int fd, const std::string &packet) {
    std::size_t pos = 0;
    while (pos < packet.size()) {
#ifdef _WIN32
        auto n = ::_write(fd, packet.data() + pos, static_cast<unsigned>(packet.size() - pos));
#else
        auto n = ::send(fd, packet.data() + pos, packet.size() - pos, MSG_NOSIGNAL);
#endif
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        pos += static_cast<std::size_t>(n);
    }
    return true;
}
inline bool invoke(adapter fn, const std::string &request, std::string &response) {
    if (!fn)
        return false;
    auto capacity = unpack(request.data() + 12);
    std::vector<byte> output(capacity);
    word used = 0;
    auto status =
        fn(reinterpret_cast<const byte *>(request.data() + 16), unpack(request.data() + 8),
           output.data(), capacity, &used, unpack(request.data() + 4));
    if (status > 3 || used > capacity || (status != 0 && used != 0))
        return false;
    response = "CXR1";
    append(response, status);
    append(response, used);
    if (used)
        response.append(reinterpret_cast<const char *>(output.data()), used);
    return true;
}
#ifdef _WIN32
inline std::wstring image_path() {
    int count = 0;
    auto words = CommandLineToArgvW(GetCommandLineW(), &count);
    std::wstring s;
    if (words && count >= 3)
        s = words[2];
    if (words)
        LocalFree(words);
    return s;
}
inline bool subprocess(char **args, const std::string &request, std::string &reply) {
    if (!args || !args[0] || args[1])
        return false;
    auto image = image_path();
    if (image.empty() || image.find(L'"') != std::wstring::npos)
        return false;
    std::wstring line = L"\"" + image + L"\"";
    int input[2], output[2];
    if (_pipe(input, 65536, _O_BINARY | _O_NOINHERIT) < 0)
        return false;
    if (_pipe(output, 65536, _O_BINARY | _O_NOINHERIT) < 0) {
        _close(input[0]);
        _close(input[1]);
        return false;
    }
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    info.dwFlags = STARTF_USESTDHANDLES;
    info.hStdInput = reinterpret_cast<HANDLE>(_get_osfhandle(input[0]));
    info.hStdOutput = reinterpret_cast<HANDLE>(_get_osfhandle(output[1]));
    info.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    bool started =
        SetHandleInformation(info.hStdInput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        SetHandleInformation(info.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        CreateProcessW(image.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                       &info, &pi);
    _close(input[0]);
    _close(output[1]);
    bool ok = started && send_frame(input[1], request);
    _close(input[1]);
    if (ok)
        ok = read_frame(output[0], false, reply);
    _close(output[0]);
    if (!started)
        return false;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 10000) != WAIT_OBJECT_0)
        TerminateProcess(pi.hProcess, 124);
    else
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok && code == 0;
}
#else
inline bool subprocess(char **args, const std::string &request, std::string &reply) {
    int fd[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd) != 0)
        return false;
    auto pid = ::fork();
    if (pid == 0) {
        ::close(fd[0]);
        if (::dup2(fd[1], STDIN_FILENO) < 0 || ::dup2(fd[1], STDOUT_FILENO) < 0)
            _exit(125);
        ::close(fd[1]);
        ::execv(args[0], args);
        _exit(126);
    }
    ::close(fd[1]);
    if (pid < 0) {
        ::close(fd[0]);
        return false;
    }
    bool ok = send_frame(fd[0], request);
    ::shutdown(fd[0], SHUT_WR);
    if (ok)
        ok = read_frame(fd[0], false, reply);
    ::close(fd[0]);
    int status = 0;
    pid_t done;
    do {
        done = ::waitpid(pid, &status, 0);
    } while (done < 0 && errno == EINTR);
    return ok && done == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif
inline int serve(int argc, char **argv, adapter builtin = nullptr) {
#ifdef _WIN32
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
#endif
    const std::string_view mode = argc > 1 ? argv[1] : "serve";
    std::string input, output;
    if (!read_frame(0, true, input))
        return 64;
    const auto begin = std::chrono::steady_clock::now();
    bool ok = false;
    if (builtin && (mode == "builtin" || mode == "serve")) {
        ok = invoke(builtin, input, output);
    } else if (!builtin && mode == "plugin" && argc == 4) {
#ifdef _WIN32
        auto library =
            LoadLibraryExW(image_path().c_str(), nullptr,
                           LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!library)
            return 65;
        auto fn = std::bit_cast<adapter>(GetProcAddress(library, argv[3]));
        ok = invoke(fn, input, output);
        FreeLibrary(library);
#else
        auto library = ::dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        if (!library)
            return 65;
        auto fn = reinterpret_cast<adapter>(::dlsym(library, argv[3]));
        ok = invoke(fn, input, output);
        ::dlclose(library);
#endif
    } else if (!builtin && mode == "process" && argc >= 3) {
        ok = subprocess(argv + 2, input, output);
    }
    if (!ok)
        return 66;
    const auto end = std::chrono::steady_clock::now();
    if (mode != "serve") {
        std::cerr << "CX_CALL_NS "
                  << std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count()
                  << "\n";
    }
    std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
    return std::cout ? 0 : 67;
}
} // namespace cx::boundary
