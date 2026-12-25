// SPDX-License-Identifier: Apache-2.0
#include "editor_native_context_role_fixture.hpp"

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    NativeContextRoleFixture fixture;
    auto legacy = native_context_query(fixture.session, fixture.params());
    assert(legacy["status"] == "ok" && legacy["contexts"].size() == 2);
    assert(legacy["contexts"][0]["typeId"] == 1 && !legacy["contexts"][0].contains("typeRole"));
    assert(legacy["contexts"][1]["typeId"].is_null());
    for (const auto [role, id] : {std::pair{"computed", 1}, std::pair{"declared", 2}, std::pair{"expected", 3}}) {
        auto params = fixture.params(role);
        auto answer = native_context_query(fixture.session, params);
        assert(answer["status"] == "ok" && answer["contexts"].size() == 1);
        const auto& context = answer["contexts"][0];
        assert(context["typeId"] == id && context["typeRole"] == role);
        assert(context["range"] == fixture.range && context["rangeMeaning"] == "compiler-identifier-byte-range");
        assert(context["callContext"]["reportUnit"] == "unit" && answer["satisfiability"] == "unavailable");
        params.erase("position");
        params["reportUnit"] = "unit";
        params["typeId"] = std::to_string(id);
        assert(native_context_query(fixture.session, params) == answer);
        params["typeId"] = "9";
        assert(native_context_query(fixture.session, params)["status"] == "unavailable");
    }
    bool refused = false;
    try { (void)native_context_query(fixture.session, fixture.params("unsupported")); }
    catch (const RpcFault& error) { refused = error.code == -32602; }
    assert(refused);
}
