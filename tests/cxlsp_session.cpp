// SPDX-License-Identifier: Apache-2.0
// Link normal CX objects without src/main.cpp. Pass tests/fixtures/cxlsp.
// These cases operate on sessions and string streams; they launch no tool.
#include "editor_protocol.hpp"
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::editor;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Client {
    Session session;
    int next = 1;
    explicit Client(const Path& root, bool tools = false) {
        session.root = root;
        session.local_provider = true;
        session.configuration["cxlsp"] = {{"target", "desktop"}, {"profile", "debug"}};
        if (tools) session.local_tools = native_tools();
    }
    Json send(const string& method, Json params, Json id = nullptr) {
        Json message{{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}};
        if (!id.is_null()) message["id"] = std::move(id);
        return lsp_message(session, message);
    }
    Json request(const string& method, Json params = Json::object()) {
        const auto id = next++;
        const auto output = send(method, std::move(params), id);
        for (const auto& response : output)
            if (response.contains("id") && response["id"] == id) {
                if (response.contains("error")) throw std::runtime_error(response["error"].dump());
                return response["result"];
            }
        throw std::runtime_error("request has no response");
    }
    Json initialize() {
        return request("initialize", {{"rootUri", document_file_uri(session.root)},
            {"workspaceFolders", Json::array({{{"uri", document_file_uri(session.root)}, {"name", "fixture"}}})},
            {"capabilities", {{"textDocument", {{"documentSymbol", {{"hierarchicalDocumentSymbolSupport", true}}}}},
                {"workspace", {{"workspaceEdit", {{"documentChanges", true}}}}}}}});
    }
    Json open(const string& uri, const string& text, int version = 1, const string& language = "cpp") {
        return send("textDocument/didOpen", {{"textDocument", {{"uri", uri}, {"version", version}, {"languageId", language}, {"text", text}}}});
    }
};
Json at(const string& uri, const string& text, std::size_t offset) {
    return {{"textDocument", {{"uri", uri}}}, {"position", offset_position(text, offset)}};
}
Json published(const Json& output) {
    for (const auto& message : output)
        if (message.value("method", string{}) == "textDocument/publishDiagnostics") return message["params"];
    throw std::runtime_error("diagnostics were not published");
}
Json range(const string& text, std::size_t begin, std::size_t end) {
    return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
}
bool named(const Json& symbols, const string& name) {
    for (const auto& symbol : symbols) {
        if (symbol.value("name", string{}) == name) return true;
        if (symbol.contains("children") && named(symbol["children"], name)) return true;
    }
    return false;
}
const string program =
    "export module sample;\nimport std;\n"
    "int add(int left, int right) { return left + right; }\n"
    "int main() {\n  int value = 1;\n  { int value = 2; value = add(value, 3); }\n"
    "  return add(value, 4);\n}\n";

