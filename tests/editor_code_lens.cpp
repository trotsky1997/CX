// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include "editor_code_lens.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("hints.cpp");
    const string text = "int first = 1; int second = 2; int f() { return first + first + second; }\n";
    client.open(uri, text, 3);
    const auto first = text.find("first");
    const auto lenses = client.request("textDocument/codeLens", {{"textDocument", {{"uri", uri}}}});
    bool matched = false;
    for (const auto& item : lenses) if (item["range"] == range(text, first, first+5)) {
        matched = true;
        require(item["command"]["title"] == "2 local references", "reference lens counts only this bound declaration");
        require(item["command"]["command"] == "cxlsp.showReferences" && item["command"]["arguments"][2].size() == 2, "lens is connected to the real client reference command");
    }
    require(matched, "local declaration has an actual code lens");
    const Json bounds = {{"textDocument", {{"uri", uri}}}, {"range", range(text, 0, text.size())}};
    require(client.request("textDocument/inlayHint", bounds).empty(), "written type syntax does not become computed type hints");
    const Json types = Json::array({{{"range", range(text, first, first+5)}, {"computed", native("int")}, {"cx", {{"provider", "typed-fixture"}, {"spelling", "int"}, {"computed", true}}}}});
    client.import_facts(typed(uri, 3, Json::array(), types));
    bool refreshed = false;
    for (const auto& message : client.last) if (message.value("method", string{}) == "workspace/inlayHint/refresh") refreshed = true;
    require(refreshed, "new facts refresh a client that advertises refresh support");
    const auto hints = client.request("textDocument/inlayHint", bounds);
    require(hints.size() == 1 && hints[0]["position"] == offset_position(text, first+5), "typed inlay uses actual provider byte-derived position");
    require(hints[0]["label"] == ": int" && hints[0]["data"]["version"] == 3, "typed inlay carries current version and explicit spelling");
    const auto own = client.request("cx/type", {{"uri", uri}, {"position", offset_position(text, first+1)}});
    require(own["hasNativeTypes"] == true && own["hasOfficialTypes"] == false, "native C++ types do not pretend to be Python TSP types");

    Session session;
    const auto key = document_uri_key(uri);
    const auto where = range(text, first, first+5);
    const auto use = range(text, text.find("first", first+5), text.find("first", first+5)+5);
    session.snapshot = 7;
    session.documents[key] = {{"uri", key}, {"text", text}, {"version", 3}};
    session.local_documents[key] = {{"version", 3}, {"declarations", Json::array({{{"selectionRange", where}}})},
        {"occurrences", Json::array({{{"symbol", 0}, {"range", where}}, {{"symbol", 0}, {"range", use}}})}};
    const Json params = {{"textDocument", {{"uri", key}}}};
    auto rejects = [&](const Json& value, int code) {
        try { (void)resolve_code_lens(session, value); }
        catch (const RpcFault& fault) { return fault.code == code; }
        return false;
    };
    const auto eager = code_lenses(session, params);
    require(eager.size() == 1 && eager[0].contains("command"), "default lenses are eager");
    session.client_capabilities = {{"experimental", {{"cx", {{"deferCodeLenses", "true"}}}}}};
    require(code_lenses(session, params)[0].contains("command"), "opt-in must be boolean true");
    session.client_capabilities["experimental"]["cx"]["deferCodeLenses"] = true;
    auto pending = code_lenses(session, params)[0];
    require(!pending.contains("command") && pending["data"]["uri"] == key && pending["data"]["snapshot"] == 7 &&
        pending["data"]["version"] == 3 && pending["data"]["range"] == where, "deferred lens carries issuer state");
    auto resolved = resolve_code_lens(session, pending);
    require(resolved == eager[0], "resolution returns the current eager command");
    auto forged = pending;
    forged["data"]["provider"] = "forged";
    require(rejects(forged, -32602), "forged provider rejected");
    forged = pending;
    forged["range"] = use;
    require(rejects(forged, -32602), "forged range rejected");
    forged = pending;
    forged["command"] = {{"command", "forged"}};
    require(rejects(forged, -32602), "injected command rejected");
    require(rejects(Json{}, -32602) && rejects(Json::object(), -32602), "malformed lenses rejected");
    session.documents[key]["version"] = 4;
    require(rejects(pending, -32802), "stale version rejected");
    session.documents[key]["version"] = 3;
    ++session.snapshot;
    require(rejects(pending, -32802), "stale snapshot rejected");
    --session.snapshot;
    session.documents.erase(key);
    require(rejects(pending, -32602), "closed document rejected");
    session.documents[key] = {{"uri", key}, {"text", text}, {"version", 3}};
    session.local_documents[key]["occurrences"] = Json::array();
    pending = code_lenses(session, params)[0];
    resolved = resolve_code_lens(session, pending);
    require(resolved["command"]["title"] == "0 local references" && resolved["command"]["arguments"][2].empty(), "zero references resolve");

    session.provider_facts = {{"snapshot", 7}, {"documents", {{key, {{"version", 3}, {"symbols", Json::array({
        {{"selectionRange", where}, {"identity", {{"provider", "native-fixture"}}},
         {"references", Json::array({{{"uri", key}, {"range", use}}})}}})}}}}}};
    pending = code_lenses(session, params)[0];
    require(pending["data"]["provider"] == "native-fixture", "current native facts take precedence");
    resolved = resolve_code_lens(session, pending);
    require(resolved["command"]["arguments"][2].size() == 1 && resolved["command"]["title"] == "1 references", "native reference is mapped");
    session.provider_facts["snapshot"] = 6;
    require(rejects(pending, -32602), "obsolete native issuer rejected");
    pending = code_lenses(session, params)[0];
    require(resolve_code_lens(session, pending)["command"]["title"] == "0 local references", "current local facts replace stale native facts");
}); }
