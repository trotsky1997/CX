#pragma once
#include "cx.hpp"

namespace cx {
inline Json core_reference(const Path& support, const string& name, const Path& evidence = {}) {
    auto catalogue = Json::parse(read(support / "cx/core/contracts.json"));
    if (catalogue.at("format") != "cx-core-contracts/1")
        fail("reference", "unknown CX Core contract version");
    Json hits = Json::array();
    for (const auto& entry : catalogue.at("symbols")) {
        if (entry.at("name") == name || entry.at("signature") == name)
            hits.push_back(entry);
    }
    if (hits.empty()) fail("reference", "no CX Core contract for " + name);
    // Name matches aid navigation only. Do not trust an external report for
    // optimization, or promote a model theorem to a source-level guarantee.
    if (!evidence.empty()) {
        auto input = Json::parse(read(evidence), nullptr, false);
        if (!input.is_object() || !input.contains("format") || input["format"] != "cx-formal-check/1" ||
            !input.contains("results") || !input["results"].is_array() || input["results"].empty())
            fail("reference", "expected a nonempty cx-formal-check/1 report");
        for (const auto& result : input.at("results")) {
            for (auto field : {"theorem", "package", "id", "instance", "status", "achieved", "proofDigest"})
                if (!result.is_object() || !result.contains(field) || !result.at(field).is_string())
                    fail("reference", "malformed proof result");
            for (auto& entry : hits)
                for (const auto& theorem : entry.at("obligations"))
                    if (theorem == result.at("theorem")) {
                        Json record{{"trusted", false}};
                        for (auto key : {"theorem", "package", "id", "instance", "status", "achieved", "proofDigest"})
                            record[key] = result.at(key);
                        entry["reported"].push_back(std::move(record));
                    }
        }
    }
    return Json{{"format","cx-core-reference/1"}, {"query",name}, {"matches",hits},
                {"source","support/cx/core/contracts.json"}};
}
} // namespace cx