void local_requests(const Path& fixtures) {
    Client client(fixtures);
    const auto initialized = client.initialize();
    require(initialized["serverInfo"]["name"] == "CXLSP", "own server name");
    const auto& capabilities = initialized["capabilities"];
    require(capabilities["positionEncoding"] == "utf-16" && capabilities["textDocumentSync"]["change"] == 2, "incremental UTF-16 capability");
    require(capabilities.contains("signatureHelpProvider") && capabilities.contains("semanticTokensProvider"), "implemented local query capabilities");
    require(capabilities["renameProvider"]["prepareProvider"] == true && !capabilities.contains("documentFormattingProvider"), "typed rename is declared and explicit empty formatting tools stay empty");
    const auto uri = document_file_uri(fixtures / "demo/src/main.cpp");
    const auto pushed = published(client.open(uri, program));
    require(pushed["version"] == 1, "diagnostics carry document version");
    const auto symbols = client.request("textDocument/documentSymbol", {{"textDocument", {{"uri", uri}}}});
    require(named(symbols, "add") && named(symbols, "main") && !named(symbols, "saved_value"), "symbols use unsaved source");
    const auto workspace = client.request("workspace/symbol", {{"query", "add"}});
    require(named(workspace, "add"), "workspace query consumes current local facts");
    const auto local_use = program.find("value = add");
    const auto inner = program.find("int value = 2") + 4;
    const auto inner_definition = client.request("textDocument/definition", at(uri, program, local_use));
    require(inner_definition.size() == 1 && inner_definition[0]["range"]["start"] == offset_position(program, inner), "inner scope binding");
    const auto outer_use = program.find("return add(value") + string("return add(").size();
    const auto outer = program.find("int value = 1") + 4;
    const auto outer_definition = client.request("textDocument/definition", at(uri, program, outer_use));
    require(outer_definition.size() == 1 && outer_definition[0]["range"]["start"] == offset_position(program, outer), "outer scope survives shadowing");
    const auto hover = client.request("textDocument/hover", at(uri, program, outer_use));
    require(hover["contents"]["value"].get<string>().find("int value") != string::npos, "local hover has written declaration");
    const auto type = client.request("cx/type", {{"uri", uri}, {"position", offset_position(program, outer_use)}});
    require(type["found"] == true && type["cx"]["spelling"] == "int" && type["cx"]["computed"] == false && type["hasOfficialTypes"] == false, "written type facts do not claim inference");
    const auto signature = client.request("textDocument/signatureHelp", at(uri, program, program.find("value, 4") + 7));
    require(signature["activeParameter"] == 1 && signature["signatures"][0]["parameters"].size() == 2, "call consumes actual local function signature");
    const auto source = client.request("cx/sourceModel", {{"textDocument", {{"uri", uri}}}});
    require(source["compilerSemantics"] == false && source["imports"].size() == 2, "module/import provenance");
    const auto semantic = client.request("textDocument/semanticTokens/full", {{"textDocument", {{"uri", uri}}}});
    require(!semantic["data"].empty() && semantic["data"].size() % 5 == 0, "relative semantic tokens are emitted");
    const auto diagnostic = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", uri}}}});
    const auto unchanged = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", uri}}}, {"previousResultId", diagnostic["resultId"]}});
    require(unchanged["kind"] == "unchanged", "pull diagnostic result id");
}

void positions_and_changes(const Path& fixtures) {
    Client client(fixtures); client.initialize();
    const auto uri = document_file_uri(fixtures / "demo/src/unicode.cpp");
    const string original = "// \xF0\x9F\x98\x80\r\nint valuable = 1;\r\nval\r\n";
    client.open(uri, original);
    const auto invalid = client.send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", 2}}},
        {"contentChanges", Json::array({{{"range", {{"start", {{"line", 0}, {"character", 4}}}, {"end", {{"line", 0}, {"character", 5}}}}}, {"text", "X"}}})}}, 99);
    require(invalid[0]["error"]["code"] == -32602 && client.session.documents[uri]["version"] == 1, "surrogate split does not partially mutate a document");
    client.send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", 2}}},
        {"contentChanges", Json::array({{{"range", {{"start", {{"line", 0}, {"character", 3}}}, {"end", {{"line", 0}, {"character", 5}}}}}, {"text", "\xE4\xB8\xAD"}}})}});
    const auto changed = client.session.documents[uri]["text"].get<string>();
    require(changed.starts_with("// \xE4\xB8\xAD\r\n"), "UTF-16 incremental edit maps into UTF-8 bytes");
    const auto completion = client.request("textDocument/completion", at(uri, changed, changed.find("\r\nval\r\n") + 5));
    bool completed = false;
    for (const auto& item : completion["items"]) if (item["label"] == "valuable") completed = true;
    require(completed, "completion uses current prefix and declarations");
    const auto stale = client.send("textDocument/hover", {{"textDocument", {{"uri", uri}, {"version", 1}}}, {"position", {{"line", 1}, {"character", 5}}}}, 100);
    require(stale[0]["error"]["code"] == -32802, "stale query versions rejected");
    const string broken = "// \xF0\x9F\x98\x80\nint main() { /* unfinished";
    const auto notification = client.send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", 3}}},
        {"contentChanges", Json::array({{{"text", broken}}})}});
    const auto diagnostics = published(notification);
    require(diagnostics["version"] == 3 && diagnostics["diagnostics"][0]["code"] == "CXLSP0001", "local lexical error is versioned");
    require(diagnostics["diagnostics"][0]["range"]["start"] == offset_position(broken, broken.find("/*")), "error location comes from source bytes");
    const auto closed = published(client.send("textDocument/didClose", {{"textDocument", {{"uri", uri}}}}));
    require(closed["diagnostics"].empty() && !client.session.documents.contains(uri) && !client.session.local_documents.contains(uri), "close clears diagnostics and local state");
}

