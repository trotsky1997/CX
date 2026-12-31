// SPDX-License-Identifier: Apache-2.0
#include "document.hpp"
#include "filesystem.hpp"
#include <string_view>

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
bool inside(const Path &parent, const Path &candidate) {
    auto base = fs::weakly_canonical(parent);
    auto full = fs::weakly_canonical(candidate);
    auto rel = full.lexically_relative(base);
    if (rel.empty() || rel.has_root_path() || *rel.begin() == "..")
        return false;
#ifdef _WIN32
    // weakly_canonical alone does not resolve all MinGW reparse points.
    auto cur = base;
    for (const auto &piece : rel) {
        if (piece == ".")
            continue;
        cur /= piece;
        if (fs::is_symlink(cur))
            return false;
    }
#endif
    return true;
}
Path local(const Path &base, const string &relative, const string &field) {
    auto p = path(relative);
    if (p.empty() || p.has_root_path() || relative.find(':') != string::npos ||
        relative.find('\\') != string::npos || relative.find('\n') != string::npos ||
        relative.find('\r') != string::npos)
        fail("path", field + " needs a relative path with forward slashes, got " + relative);
    for (const auto &part : p)
        if (part == ".." || part == "." || part.empty())
            fail("path", field + " contains an unsafe component: " + relative);
#ifdef _WIN32
    for (auto &part : p) {
        auto text = part.native();
        auto name = text.substr(0, text.find(L'.'));
        while (!name.empty() && name.back() == L' ')
            name.pop_back();
        for (auto &ch : name)
            if (ch >= L'a' && ch <= L'z')
                ch -= L'a' - L'A';
        if (text.ends_with(L'.') || text.ends_with(L' ') ||
            text.find_first_of(L"<>\"|?*") != std::wstring::npos || name == L"CON" ||
            name == L"AUX" || name == L"PRN" || name == L"NUL" || name == L"CONIN$" ||
            name == L"CONOUT$" ||
            (name.size() == 4 && (name.starts_with(L"COM") || name.starts_with(L"LPT")) &&
             std::wstring_view(L"0123456789\u00b9\u00b2\u00b3").find(name[3]) !=
                 std::wstring::npos))
            fail("path", field + " contains a reserved Windows name: " + relative);
    }
#endif
    if (!inside(base, base / p))
        fail("path", field + " escapes " + u8(base) + ": " + relative);
    return fs::weakly_canonical(base / p);
}
} // namespace cx
