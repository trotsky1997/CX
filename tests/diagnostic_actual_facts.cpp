// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iterator>

using namespace cx;

int main(int argc, char** argv) {
    assert(argc == 4 || argc == 5);
    const auto input = fs::absolute(path(argv[1]));
    const auto sidecar = fs::absolute(path(argv[2]));
    std::ifstream stderr_file(argv[3], std::ios::binary);
    assert(stderr_file);
    const string raw((std::istreambuf_iterator<char>(stderr_file)), {});
    auto rows = compiler_messages(raw);
    assert(!rows.empty());
    const auto original = rows;
    size_t conversion = rows.size();
    join_diagnostic_facts(sidecar, input.parent_path(), input, rows);
    if (argc == 5) {
        assert(string(argv[4]) == "message-only");
        const auto records = diagnostic_rows("compiler",raw,rows);
        assert(!records.empty() && user_diagnostic("compiler",records));
        for (const auto& record : records) {
            assert(record.value("classification","") != "frontend" && record.value("code","") != "CX4004");
            assert(!record.contains("actual") && !record.contains("expected"));
        }
        std::cout << Json{{"diagnostics",records},{"terminal",render_diagnostics(records,false)}}.dump() << '\n';
        return 0;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].value("severity", "") == "error" && rows[i].contains("fact") &&
            rows[i]["fact"].value("kind", "") == "conversion") {
            conversion = i;
            break;
        }
    }
    assert(conversion < rows.size());
    const auto& row = rows[conversion];
    assert(row["message"] == original[conversion]["message"] && row.contains("frontendOrdinal"));
    assert(row.at("frontendLocation").at("source") == u8(input));
    assert(row.at("frontendLocation").at("columnUnit") == "byte" &&
           row.at("frontendLocation").at("provenance") == "cxc");
    assert(!row["fact"]["expectedType"].get<string>().empty());
    assert(!row["fact"]["actualType"].get<string>().empty());

    const auto diagnosed = diagnostic_rows("compiler", raw, rows);
    bool typed = false;
    for (const auto& item : diagnosed)
        if (item.value("code", "") == "CX4004" && item.value("classification", "") == "frontend")
            typed = item.contains("actual") && item.contains("expected");
    assert(typed && user_diagnostic("compiler", diagnosed));
    const auto human = render_diagnostics(diagnosed, false);
    assert(human.find("CX4004") != string::npos);
    std::cout << Json{{"diagnostics",diagnosed},{"terminal",human}}.dump() << '\n';

    // A real row whose physical coordinate changed no longer qualifies.
    auto stale = original;
    stale[conversion]["line"] = original[conversion]["line"].get<int>() + 1000;
    const auto stale_before = stale;
    join_diagnostic_facts(sidecar, input.parent_path(), input, stale);
    assert(stale[conversion] == stale_before[conversion]);

    // A duplicate physical matching row is ambiguous: do not attach facts.
    auto duplicate = original;
    duplicate.push_back(original[conversion]);
    const auto duplicate_before = duplicate;
    join_diagnostic_facts(sidecar, input.parent_path(), input, duplicate);
    assert(duplicate[conversion] == duplicate_before[conversion]);
    assert(duplicate.back() == duplicate_before.back());

    // Corrupt a local copy of the actual sidecar, leaving producer output intact.
    std::ifstream in(sidecar);
    string first;
    assert(static_cast<bool>(std::getline(in, first)));
    auto malformed = Json::parse(first);
    malformed["schema"] = "unsupported";
    const auto invalid = sidecar.parent_path() / "diagnostic-malformed.jsonl";
    std::ofstream out(invalid);
    out << malformed.dump() << '\n';
    out.close();
    auto fallback = original;
    join_diagnostic_facts(invalid, input.parent_path(), input, fallback);
    const auto compatible=diagnostic_rows("compiler",raw,fallback);
    assert(fallback == original && user_diagnostic("compiler", compatible));
    assert(std::any_of(compatible.begin(),compatible.end(),[](const auto& r) {
        return r.value("code","")=="CX4004" && r.value("classification","")=="backend-pattern" &&
               !r.contains("frontendLocation") && !r.contains("frontendOrdinal");
    }));
}