void project_contexts(const Path& fixtures) {
    Client client(fixtures); client.initialize();
    const auto uri = document_file_uri(fixtures / "demo/src/main.cpp");
    client.open(uri, program);
    const auto project = client.request("cx/projectContext");
    require(project["projects"].size() == 2 && project["compilerExecuted"] == false, "root and declared member contexts are loaded without a compiler");
    const auto context = client.request("cx/documentContext", {{"textDocument", {{"uri", uri}}}});
    require(context["contexts"].size() == 2, "multiple contexts retained");
    unsigned selected = 0;
    for (const auto& entry : context["contexts"]) if (entry["selected"] == true) ++selected;
    require(selected == 1, "profile selects matching compile metadata");
    const auto switched = client.request("cx/selectContext", {{"profile", "release"}});
    require(switched["selected"]["profile"] == "release", "selected profile changes actual session context");
    require(client.session.configuration["cxlsp"]["target"] == "desktop", "target survives profile change");
    const auto& member = project["projects"][1]["configuration"];
    require(member["project"]["metadata"]["name"] == "cxlsp-demo" && member["language"]["standard"] == "c++29", "actual package metadata and C++ standard");
    require(member["compileContexts"]["native"]["configuration"].contains("generators"), "declared generated files retained");
}

void provider_lifecycle(const Path& fixtures) {
    Client client(fixtures); client.initialize();
    const auto uri = document_file_uri(fixtures / "demo/src/main.cpp");
    client.open(uri, program);
    const auto begin = program.find("add");
    const auto name_range = range(program, begin, begin + 3);
    const Json symbol{{"name", "add"}, {"kind", 12}, {"range", name_range},
        {"hover", "CXC supplied type fact"}, {"definition", {{"uri", uri}, {"range", name_range}}}};
    const Json diagnostic{{"range", name_range}, {"severity", 1}, {"source", "cxc"},
        {"code", "CX2002"}, {"message", "provider reason"}};
    Json facts{{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"language", "cpp"}};
    facts["documents"][uri] = {{"version", 1}, {"symbols", Json::array({symbol})},
                               {"diagnostics", Json::array({diagnostic})}};
    client.request("cx/updateFacts", {{"facts", facts}, {"context", client.session.project_context["selected"]}});
    require(client.request("textDocument/hover", at(uri, program, begin))["contents"]["value"] == "CXC supplied type fact", "current native facts take priority");
    const auto report = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", uri}}}});
    require(report["items"][0]["code"] == "CX2002", "structured CXC reason survives diagnostic consumption");
    client.send("textDocument/didSave", {{"textDocument", {{"uri", uri}}}, {"text", program + " "}});
    require(client.request("cx/documentContext", {{"textDocument", {{"uri", uri}}}})["providerFactsCurrent"] == false,
        "save text cannot reuse facts merely because its version is unchanged");
    client.send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", 2}}},
        {"contentChanges", Json::array({{{"text", program + "\n"}}})}});
    const auto context = client.request("cx/documentContext", {{"textDocument", {{"uri", uri}}}});
    require(context["providerFactsCurrent"] == false, "old provider version cannot follow unsaved edits");
    const auto hover = client.request("textDocument/hover", at(uri, program, begin));
    require(hover["contents"]["value"].get<string>().find("CXLSP local") != string::npos, "local model replaces stale native result");
    const auto previous = client.session.project_context["selected"];
    client.request("cx/selectContext", {{"target", "other"}});
    const auto stale = client.send("cx/updateFacts", {{"facts", facts}, {"context", previous}}, 500);
    require(stale[0]["error"]["code"] == -32802, "facts are not rebound across selected contexts");
}

