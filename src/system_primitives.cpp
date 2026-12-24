// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include "codec.hpp"
#include <array>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <cerrno>
#include <sys/random.h>
#endif

namespace cx {
string trim(string s) {
    auto i = s.find_first_not_of(" \t\n\r");
    if (i == string::npos)
        return {};
    return s.substr(i, s.find_last_not_of(" \t\n\r") - i + 1);
}

string join(const Strings &v, const string &sep) {
    string s;
    for (const auto &e : v) {
        if (!s.empty())
            s += sep;
        s += e;
    }
    return s;
}


string nonce() {
    std::array<char, 12> bytes;
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(bytes.data()), ULONG(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        fail("system", "cannot create a temporary name");
#else
    size_t offset = 0;
    while (offset < bytes.size()) {
        auto count = getrandom(bytes.data() + offset, bytes.size() - offset, 0);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            fail("system", "cannot create a temporary name");
        offset += static_cast<size_t>(count);
    }
#endif
    return hex_bytes({bytes.data(), bytes.size()});
}
} // namespace cx
