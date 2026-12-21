#pragma once
#include "cx.hpp"

namespace cx {
inline Json core_reference(const Path& support, const string& name) {
    auto catalogue = Json::parse(read(support / "cx/core/contracts.json"));
    if (catalogue.at("format") != "cx-core-contracts/1")
        fail("reference", "unknown CX Core contract version");
    Json hits = Json::array();
    for (const auto& entry : catalogue.at("symbols")) {
        if (entry.at("name") == name || entry.at("signature") == name)
            hits.push_back(entry);
    }
    if (hits.empty()) fail("reference", "no CX Core contract for " + name);
    return Json{{"format","cx-core-reference/1"}, {"query",name}, {"matches",hits},
                {"source","support/cx/core/contracts.json"}};
}
} // namespace cx
