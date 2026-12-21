// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>
#include <array>
#include <tuple>

namespace cx::core_reference_detail {

inline bool nonempty(const Json &v) {
    return v.is_string() && !v.get_ref<const string &>().empty();
}

inline bool digest(const Json &v) {
    if (!v.is_string()) return false;
    const auto &s = v.get_ref<const string &>();
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == string::npos;
}

inline bool has(const Json &o, const char *key) {
    return o.contains(key) && nonempty(o.at(key));
}

// Validate all rows, including the ones outside the symbol query. Reject
// duplicate identities and inconsistent summaries even for partial reports.
// A valid shape cannot establish the provenance of a user-provided file.
inline void validate_report(const Json &doc) {
    if (!doc.is_object() || !has(doc, "format") || doc.at("format") != "cx-formal-check/1" ||
        !has(doc, "command") || doc.at("command") != "formal check" ||
        !has(doc, "selection") ||
        !std::set<string>{"workspace", "package", "subset"}.contains(doc.at("selection").get<string>()) ||
        !doc.contains("toolchainDigest") || !digest(doc.at("toolchainDigest")) ||
        !doc.contains("policyDigest") || !digest(doc.at("policyDigest")) ||
        !doc.contains("ok") || !doc.at("ok").is_boolean() ||
        !doc.contains("exitCode") || !doc.at("exitCode").is_number_integer() ||
        !doc.contains("results") || !doc.at("results").is_array() || doc.at("results").empty())
        fail("reference", "expected a nonempty cx-formal-check/1 report with policy and toolchain digests");

    static const std::array<string, 5> levels{"none", "model", "bound", "source", "transform"};
    static const std::set<string> statuses{
        "passed", "failed", "blocked", "stale", "unsupported", "timeout", "error"};
    std::set<std::tuple<string, string, string>> identities;
    bool all_passed = true;
    for (const auto &row : doc.at("results")) {
        for (auto field : {"package", "id", "instance", "statement", "theorem",
                           "minimum", "achieved", "status"})
            if (!has(row, field)) fail("reference", string("invalid proof result field: ") + field);
        if (!identities.emplace(row.at("package").get<string>(), row.at("id").get<string>(),
                                row.at("instance").get<string>()).second)
            fail("reference", "duplicate proof result identity");

        const auto need = std::find(levels.begin() + 1, levels.end(), row.at("minimum").get<string>());
        const auto got = std::find(levels.begin(), levels.end(), row.at("achieved").get<string>());
        const bool passed = row.at("status") == "passed";
        if (need == levels.end() || got == levels.end() || (passed && got < need) ||
            !statuses.contains(row.at("status").get<string>()))
            fail("reference", "unknown proof status or inconsistent evidence level");
        if (!row.contains("proofDigest") || !digest(row.at("proofDigest")) ||
            !row.contains("bindingDigest") ||
            (!digest(row.at("bindingDigest")) &&
             (got >= levels.begin() + 2 || !row.at("bindingDigest").is_null())))
            fail("reference", "invalid proof or binding digest");

        if (!row.contains("axioms") || !row.at("axioms").is_array())
            fail("reference", "missing proof axiom list");
        std::set<string> seen;
        for (const auto &axiom : row.at("axioms"))
            if (!nonempty(axiom) || !seen.insert(axiom.get<string>()).second)
                fail("reference", "invalid or repeated axiom");
        if (!row.contains("diagnostics") || !row.at("diagnostics").is_array() ||
            row.at("diagnostics").empty() != passed)
            fail("reference", "proof diagnostics inconsistent with status");
        for (const auto &d : row.at("diagnostics"))
            if (!has(d, "code") || !has(d, "message"))
                fail("reference", "proof diagnostic missing code or message");
        all_passed &= passed;
    }
    if (doc.at("ok") != all_passed || doc.at("exitCode") != (all_passed ? 0 : 1))
        fail("reference", "proof summary disagrees with individual results");
}

inline Json parse_report(const string &s) {
    if (s.find('\0') != string::npos) fail("reference", "embedded NUL in proof report");
    // Duplicate JSON keys must never silently override a status or digest.
    std::vector<std::set<string>> keys;
    using Event = Json::parse_event_t;
    auto doc = Json::parse(s, [&](int depth, Event event, Json &v) {
        if (depth > 64) fail("reference", "proof report nesting exceeds 64 levels");
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::object_end) keys.pop_back();
        if (event == Event::key && !keys.back().insert(v.get<string>()).second)
            fail("reference", "duplicate JSON field in proof report");
        return true;
    }, false);
    validate_report(doc);
    return doc;
}

