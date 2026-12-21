// SPDX-License-Identifier: Apache-2.0
#include "digest.hpp"
#include "codec.hpp"
#include <array>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

namespace cx {
namespace {
class Context {
    const unsigned length;
#ifdef _WIN32
    BCRYPT_HASH_HANDLE handle{};
#else
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> handle{EVP_MD_CTX_new(),
                                                                   EVP_MD_CTX_free};
#endif
  public:
    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;
    explicit Context(Digest algorithm)
        : length(algorithm == Digest::sha256   ? 32
                 : algorithm == Digest::sha384 ? 48
                                               : 64) {
#ifdef _WIN32
        auto provider = algorithm == Digest::sha256   ? BCRYPT_SHA256_ALG_HANDLE
                        : algorithm == Digest::sha384 ? BCRYPT_SHA384_ALG_HANDLE
                                                      : BCRYPT_SHA512_ALG_HANDLE;
        if (BCryptCreateHash(provider, &handle, nullptr, 0, nullptr, 0, 0) < 0)
#else
        auto provider = algorithm == Digest::sha256   ? EVP_sha256()
                        : algorithm == Digest::sha384 ? EVP_sha384()
                                                      : EVP_sha512();
        if (!handle || EVP_DigestInit_ex(handle.get(), provider, nullptr) != 1)
#endif
            fail("hash", "cannot initialize SHA-2 digest");
    }
#ifdef _WIN32
    ~Context() { BCryptDestroyHash(handle); }
#endif
    void update(std::string_view input) {
#ifdef _WIN32
        while (!input.empty()) {
            const auto count = static_cast<ULONG>(std::min<size_t>(input.size(), 1u << 30));
            auto bytes = reinterpret_cast<PUCHAR>(const_cast<char *>(input.data()));
            if (BCryptHashData(handle, bytes, count, 0) < 0)
                fail("hash", "cannot update SHA-2 digest");
            input.remove_prefix(count);
        }
#else
        if (EVP_DigestUpdate(handle.get(), input.data(), input.size()) != 1)
            fail("hash", "cannot update SHA-2 digest");
#endif
    }
    string finish() {
        string digest(length, '\0');
        auto result = reinterpret_cast<unsigned char *>(digest.data());
#ifdef _WIN32
        if (BCryptFinishHash(handle, result, length, 0) < 0)
#else
        unsigned len = 0;
        if (EVP_DigestFinal_ex(handle.get(), result, &len) != 1 || len != length)
#endif
            fail("hash", "SHA-2 digest failed");
        return digest;
    }
};
} // namespace
string hash(const string &input) {
    Context digest(Digest::sha256);
    digest.update(input);
    return hex_bytes(digest.finish());
}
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
