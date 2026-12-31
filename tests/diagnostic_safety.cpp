// SPDX-License-Identifier: Apache-2.0
#include "safety.hpp"

using namespace cx;

namespace {
bool covered(unsigned first, unsigned last) {
    for (unsigned id = first; id <= last; ++id) {
        const string code = "CX" + std::to_string(id);
        const Json item = diagnostic_advice(code);
        if (!item.is_object() || item.size() != 3 || item.value("code", "") != code ||
            item.value("category", "").empty() || !item.at("suggestions").is_array() ||
            item.at("suggestions").size() != 1 || item.at("suggestions").at(0).get<string>().empty())
            return false;
    }
    return true;
}
}

int main() {
    if (!covered(1001, 1016) || !covered(1100, 1110) || !covered(2001, 2011) ||
        !covered(2099, 2099) || !covered(3001, 3010))
        return 1;
    if (!diagnostic_advice("cx1001").is_null() || !diagnostic_advice("CX2012").is_null() ||
        !diagnostic_advice("CX1001x").is_null())
        return 2;
    const Json item = diagnostic_advice("CX1001");
    if (item.value("category", "") != "allocation" ||
        item.at("suggestions").at(0).get<string>() != "Use a value, container or std::make_unique.")
        return 3;

    Json rows = Json::array({
        {{"severity", "note"}, {"message", "value or borrow originates here"}},
        {{"message", "[CX2002] moved"}, {"code", "CX1001"}, {"source", "main.cx"},
         {"line", 12}, {"column", 15}, {"extra", 1}},
        {{"severity", "note"}, {"message", "value or borrow originates here in input"},
         {"source", "origin.cx"}, {"line", 8}},
        {{"severity", "note"}, {"message", "state changed here"}, {"use", {{"file", "old.cx"}, {"line", 9}}}},
        {{"code", "CX3001"}, {"message", "[CX11] incomplete"}, {"use", {{"line", 18}}}},
        {{"severity", "error"}, {"message", "unrelated"}},
        {{"severity", "note"}, {"message", "state changed here"}, {"source", "orphan.cx"}},
        {{"code", "CX2001"}, {"message", "[CX9999] unknown"}}
    });
    annotate_safety(rows);
    const auto& moved = rows[1];
    if (moved.value("code", "") != "CX2002" || moved.value("category", "") != "move" ||
        moved.value("extra", 0) != 1 || moved.at("use").value("file", "") != "main.cx" ||
        moved.at("use").value("line", 0) != 12 || moved.at("use").value("column", 0) != 15)
        return 4;
    if (moved.at("origin").value("file", "") != "origin.cx" || moved.at("origin").value("line", 0) != 8 ||
        moved.at("origin").value("column", -1) != 0 || moved.at("invalidation").value("file", "") != "old.cx" ||
        moved.at("invalidation").value("line", 0) != 9 || moved.at("invalidation").contains("column"))
        return 5;
    if (rows[4].value("category", "") != "bounds" || rows[4].at("use").size() != 1 ||
        rows[4].at("use").value("line", 0) != 18 || rows[4].contains("invalidation") ||
        rows[7].contains("category") || rows[0].contains("use") || rows[6].contains("use"))
        return 6;
    Json object = {{"code", "CX1001"}};
    annotate_safety(object);
    if (object.size() != 1 || object.contains("suggestions"))
        return 7;
    return 42;
}