void opaque_tokens_and_ambiguity(const Path& fixtures) {
    Client client(fixtures); client.initialize();
    const auto uri = document_file_uri(fixtures / "demo/src/opaque.cpp");
    const string text = "// int invented;\nconst char* text = R\"tag(int hidden;)tag\";\nint overloaded(int x);\nint overloaded(double x);\nint main() { return overloaded(1); }\n";
    client.open(uri, text);
    const auto symbols = client.request("textDocument/documentSymbol", {{"textDocument", {{"uri", uri}}}});
    require(!named(symbols, "invented") && !named(symbols, "hidden"), "comments and raw strings are opaque");
    const auto definitions = client.request("textDocument/definition", at(uri, text, text.rfind("overloaded")));
    require(definitions.empty(), "local source model does not choose an overload");
    const auto completion = client.request("textDocument/completion", at(uri, text, text.size()));
    for (const auto& item : completion["items"]) require(item["label"] != "x", "prototype parameters do not leak into file scope");
}

void cpp2_locations(const Path& fixtures) {
    Client client(fixtures); client.initialize();
    const auto original = document_file_uri(fixtures / "demo/src/model.h2");
    const auto generated = document_file_uri(fixtures / "demo/generated/model.cpp");
    const string source = "answer: int = 1;\n";
    client.open(original, source, 1, "cpp2");
    const auto whole = range(source, 0, source.find('\n'));
    const auto token = range(source, 0, 6);
    Json facts{{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"language", "cpp2"},
        {"documents", {
            {original, {{"version", 1}, {"symbols", Json::array({{{"name", "answer"}, {"range", token},
                {"definition", {{"uri", generated}, {"range", token}}}}})}, {"diagnostics", Json::array()}}},
            {generated, {{"version", 1}, {"symbols", Json::array()}, {"diagnostics", Json::array({{{"range", token},
                {"source", "cxc"}, {"code", "CX2002"}, {"severity", 1}, {"message", "generated provider reason"}}})}}}}},
        {"sourceMaps", Json::array({{{"generatedUri", generated}, {"originalUri", original}, {"generatedRange", whole}, {"originalRange", whole}}})}};
    const auto type_range = range(source, 8, 11);
    facts["documents"][generated]["diagnostics"][0]["relatedInformation"] = Json::array({
        {{"location", {{"uri", generated}, {"range", type_range}}}, {"message", "declared type"}}
    });
    client.request("cx/updateFacts", {{"facts", facts}});
    const auto definition = client.request("textDocument/definition", at(original, source, 2));
    require(definition.size() == 1 && definition[0]["uri"] == original && definition[0]["range"] == token,
        "actual definition consumption maps generated coordinates to the original");
    const auto report = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", original}}}});
    bool mapped = false;
    for (const auto& diagnostic : report["items"])
        if (diagnostic["code"] == "CX2002") {
            mapped = true;
            require(diagnostic["range"] == token, "mapped diagnostic retains exact source span");
            const auto& related = diagnostic["relatedInformation"][0]["location"];
            require(related["uri"] == original && related["range"] == type_range,
                    "related information retains its own Cpp2 token span");
        }
    require(mapped, "generated diagnostic reaches original document");
    client.send("textDocument/didChange", {{"textDocument", {{"uri", original}, {"version", 2}}},
        {"contentChanges", Json::array({{{"text", "answer: int = 2;\n"}}})}});
    const auto after = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", original}}}});
    for (const auto& diagnostic : after["items"]) require(diagnostic["code"] != "CX2002", "stale generated reason is not reprojected after an original edit");
}

