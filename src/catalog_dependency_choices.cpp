// SPDX-License-Identifier: Apache-2.0
#include "catalog_dependency_choices.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace cx::upstream_native {
namespace {

bool space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::string trim(const std::string& s) {
    std::size_t first = 0, last = s.size();
    while (first < last && space(s[first])) ++first;
    while (last > first && space(s[last - 1])) --last;
    return s.substr(first, last - first);
}

bool numeric_parts(const std::string& s, std::vector<std::string>& parts) {
    parts.clear();
    if (s.empty()) return false;
    std::size_t start = 0;
    while (start < s.size()) {
        auto end = s.find('.', start);
        if (end == std::string::npos) end = s.size();
        if (end == start) return false;
        for (auto i = start; i < end; ++i)
            if (s[i] < '0' || s[i] > '9') return false;
        auto significant = start;
        while (significant + 1 < end && s[significant] == '0') ++significant;
        parts.push_back(s.substr(significant, end - significant));
        if (end == s.size()) return true;
        start = end + 1;
    }
    return false;
}

int compare_numeric(const std::vector<std::string>& a,
                    const std::vector<std::string>& b) {
    const std::string zero = "0";
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        const auto& x = i < a.size() ? a[i] : zero;
        const auto& y = i < b.size() ? b[i] : zero;
        if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

struct Clause {
    std::string op;
    std::string version;
    std::vector<std::string> parts;
};

bool parse_expression(const std::string& expression, std::vector<Clause>& clauses) {
    auto s = trim(expression);
    if (s == "*") return true;
    if (s.empty()) return false;
    std::size_t start = 0;
    while (start <= s.size()) {
        auto end = s.find(',', start);
        if (end == std::string::npos) end = s.size();
        auto term = trim(s.substr(start, end - start));
        if (term.empty()) return false;
        Clause clause;
        std::size_t pos = 0;
        if (term[0] == '<' || term[0] == '>' || term[0] == '=') {
            clause.op = term.substr(0, 1);
            ++pos;
            if (clause.op != "=" && pos < term.size() && term[pos] == '=') {
                clause.op += '=';
                ++pos;
            }
        } else {
            clause.op = "=";
        }
        clause.version = trim(term.substr(pos));
        if (clause.version.empty()) return false;
        for (char c : clause.version)
            if (space(c) || c == '<' || c == '>' || c == '=' || c == '*' || c == ',')
                return false;
        if (clause.op != "=" && !numeric_parts(clause.version, clause.parts))
            return false;
        clauses.push_back(std::move(clause));
        if (end == s.size()) break;
        start = end + 1;
    }
    return true;
}

bool matches_version(const std::string& version, const std::vector<Clause>& clauses) {
    if (version.empty()) return false;
    for (const auto& clause : clauses) {
        if (clause.op == "=") {
            if (version != clause.version) return false;
            continue;
        }
        std::vector<std::string> parts;
        if (!numeric_parts(version, parts)) return false;
        int cmp = compare_numeric(parts, clause.parts);
        if ((clause.op == "<" && cmp >= 0) ||
            (clause.op == "<=" && cmp > 0) ||
            (clause.op == ">" && cmp <= 0) ||
            (clause.op == ">=" && cmp < 0)) return false;
    }
    return true;
}

std::string encode(const std::string& s) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

} // namespace

std::string catalog_dependency_choice_label(const CatalogDependencyCandidate& candidate) {
    const auto& r = candidate.record;
    return encode(r.provider) + "/" + encode(r.registry) + "/" +
           encode(r.native_id) + "@" + encode(candidate.version);
}

CatalogDependencyChoices catalog_dependency_choices(
    const std::vector<CatalogDependencyCandidate>& candidates,
    const CatalogDependencyRule& rule) {
    CatalogDependencyChoices result;
    std::vector<Clause> clauses;
    if (rule.provider.empty() || rule.registry.empty() || rule.key.empty() ||
        (rule.key_kind != DependencyKeyKind::native_id && rule.key_kind != DependencyKeyKind::name) ||
        !parse_expression(rule.version_expression, clauses)) {
        result.status = DependencyChoiceStatus::invalid_rule;
        result.explanation = "A provider, registry, key and valid version expression are required.";
        return result;
    }

    std::set<std::string> identities;
    std::map<std::pair<std::string, std::string>, CatalogDependencyCandidate> selected;
    for (const auto& candidate : candidates) {
        const auto& r = candidate.record;
        if (r.provider != rule.provider || r.registry != rule.registry || r.native_id.empty())
            continue;
        const auto& key = rule.key_kind == DependencyKeyKind::native_id ? r.native_id : r.name;
        if (key != rule.key) continue;
        identities.insert(r.native_id);
        if (!matches_version(candidate.version, clauses)) continue;
        auto id = std::make_pair(r.native_id, candidate.version);
        auto inserted = selected.emplace(id, candidate);
        if (!inserted.second && r.name < inserted.first->second.record.name)
            inserted.first->second = candidate;
    }
    for (const auto& entry : selected)
        result.choices.push_back({entry.second, catalog_dependency_choice_label(entry.second)});

    if (identities.size() > 1) {
        result.status = DependencyChoiceStatus::ambiguous;
        result.explanation = "The name identifies multiple native packages in this registry; select a native ID.";
    } else if (identities.empty()) {
        result.status = DependencyChoiceStatus::missing;
        result.explanation = "No package matches the key in the specified provider and registry.";
    } else if (result.choices.empty()) {
        result.status = DependencyChoiceStatus::missing;
        result.explanation = "The package exists, but no supplied version satisfies the expression.";
    } else {
        result.status = DependencyChoiceStatus::available;
        result.explanation = "Matching versions are available for the selected native package.";
    }
    return result;
}

} // namespace cx::upstream_native
