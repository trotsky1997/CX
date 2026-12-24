// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"

namespace cx {
string u8(const Path &p) {
    auto s = p.generic_u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
}
Path path(const string &s) {
    if (s.find('\0') != string::npos)
        fail("path", "NUL in path");
    return Path(std::u8string(s.begin(), s.end()));
}
} // namespace cx
