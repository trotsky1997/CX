#include "conan.hpp"
#include <algorithm>
#include <sstream>

namespace cx {
namespace {
[[noreturn]] void invalid(const string &s) { fail("version", "unsupported Conan range: " + s); }
bool numeric(const string &s) {
    return !s.empty() && s.find_first_not_of("0123456789") == string::npos;
}
string significant(const string &v) {
    auto pos = v.find_first_not_of('0');
    return pos == string::npos ? "0" : v.substr(pos);
}
Strings parts(string text) {
    Strings result;
    for (size_t start = 0; start <= text.size();) {
        auto end = text.find('.', start);
        result.push_back(text.substr(start, end - start));
        if (end == string::npos)
            break;
        start = end + 1;
    }
    return result;
}
struct Version {
    Strings core, pre, build;
    explicit Version(string raw) {
        if (auto i = raw.find('+'); i != string::npos) {
            build = parts(raw.substr(i + 1));
            raw.resize(i);
        }
        if (auto i = raw.find('-'); i != string::npos) {
            pre = parts(raw.substr(i + 1));
            raw.resize(i);
        }
        core = parts(raw);
    }
};
int compare_parts(const Strings &a, const Strings &b) {
    for (size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        string x = i < a.size() ? a[i] : "0", y = i < b.size() ? b[i] : "0";
        if (x.empty() != y.empty())
            return x.empty() ? -1 : 1;
        if (numeric(x) && numeric(y)) {
            x = significant(x);
            y = significant(y);
            if (x.size() != y.size())
                return x.size() < y.size() ? -1 : 1;
        } else if (numeric(x) != numeric(y))
            return numeric(x) ? -1 : 1;
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}
int compare(const Version &a, const Version &b) {
    if (auto c = compare_parts(a.core, b.core))
        return c;
    if (a.pre.empty() != b.pre.empty())
        return a.pre.empty() ? 1 : -1;
    if (auto c = compare_parts(a.pre, b.pre))
        return c;
    if (a.build.empty() != b.build.empty())
        return a.build.empty() ? -1 : 1;
    return compare_parts(a.build, b.build);
}
struct Clause {
    string op, raw;
    Version value;
    bool test(const string &candidate, const Version &v) const {
        if (op == "*")
            return candidate.starts_with(raw);
        auto c = compare(v, value);
        if (op == "<")
            return c < 0;
        if (op == "<=")
            return c <= 0;
        if (op == ">")
            return c > 0;
        if (op == ">=")
            return c >= 0;
        return c == 0;
    }
};
string increment(string n) {
    for (size_t i = n.size(); i > 0; --i) {
        if (n[i - 1] != '9') {
            ++n[i - 1];
            return n;
        }
        n[i - 1] = '0';
    }
    return "1" + n;
}
struct Range {
    std::vector<std::vector<Clause>> branches;
    bool prerelease = false;
    explicit Range(const string &s) {
        if (!conan_range(s))
            invalid(s);
        string text = trim(s.substr(1, s.size() - 2));
        if (auto comma = text.find(','); comma != string::npos) {
            if (trim(text.substr(comma + 1)) != "include_prerelease")
                invalid(s);
            prerelease = true;
            text.resize(comma);
        }
        size_t p = 0;
        for (;;) {
            auto bar = text.find("||", p);
            std::istringstream input(text.substr(p, bar - p));
            std::vector<Clause> clauses;
            string term;
            while (input >> term) {
                auto n = term.find_first_not_of("=><^~");
                if (n == string::npos)
                    invalid(s);
                auto op = term.substr(0, n), v = term.substr(n);
                if (op.empty() && v.ends_with('*')) {
                    v.pop_back();
                    if (v.find_first_not_of(
                            "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._+-") !=
                        string::npos)
                        invalid(s);
                    clauses.push_back({"*", v, Version(v)});
                    continue;
                }
                if (v.empty() || v.starts_with('.') || v.contains("..") || v.ends_with('.') ||
                    v.find_first_not_of(
                        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._+-") !=
                        string::npos)
                    invalid(s);
                Version value(v);
                if (op == "~" || op == "^") {
                    if (!std::ranges::all_of(value.core, numeric))
                        invalid(s);
                    auto high = value.core;
                    size_t i = 0;
                    if (op == "^") {
                        while (i + 1 < high.size() && significant(high[i]) == "0")
                            ++i;
                    } else if (high.size() > 1)
                        i = 1;
                    high.resize(i + 1);
                    high[i] = increment(significant(high[i]));
                    auto limit = join(high, ".");
                    clauses.push_back({">=", v, value});
                    clauses.push_back({"<", limit, Version(limit + "-")});
                } else {
                    if (!op.empty() && op != "=" && op != "==" && op != ">" && op != "<" &&
                        op != ">=" && op != "<=")
                        invalid(s);
                    if ((op == "<" || op == ">=") && value.pre.empty())
                        value.pre = {""};
                    clauses.push_back({op, v, value});
                }
            }
            if (clauses.empty())
                invalid(s);
            branches.push_back(std::move(clauses));
            if (bar == string::npos)
                break;
            p = bar + 2;
        }
    }
    bool matches(const string &v) const {
        Version candidate(v);
        if (!prerelease && !candidate.pre.empty())
            return false;
        for (auto &path : branches) {
            if (std::ranges::all_of(path, [&](const Clause &c) { return c.test(v, candidate); }))
                return true;
        }
        return false;
    }
};
} // namespace

bool conan_range(const string &v) {
    return v.size() >= 3 && v.size() <= 128 && v.front() == '[' && v.back() == ']' &&
           v.substr(1, v.size() - 2)
                   .find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz01234567"
                                      "89 =<>|^~*.,_+-") == string::npos;
}
bool conan_newer(const string &x, const string &y) {
    int result = compare(Version(x), Version(y));
    return result == 0 ? x > y : result > 0;
}
string conan_select(const Strings &versions, const string &expression) {
    Range range(expression);
    for (const auto &v : versions)
        if (range.matches(v))
            return v;
    fail("version", "no matching Conan release for " + expression);
}
} // namespace cx
