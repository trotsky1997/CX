// SPDX-License-Identifier: Apache-2.0
#include "editor_native_context_role_fixture.hpp"
#include <iostream>

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    NativeContextRoleFixture fixture;
    Json events = Json::array();
    auto probe = [&](const char* phase, const Json& params) {
        const auto answer = native_context_query(fixture.session, params);
        Json event{{"phase", phase}, {"input", params}, {"answer", answer},
                   {"sessionSnapshot", fixture.session.snapshot},
                   {"openVersion", fixture.session.documents.at(fixture.uri).at("version")}};
        events.push_back(event);
        std::cout << event.dump() << '\n';
    };
    const auto params = fixture.params("declared");
    probe("bound", params);
    fixture.session.documents[fixture.uri]["text"] = fixture.text + " ";
    probe("text-changed", params);
    fixture.session.documents[fixture.uri]["text"] = fixture.text;
    fixture.session.documents[fixture.uri]["version"] = 4;
    auto changed = params;
    changed["textDocument"]["version"] = 4;
    probe("version-changed", changed);
    fixture.session.documents[fixture.uri]["version"] = 3;
    ++fixture.session.snapshot;
    probe("snapshot-changed", params);
    assert(events.size() == 4);
    const auto& bound = events[0]["answer"];
    assert(bound["status"] == "ok" && bound["contexts"].size() == 1 &&
           bound["contexts"][0]["typeRole"] == "declared" && bound["contexts"][0]["typeId"] == 2);
    for (int i : {1, 2, 3}) assert(events[i]["answer"]["contexts"].empty());
    assert(events[1]["answer"]["status"] == "unavailable" && events[1]["openVersion"] == 3);
    assert(events[2]["answer"]["status"] == "unavailable" && events[2]["openVersion"] == 4);
    assert(events[3]["answer"]["status"] == "stale" && events[3]["sessionSnapshot"] == 8);
}
