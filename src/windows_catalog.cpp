// SPDX-License-Identifier: Apache-2.0
#include "windows_catalog.hpp"
#include <algorithm>
#include <cctype>
#include <string_view>

namespace cx::winfeed {
namespace {
bool word(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// Numeric components are compared as digit strings so that even a date or
// upstream revision larger than 64 bits can participate in the same ordering.
bool newer(const string &left, const string &right) {
    std::string_view a(left), b(right);
    while (!a.empty() && !b.empty()) {
        if (std::isdigit(static_cast<unsigned char>(a[0])) &&
            std::isdigit(static_cast<unsigned char>(b[0]))) {
            auto token = [](std::string_view &v) {
                auto n = std::min(v.size(), v.find_first_not_of("0123456789"));
                auto part = v.substr(0, n);
                v.remove_prefix(n);
                part.remove_prefix(std::min(part.size() - 1, part.find_first_not_of('0')));
                return part;
            };
            auto x = token(a), y = token(b);
            if (x.size() != y.size())
                return x.size() > y.size();
            if (x != y)
                return x > y;
            continue;
        }
        if (a[0] != b[0]) {
            if (a[0] == '-' || b[0] == '-')
                return b[0] == '-';
            return static_cast<unsigned char>(a[0]) > static_cast<unsigned char>(b[0]);
        }
        a.remove_prefix(1);
        b.remove_prefix(1);
    }
    if (a.empty() && b.empty())
        return left > right;
    return a.empty() ? b.starts_with('-') : !a.starts_with('-');
}
} // namespace

string lower(string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    return s;
}

string encode(std::string_view value, bool keep_slashes) {
    constexpr char hex[] = "0123456789ABCDEF";
    string out;
    for (unsigned char c : value) {
        if (word(c) || c == '_' || c == '.' || c == '-' || c == '~' || (keep_slashes && c == '/'))
            out += c;
        else {
            out += '%';
            out += hex[c / 16];
            out += hex[c % 16];
        }
    }
    return out;
}

bool component(std::string_view s) {
    return !s.empty() && s.size() <= 255 && s.front() != '.' && s.back() != '.' &&
           std::ranges::all_of(s, [](unsigned char c) {
               return word(c) || c == '-' || c == '_' || c == '.' || c == '+';
           });
}

bool contains(const string &s, const string &query) {
    return query.empty() || lower(s).contains(lower(query));
}

bool windows(const Machine &target, Json &row) {
    if (target.os == "windows")
        return true;
    row["recipeWarning"] = "Windows artifact unavailable for " + target.id +
                           ". Select --target windows-x64-gnu to resolve it.";
    return false;
}

string text(const Json &j, const string &key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<string>() : "";
}

Strings strings(const Json &j) {
    if (j.is_string())
        return {j.get<string>()};
    if (j.is_null())
        return {};
    if (!j.is_array() || !std::ranges::all_of(j, [](const Json &v) { return v.is_string(); }))
        fail("catalog", "expected a string or string list");
    return j.get<Strings>();
}

Strings paths(const Registry &reg, const string &prefix, const string &extension) {
    Strings result;
    if (reg.documents) {
        for (auto it = reg.documents->lower_bound(prefix);
             it != reg.documents->end() && it->first.starts_with(prefix); ++it)
            if (lower(it->first).ends_with(extension))
                result.push_back(it->first);
    } else if (!reg.directory.empty()) {
        auto folder = prefix.ends_with('/') ? prefix.substr(0, prefix.size() - 1) : prefix;
        auto dir = folder.empty() ? reg.directory : local(reg.directory, folder, "registry folder");
        if (!fs::is_directory(dir))
            return {};
        for (const auto &entry : fs::recursive_directory_iterator(dir)) {
            if (entry.is_symlink() || !entry.is_regular_file())
                continue;
            auto rel = u8(entry.path().lexically_relative(reg.directory));
            std::replace(rel.begin(), rel.end(), '\\', '/');
            if (lower(rel).ends_with(extension))
                result.push_back(std::move(rel));
        }
        std::ranges::sort(result);
    }
    return result;
}

void validate_url(const string &url) {
    if (!url.starts_with("https://") || url.size() > 4096 || url.find_first_of("/?", 8) == 8 ||
        url.size() == 8 || url.substr(8, url.find_first_of("/?", 8) - 8).contains('@') ||
        std::ranges::any_of(
            url, [](unsigned char c) { return c <= 32 || c == 127 || c == '\\' || c == '#'; }))
        fail("registry", "Windows package requires a credential-free HTTPS artifact URL");
}

string integrity(string algorithm, string hex) {
    algorithm = lower(algorithm);
    hex = lower(hex);
    size_t length = algorithm == "sha256"   ? 64
                    : algorithm == "sha512" ? 128
                    : algorithm == "sha384" ? 96
                                            : 0;
    if (!length || hex.size() != length ||
        hex.find_first_not_of("0123456789abcdef") != string::npos)
        fail("integrity", "missing or invalid Windows artifact checksum");
    return algorithm + ":" + hex;
}

Json payload(const string &url, const string &digest, const string &filename, const string &strip,
             bool raw, const Json &deps, const Json &identity) {
    validate_url(url);
    if (raw && !component(filename))
        fail("registry", "invalid portable file name");
    if (strip.empty() || strip.starts_with('/') || strip.contains(':') || strip.contains('\\') ||
        strip.contains("//") || strip.find('\0') != string::npos)
        fail("registry", "unsafe registry extraction directory");
    if (strip != ".")
        for (auto &p : path(strip))
            if (p == "." || p == "..")
                fail("registry", "unsafe registry extraction directory");
    Json out = {{"urls", Json::array({url})},
                {"integrity", digest},
                {"stripPrefix", strip},
                {"payload", raw ? "binary" : "auto"},
                {"extraction", raw ? "file" : "archive"},
                {"patches", Json::array()},
                {"dependencies", deps}};
    if (raw)
        out["filename"] = filename;
    if (digest.starts_with("sha256:"))
        out["sha256"] = digest.substr(7);
    out["recipeSha256"] = hash(Json::array({out, identity}).dump());
    return out;
}

Json detail(const Registry &reg, const string &name, const string &at, Strings versions,
            const Machine &target) {
    if (versions.empty())
        fail("missing", "cannot find " + reg.name + ":" + name);
    std::ranges::sort(versions, newer);
    versions.erase(std::unique(versions.begin(), versions.end()), versions.end());
    if (!at.empty() && std::ranges::find(versions, at) == versions.end())
        fail("version", reg.name + ":" + name + " has no version " + at);
    Json row = {{"registry", reg.name},
                {"name", name},
                {"versions", versions},
                {"latest_version", versions.front()},
                {"platforms", Json::array({"windows"})},
                {reg.format, {{"target", target.id}, {"executesInstaller", false}}}};
    if (!at.empty())
        row["requested_version"] = at;
    return row;
}

Json lookup(const Registry &r, const string &name, const string &at, const Machine &t, bool list) {
    if (!list && !component(name))
        fail("registry", "invalid Windows package identifier");
    if (r.format == "winget")
        return winget(r, name, at, t, list);
    if (r.format == "scoop")
        return scoop(r, name, at, t, list);
    if (r.format == "choco")
        return chocolatey(r, name, at, t, list);
    fail("registry", "unrecognized Windows catalog " + r.format);
}
} // namespace cx::winfeed

namespace cx {
Json windows_catalog_detail(const Registry &reg, const string &name, const string &at,
                            const Machine &target, bool) {
    return winfeed::lookup(reg, name, at, target, false);
}
Json windows_catalog_listing(const Registry &reg, const string &query, const Machine &target) {
    return winfeed::lookup(reg, query, "", target, true);
}
} // namespace cx
