// SPDX-License-Identifier: Apache-2.0
#include "digest_context.hpp"
#include "codec.hpp"
#include <array>
#include <fstream>

namespace cx {
using digest_detail::Context;
string file_digest(const Path &file, Digest algorithm) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        fail("read", "cannot hash " + u8(file));
    Context digest(algorithm);
    std::array<char, 65536> buffer;
    while (in) {
        in.read(buffer.data(), buffer.size());
        if (in.gcount())
            digest.update({buffer.data(), static_cast<size_t>(in.gcount())});
    }
    if (in.bad() || !in.eof())
        fail("read", "cannot finish hashing " + u8(file));
    return digest.finish();
}

string bounded_digest(std::istream &input, Digest algorithm, uint64_t size) {
    Context digest(algorithm);
    std::array<char, 65536> bytes;
    for (uint64_t remaining = size; remaining;) {
        auto count = static_cast<std::streamsize>(std::min<uint64_t>(remaining, bytes.size()));
        input.read(bytes.data(), count);
        if (input.gcount() != count || input.bad())
            fail("read", "input is shorter than its expected digest size or cannot be read");
        digest.update({bytes.data(), static_cast<size_t>(count)});
        remaining -= static_cast<uint64_t>(count);
    }
    if (input.peek() != std::char_traits<char>::eof() || input.bad() || !input.eof())
        fail("read", "input exceeds its expected digest size or cannot be read");
    return digest.finish();
}

string bounded_file_hash(const Path &file, uint64_t size) {
    std::ifstream input(file, std::ios::binary);
    if (!input)
        fail("read", "cannot open the bounded digest input");
    return hex_bytes(bounded_digest(input, Digest::sha256, size));
}

#ifdef _WIN32
// SDK files may be concurrently read by a compiler. Do not follow a final
// reparse point or allow a writer to replace bytes during verification.
string checked_file_hash(const Path &file, uint64_t size, const Path &destination) {
    struct File {
        HANDLE value;
        ~File() {
            if (value != INVALID_HANDLE_VALUE)
                CloseHandle(value);
        }
    } input{CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
    BY_HANDLE_FILE_INFORMATION details{};
    if (input.value == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(input.value, &details) ||
        (details.dwFileAttributes &
         (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) ||
        ((uint64_t(details.nFileSizeHigh) << 32) | details.nFileSizeLow) != size)
        fail("integrity", "invalid SDK file " + u8(file));
    File output{INVALID_HANDLE_VALUE};
    if (!destination.empty()) {
        output.value =
            CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (output.value == INVALID_HANDLE_VALUE)
            fail("write", "cannot create SDK file " + u8(destination));
    }
    std::array<char, 65536> bytes;
    Context digest(Digest::sha256);
    for (uint64_t left = size; left;) {
        DWORD n{};
        if (!ReadFile(input.value, bytes.data(), DWORD(std::min<uint64_t>(left, bytes.size())), &n,
                      nullptr) ||
            !n)
            fail("integrity", "cannot read SDK file " + u8(file));
        digest.update({bytes.data(), n});
        if (output.value != INVALID_HANDLE_VALUE) {
            DWORD written{};
            if (!WriteFile(output.value, bytes.data(), n, &written, nullptr) || written != n)
                fail("write", "cannot write SDK file " + u8(destination));
        }
        left -= n;
    }
    return hex_bytes(digest.finish());
}
#endif

string file_hash(const Path &file) { return hex_bytes(file_digest(file, Digest::sha256)); }
} // namespace cx