void tools_and_versions(const Path& fixtures) {
    Client client(fixtures, true);
    const auto capabilities = client.initialize()["capabilities"];
    require(capabilities["documentFormattingProvider"] == true && capabilities["documentRangeFormattingProvider"] == true && capabilities["codeActionProvider"] == true, "native tools are actually installed");
    require(capabilities["documentOnTypeFormattingProvider"]["firstTriggerCharacter"] == ";", "native on-type formatter is advertised");
    const auto uri = document_file_uri(fixtures / "demo/src/tools.cpp");
    const string text = "// \xF0\x9F\x98\x80\r\nint value=1;  \r\n";
    const auto pushed = published(client.open(uri, text, 7));
    bool lint_found = false;
    for (const auto& diagnostic : pushed["diagnostics"])
        if (diagnostic["code"] == "cx.style.trailing-whitespace") {
            lint_found = true;
            require(diagnostic["range"] == range(text, text.find("  \r\n"), text.find("  \r\n") + 2), "lint byte range converts through UTF-16 API");
        }
    require(lint_found, "native lint diagnostics consume unsaved text");
    const auto edits = client.request("textDocument/formatting", {{"textDocument", {{"uri", uri}, {"version", 7}}},
        {"options", {{"tabSize", 2}, {"insertSpaces", true}}}});
    require(!edits.empty(), "native formatter returns real source edits");
    const auto requested = range(text, text.find("int value"), text.size());
    const auto ranged = client.request("textDocument/rangeFormatting", {{"textDocument", {{"uri", uri}}}, {"range", requested},
        {"options", {{"tabSize", 2}, {"insertSpaces", true}}}});
    for (const auto& edit : ranged)
        require(position_offset(text, edit["range"]["start"]) >= text.find("int value"), "range edits stay inside requested byte span");
    const auto actions = client.request("textDocument/codeAction", {{"textDocument", {{"uri", uri}, {"version", 7}}},
        {"range", requested}, {"context", {{"diagnostics", pushed["diagnostics"]}, {"only", Json::array({"quickfix"})}}}});
    require(!actions.empty(), "real lint fix reaches editor actions");
    require(actions[0]["edit"]["documentChanges"][0]["textDocument"]["version"] == 7, "fix is bound to current unsaved version");
    client.send("workspace/didChangeConfiguration", {{"settings", {{"cxlsp", {{"lint", false}}}}}});
    const auto disabled = client.request("textDocument/codeAction", {{"textDocument", {{"uri", uri}}}, {"range", requested}, {"context", {{"diagnostics", Json::array()}}}});
    require(disabled.empty(), "live configuration controls actual lint actions");
}

void resolve_code_lens_request(const Path& fixtures) {
    Client client(fixtures);
    Json init{{"rootUri", document_file_uri(fixtures)}};
    init["capabilities"]["experimental"]["cx"]["deferCodeLenses"] = true;
    const auto capabilities = client.request("initialize", init)["capabilities"];
    require(capabilities["codeLensProvider"]["resolveProvider"] == true, "code lens resolve advertised");
    const auto uri = document_file_uri(fixtures / "demo/src/main.cpp");
    const string text = "int first = 1; int f() { return first; }\n";
    client.open(uri, text);
    const auto lenses = client.request("textDocument/codeLens", {{"textDocument", {{"uri", uri}}}});
    require(!lenses.empty() && !lenses[0].contains("command"), "deferred code lens");
    const auto resolved = client.request("codeLens/resolve", lenses[0]);
    require(resolved["command"]["command"] == "cxlsp.showReferences", "reference command resolved");
    client.send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", 2}}},
        {"contentChanges", Json::array({{{"text", text + "\n"}}})}});
    const auto stale = client.send("codeLens/resolve", lenses[0], 72);
    require(stale[0]["error"]["code"] == -32802, "edits invalidate code lenses");
}

void resolve_inlay(const Path& fixtures) {
    Client client(fixtures);
    Json init{{"rootUri", document_file_uri(fixtures)}};
    init["capabilities"]["textDocument"]["inlayHint"]["resolveSupport"]["properties"] = Json::array({"tooltip"});
    const auto capabilities = client.request("initialize", init)["capabilities"];
    require(capabilities["inlayHintProvider"]["resolveProvider"] == true, "inlay resolve advertised");
    const auto uri = document_file_uri(fixtures / "demo/src/main.cpp");
    const string text = "auto count = 3;\n";
    client.open(uri, text);
    client.session.provider_facts["snapshot"] = client.session.snapshot;
    client.session.provider_facts["documents"][uri] = {
        {"version", 1}, {"sourceText", text},
        {"autoTypes", Json::array({{{"range", range(text, 0, 4)}, {"type", "int"}}})}
    };
    const auto hints = client.request("textDocument/inlayHint", {
        {"textDocument", {{"uri", uri}}}, {"range", range(text, 0, text.size())}
    });
    require(hints.size() == 1 && !hints[0].contains("tooltip"), "deferred type hint");
    const auto resolved = client.request("inlayHint/resolve", hints[0]);
    require(resolved["tooltip"] == "Deduced type: int", "resolved type tooltip");
    client.send("textDocument/didClose", {{"textDocument", {{"uri", uri}}}});
    const auto stale = client.send("inlayHint/resolve", hints[0], 73);
    require(stale[0]["error"]["code"] == -32801, "closed document invalidates hint");
}

