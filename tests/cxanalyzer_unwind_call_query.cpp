// SPDX-License-Identifier: Apache-2.0
#include "cx/analyzer/unwind_call_query.hpp"

#include <cassert>

using cx::analyzer::Json;
using cx::analyzer::unwind_call_query;

int main() {
    const Json first{{"caller", "f"}, {"callee", "g"}, {"instruction", 7},
        {"boundary", "invoke"}, {"status", "unknown"},
        {"localCleanupExits", Json::array({Json{{"origin", 7}, {"exit", 9}, {"block", 3}}})}};
    const Json second{{"caller", "f"}, {"callee", "h"}, {"instruction", 8},
        {"boundary", "call"}, {"localCleanupExits", Json::array()}};
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"complete", false},
        {"unwindCalls", Json::array({first, second})}};

    const Json selected = unwind_call_query(report, Json{{"caller", "f"}, {"callee", "g"},
        {"instruction", 7}, {"boundary", "invoke"}});
    assert(selected.at("status") == "reported");
    assert(selected.at("calls").size() == 1);
    assert(selected.at("calls").at(0).at("record") == first);
    assert(selected.at("calls").at(0).at("record").at("status") == "unknown");
    assert(selected.at("calls").at(0).at("record").at("localCleanupExits") == first.at("localCleanupExits"));
    assert(selected.at("reportComplete") == false);
    assert(selected.at("provesConcreteUnwindPath") == false);
    assert(unwind_call_query(report, Json::object()).at("calls").size() == 2);

    for (const Json& query : {Json{{"caller", "missing"}}, Json{{"callee", "missing"}},
                              Json{{"instruction", 99}}, Json{{"boundary", "missing"}}}) {
        const Json result = unwind_call_query(report, query);
        assert(result.at("status") == "unknown");
        assert(result.at("calls").empty());
    }
    report.erase("unwindCalls");
    report["functions"] = Json::array({Json{{"unwindCalls", Json::array({first})}}});
    assert(unwind_call_query(report, Json::object()).at("status") == "unknown");
    report["unwindCalls"] = Json::array();
    assert(unwind_call_query(report, Json::object()).at("status") == "unknown");

    report["unwindCalls"] = Json{{"status", "unknown"}, {"completed", false},
        {"records", Json::array({first})}};
    const Json wrapped = unwind_call_query(report, Json::object());
    assert(wrapped.at("coverage").at(0).at("status") == "unknown");
    assert(wrapped.at("coverage").at(0).at("completed") == false);
    assert(wrapped.at("calls").at(0).at("record") == first);
    report["unwindCalls"] = nullptr;
    assert(unwind_call_query(report, Json::object()).at("status") == "unknown");

    assert(unwind_call_query(report, nullptr).at("reason") == "query-must-be-object");
    assert(unwind_call_query(report, Json{{"other", 1}}).at("reason") == "unsupported-selector");
    assert(unwind_call_query(report, Json{{"instruction", -1}}).at("reason") == "invalid-selector");
    assert(unwind_call_query(report, Json{{"caller", ""}}).at("reason") == "invalid-selector");
    report["factsSchema"] = "other";
    assert(unwind_call_query(report, Json::object()).at("status") == "unsupported");
}
