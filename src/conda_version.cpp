// SPDX-License-Identifier: Apache-2.0
#include "conda.hpp"
#include <algorithm>
#include <cctype>
#include <array>

namespace cx {
namespace {
using Components = std::vector<Strings>;

bool digit(char c) { return c >= '0' && c <= '9'; }

Components components(const string &s) {
    Components result;
    for (size_t start = 0; start < s.size();) {
        auto end = s.find_first_of("._-", start);
        if (end == string::npos)
            end = s.size();
        Strings fields;
        if (!digit(s[start]))
            fields.emplace_back("0");
        for (size_t i = start; i < end;) {
            auto first = i++;
            while (i < end && digit(s[first]) == digit(s[i]))
                ++i;
            auto field = s.substr(first, i - first);
            if (digit(field.front())) {
                auto nz = field.find_first_not_of('0');
                field = nz == string::npos ? "0" : field.substr(nz);
            } else
                for (char &c : field)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            fields.push_back(std::move(field));
        }
        result.push_back(std::move(fields));
        start = end + 1;
    }
    return result;
}
int compare(const Components &a, const Components &b) {
    const Strings empty;
    const string zero = "0";
    auto weight = [](const string &s) {
        return s == "dev" ? 0 : s == "post" ? 3 : digit(s.front()) ? 2 : 1;
    };
    for (size_t k = 0; k < std::max(a.size(), b.size()); ++k) {
        auto &x = k < a.size() ? a[k] : empty;
        auto &y = k < b.size() ? b[k] : empty;
        for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
            auto &left = i < x.size() ? x[i] : zero;
            auto &right = i < y.size() ? y[i] : zero;
            if (left == right)
                continue;
            int l = weight(left), r = weight(right);
            if (l != r)
                return l < r ? -1 : 1;
            if (l == 2 && left.size() != right.size())
                return left.size() < right.size() ? -1 : 1;
            return left < right ? -1 : 1;
        }
    }
    return 0;
}
bool glob(const string &s, const string &pattern) {
    size_t i = 0, j = 0, star = string::npos, restart = 0;
    while (i < s.size()) {
        if (j < pattern.size() && pattern[j] == '*') {
            star = j++;
            restart = i;
        } else if (j < pattern.size() && pattern[j] == s[i]) {
            ++i;
            ++j;
        } else if (star != string::npos) {
            j = star + 1;
            i = ++restart;
        } else
            return false;
    }
    while (j < pattern.size() && pattern[j] == '*')
        ++j;
    return j == pattern.size();
}
bool match_term(const string &actual, const string &term) {
    if (term == "*")
        return true;
    auto at = term.find_first_not_of("<>=!");
    if (at == string::npos)
        fail("adapter", "malformed conda version match");
    auto op = term.substr(0, at), wanted = term.substr(at);
    if (wanted.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._+-*!") != string::npos)
        fail("adapter", "unsupported conda version match " + term);
    if (wanted.contains('*') || op == "=") {
        if (!op.empty() && op != "==" && op != "!=" && op != "=")
            fail("adapter", "unsupported wildcard comparison in " + term);
        bool yes;
        if (wanted.find('*') == wanted.size() - 1 || (op == "=" && !wanted.contains('*'))) {
            if (wanted.ends_with('*'))
                wanted.pop_back();
            if (wanted.ends_with('.'))
                wanted.pop_back();
            yes = actual.starts_with(wanted) &&
                  (actual.size() == wanted.size() || !digit(actual[wanted.size()]));
        } else
            yes = glob(actual, wanted);
        return op == "!=" ? !yes : yes;
    }
    int order = conda_compare(actual, wanted);
    if (op.empty() || op == "==")
        return order == 0;
    if (op == "!=")
        return order != 0;
    if (op == ">=")
        return order >= 0;
    if (op == "<=")
        return order <= 0;
    if (op == ">")
        return order > 0;
    if (op == "<")
        return order < 0;
    fail("adapter", "unsupported conda version operator in " + term);
}
} // namespace

int conda_compare(const string &a, const string &b) {
    if (a == b)
        return 0;
    auto split = [](const string &s) {
        auto epoch = s.find('!'), local = s.find('+');
        auto start = epoch == string::npos ? 0 : epoch + 1;
        return std::array<Components, 3>{
            components(epoch == string::npos ? "0" : s.substr(0, epoch)),
            components(s.substr(start, local - start)),
            components(local == string::npos ? "" : s.substr(local + 1))};
    };
    auto x = split(a), y = split(b);
    for (size_t i = 0; i < x.size(); ++i)
        if (int order = compare(x[i], y[i]))
            return order;
    return 0;
}
bool conda_matches(const string &version, const string &build, const string &constraint) {
    if (constraint.empty())
        return true;
    if (constraint.size() > 384)
        fail("adapter", "oversized conda requirement");
    auto split = constraint.find(' ');
    if (split != string::npos) {
        auto pattern = trim(constraint.substr(split + 1));
        if (pattern.empty() ||
            pattern.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+.-*") !=
                string::npos)
            fail("adapter", "unsupported conda build requirement " + constraint);
        if (!glob(build, pattern))
            return false;
    }
    auto range = constraint.substr(0, split);
    bool matched = false, group = true;
    for (size_t start = 0;;) {
        auto end = range.find_first_of(",|", start);
        auto term = range.substr(start, end - start);
        if (term.empty())
            fail("adapter", "missing conda version in " + range);
        group = match_term(version, term) && group;
        if (end == string::npos)
            return matched || group;
        if (range[end] == '|') {
            matched = matched || group;
            group = true;
        }
        start = end + 1;
    }
}
} // namespace cx
