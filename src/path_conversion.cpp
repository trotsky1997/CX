// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"

namespace cx {
string u8(const Path &p) {
#ifdef __linux__
    // Linux native filesystem bytes already have the selected char encoding.
    return p.generic_string();
#else
    auto s = p.generic_u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
#endif
}
Path path(const string &s) {
    if (s.find('\0') != string::npos)
        fail("path", "NUL in path");
#ifdef __linux__
    return Path(s);
#else
    return Path(std::u8string(s.begin(), s.end()));
#endif
}
} // namespace cx
