// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "digest.hpp"
#include <algorithm>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

namespace cx::digest_detail {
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
} // namespace cx::digest_detail
