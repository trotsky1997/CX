// SPDX-License-Identifier: Apache-2.0
#include "editor_native_constraint_query.hpp"

#include <cassert>

using namespace cx::editor;
    using cx::Json;

int main() {
    Session session;
    session.snapshot = 7;

    Json records = Json::array({
        Json{{"snapshot", 7}, {"reportUnit", "unit-a"}, {"typeId", "T"},
             {"kind", "constraint"}, {"value", Json{{"owner", "module"}, {"name", "M"}}}},
        Json{{"snapshot", 7}, {"reportUnit", "unit-b"}, {"typeId", "T"},
             {"kind", "constraint"}, {"value", Json{{"owner", "call"}, {"name", "f"}}}},
        Json{{"snapshot", 7}, {"reportUnit", "unit-a"}, {"typeId", "T"},
             {"kind", "moduleContext"}, {"value", Json{{"name", "M"}}}},
        Json{{"snapshot", 7}, {"reportUnit", "unit-a"}, {"typeId", "T"},
             {"kind", "callContext"}, {"value", Json{{"name", "f"}}}}
    });
    Json params{{"reportUnit", "unit-a"}, {"typeId", "T"}, {"snapshot", 7},
                {"nativeFacts", Json{{"snapshot", 7}, {"records", records}}}};
    const Json answer = native_constraint_query(session, params);
    assert(answer["status"] == "ok");
    assert(answer["constraints"].size() == 1);
    assert(answer["moduleContext"]["name"] == "M");
    assert(answer["callContext"]["name"] == "f");

    // A query names exactly one report unit, even when another report shares
    // the same type id and supplies a different constraint.
    params["reportUnit"] = "unit-b";
    const Json second = native_constraint_query(session, params);
    assert(second["status"] == "ok");
    assert(second["constraints"].size() == 1);
    assert(second["constraints"][0]["name"] == "f");
    assert(second["moduleContext"].is_null());

    // A fact bundle from an earlier snapshot cannot be used with the current
    // session snapshot.
    session.snapshot = 8;
    const Json stale = native_constraint_query(session, params);
    assert(stale["status"] == "stale");
    return 0;
}
