// SPDX-License-Identifier: Apache-2.0
#include "cx/analyzer/cleanup_exit_query.hpp"
#include <cassert>

using cx::analyzer::Json;
using cx::analyzer::cleanup_exit_query;

int main() {
    Json first{{"handler", 2}, {"origin", 4}, {"exit", 8}, {"block", 10},
        {"instructionLocations", Json::array({Json{{"instruction", 17}, {"line", 3}}})}};
    Json second{{"handler", 2}, {"origin", 5}, {"exit", 9}, {"block", 11}};
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"complete", true},
        {"functions", Json::array({Json{{"name", "f"}, {"symbol", 12},
            {"instructionLocations", Json::array({Json{{"instruction", 17}}})},
            {"nativeExceptionFlow", Json{{"status", "computed"}, {"completed", true},
                {"cleanupExitPaths", Json{{"status", "computed"}, {"completed", true},
                    {"paths", Json::array({first, second})}}}}}}})}};
    auto all = cleanup_exit_query(report, Json::object());
    assert(all.at("status") == "reported");
    assert(all.at("paths").size() == 2);
    assert(all.at("relation") == "may-reach");
    assert(all.at("provesDestructorExecution") == false);
    assert(all.at("provesConcreteDestructionPath") == false);
    auto selected = cleanup_exit_query(report, Json{{"function", "f"}, {"symbol", 12},
        {"handler", 2}, {"origin", 4}, {"exit", 8}, {"block", 10}});
    assert(selected.at("paths").size() == 1);
    assert(selected.at("paths").at(0).at("record") == first);
    assert(selected.at("paths").at(0).at("instructionLocations") == first.at("instructionLocations"));
    for (const char* key : {"handler", "origin", "exit", "block"}) {
        auto miss = cleanup_exit_query(report, Json{{key, 999}});
        assert(miss.at("paths").empty());
    }
    assert(cleanup_exit_query(report, Json{{"function", "F"}}).at("paths").empty());
    assert(cleanup_exit_query(report, Json{{"symbol", "12"}}).at("status") == "unknown");
    assert(cleanup_exit_query(report, Json{{"origin", -1}}).at("status") == "unknown");
    assert(cleanup_exit_query(report, Json{{"unexpected", 1}}).at("reason") == "unsupported-selector");
    assert(cleanup_exit_query(report, nullptr).at("reason") == "query-must-be-object");
    assert(cleanup_exit_query(Json::object(), Json::object()).at("status") == "unsupported");
    report["functions"][0]["nativeExceptionFlow"]["cleanupExitPaths"]["completed"] = false;
    assert(cleanup_exit_query(report, Json::object()).at("paths").empty());
    report["functions"][0]["nativeExceptionFlow"]["cleanupExitPaths"] = Json::array({second});
    auto direct = cleanup_exit_query(report, Json::object());
    assert(direct.at("paths").size() == 1);
    assert(!direct.at("paths").at(0).contains("instructionLocations"));
    report = nullptr;
    assert(selected.at("paths").at(0).at("record") == first);
}