inline void attach(Json &output, const Json &report) {
    Json meta{{"trusted", false}, {"match", "theorem-name-only"}};
    for (auto key : {"ok", "exitCode", "selection", "policyDigest", "toolchainDigest"})
        meta[key] = report.at(key);
    output["report"] = std::move(meta);
    for (auto &entry : output.at("matches")) entry["reported"] = Json::array();
    // Copy only the protocol fields. Never import "proofs", "trusted" or
    // other extensions from externally supplied evidence.
    for (const auto &row : report.at("results")) {
        for (auto &entry : output.at("matches")) {
            const auto &names = entry.at("obligations");
            if (std::find(names.begin(), names.end(), row.at("theorem")) == names.end())
                continue;
            Json record{{"trusted", false}, {"match", "theorem-name-only"},
                        {"diagnosticCodes", Json::array()}};
            for (auto key : {"theorem", "statement", "package", "id", "instance", "status",
                             "minimum", "achieved", "proofDigest", "bindingDigest", "axioms"})
                record[key] = row.at(key);
            for (const auto &d : row.at("diagnostics"))
                record["diagnosticCodes"].push_back(d.at("code"));
            entry["reported"].push_back(std::move(record));
        }
    }
}
} // namespace cx::core_reference_detail

namespace cx {
inline Json core_reference(const Path &support, const string &name, const Path &evidence = {}) {
    const auto catalogue = Json::parse(read(support / "cx/core/contracts.json"), nullptr, false);
    if (!catalogue.is_object() || !catalogue.contains("format") ||
        catalogue.at("format") != "cx-core-contracts/1" ||
        !catalogue.contains("symbols") || !catalogue.at("symbols").is_array() ||
        !catalogue.contains("diagnostics") || !catalogue.at("diagnostics").is_object())
        fail("reference", "invalid CX Core contract catalogue");

    Json hits = Json::array();
    const auto &diagnostics = catalogue.at("diagnostics");
    const bool by_code = diagnostics.contains(name);
    for (const auto &entry : catalogue.at("symbols")) {
        const auto &errors = entry.at("errors");
        const bool alias = entry.contains("aliases") &&
            std::find(entry.at("aliases").begin(), entry.at("aliases").end(), name) !=
                entry.at("aliases").end();
        if (!alias && entry.at("name") != name && entry.at("signature") != name &&
            !(by_code && std::find(errors.begin(), errors.end(), name) != errors.end()))
            continue;
        auto hit = entry;
        hit["diagnostics"] = Json::array();
        for (const auto &code : errors) {
            if (by_code && code != name) continue;
            if (!code.is_string() || !diagnostics.contains(code.get<string>()))
                fail("reference", "contract names an unknown diagnostic");
            hit["diagnostics"].push_back({{"code", code}, {"severity", "error"},
                {"message", diagnostics.at(code.get<string>())}, {"symbol", entry.at("name")}});
        }
        hits.push_back(std::move(hit));
    }
    if (hits.empty()) fail("reference", "no CX Core contract for " + name);
    Json output{{"format", "cx-core-reference/1"}, {"query", name}, {"matches", std::move(hits)},
                {"source", "support/cx/core/contracts.json"}};
    if (!evidence.empty()) {
        std::error_code ec;
        if (!fs::is_regular_file(evidence, ec) ||
            fs::file_size(evidence, ec) > 16 * 1024 * 1024 || ec)
            fail("reference", "proof report must be a regular file of at most 16 MiB");
        core_reference_detail::attach(output, core_reference_detail::parse_report(read(evidence)));
    }
    return output;
}
} // namespace cx