void on_type_formatting(const Path& fixtures) {
    Client client(fixtures, true);
    client.initialize();
    const auto uri = document_file_uri(fixtures / "demo/src/typed.cpp");
    const string text = "// \xF0\x9F\x98\x80\r\nint count=1;\r\nint next=2;\r\n";
    client.open(uri, text, 1);
    const auto end = text.find(';') + 1;
    Json request{{"textDocument", {{"uri", uri}, {"version", 1}}},
                 {"position", offset_position(text, end)}, {"ch", ";"},
                 {"options", {{"tabSize", 2}, {"insertSpaces", true}}}};
    const auto edits = client.request("textDocument/onTypeFormatting", request);
    require(!edits.empty(), "a typed semicolon formats its own statement");
    for (const auto& edit : edits) {
        require(position_offset(text, edit.at("range").at("start")) >= text.find("int count"),
                "on-type edits preserve prior lines");
        require(position_offset(text, edit.at("range").at("end")) <= end,
                "on-type edits preserve the next statement");
    }
    request["ch"] = "}";
    require(client.request("textDocument/onTypeFormatting", request).empty(), "mismatched trigger has no edits");
}

void wire_and_lifecycle(const Path& fixtures) {
    Session session; session.root = fixtures; session.local_provider = true;
    std::stringstream incoming, outgoing;
    write_message(incoming, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", {{"rootUri", document_file_uri(fixtures)}, {"capabilities", Json::object()}}}});
    write_message(incoming, {{"jsonrpc", "2.0"}, {"method", "$/cancelRequest"}, {"params", {{"id", "later"}}}});
    write_message(incoming, {{"jsonrpc", "2.0"}, {"id", "later"}, {"method", "cx/projectContext"}, {"params", Json::object()}});
    write_message(incoming, {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "shutdown"}, {"params", nullptr}});
    write_message(incoming, {{"jsonrpc", "2.0"}, {"method", "exit"}});
    require(serve_session(session, incoming, outgoing) == 0, "stdio-style session exits cleanly");
    const auto initialized = read_message(outgoing);
    const auto cancelled = read_message(outgoing);
    const auto shutdown = read_message(outgoing);
    require(initialized && (*initialized)["result"]["serverInfo"]["name"] == "CXLSP", "framed initialize response");
    require(cancelled && (*cancelled)["error"]["code"] == -32800 && (*cancelled)["id"] == "later", "queued cancellation retains request identity");
    require(shutdown && (*shutdown)["id"] == 2 && !read_message(outgoing), "protocol output has only complete frames");
}
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: cxlsp-session-unit FIXTURE_DIRECTORY\n"; return 2; }
    const auto fixtures = cx::fs::absolute(cx::path(argv[1])).lexically_normal();
    int failures = 0;
    auto test = [&](const char* name, const std::function<void(const cx::Path&)>& action) {
        try { action(fixtures); }
        catch (const std::exception& error) { ++failures; std::cerr << name << ": " << error.what() << '\n'; }
    };
    test("local requests", local_requests);
    test("positions and changes", positions_and_changes);
    test("project contexts", project_contexts);
    test("provider lifecycle", provider_lifecycle);
    test("opaque tokens and ambiguity", opaque_tokens_and_ambiguity);
    test("Cpp2 locations", cpp2_locations);
    test("native tools and versions", tools_and_versions);
    test("on-type formatting", on_type_formatting);
    test("inlay resolution", resolve_inlay);
    test("code lens resolution", resolve_code_lens_request);
    test("wire and lifecycle", wire_and_lifecycle);
    return failures ? 1 : 0;
}
