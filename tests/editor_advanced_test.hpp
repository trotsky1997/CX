// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../src/editor_protocol.hpp"
#include <stdexcept>
#include <iostream>
namespace cx::editor::test {
inline void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
inline Json range(const string& text, std::size_t begin, std::size_t end) {
    return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
}
struct Client {
    Session session;
    int id = 0;
    Json last;
    Client() {
        session.local_provider = true;
        session.root = fs::current_path();
        const Json capabilities = {{"workspace", {{"workspaceEdit", {{"documentChanges", true}}},
            {"inlayHint", {{"refreshSupport", true}}}, {"codeLens", {{"refreshSupport", true}}}}}};
        request("initialize", {{"rootUri", document_file_uri(session.root)}, {"capabilities", capabilities}});
    }
    Json send(const string& method, Json params, bool response = false) {
        Json message = {{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}};
        if (response) message["id"] = ++id;
        return last = lsp_message(session, message);
    }
    Json request(const string& method, Json params = Json::object()) {
        const auto output = send(method, std::move(params), true);
        for (const auto& row : output) if (row.contains("id") && row["id"] == id) {
            if (row.contains("error")) throw std::runtime_error(row["error"].dump());
            return row.at("result");
        }
        throw std::runtime_error("RPC did not return the requested result");
    }
    Json error(const string& method, Json params) {
        const auto output = send(method, std::move(params), true);
        for (const auto& row : output) if (row.contains("id") && row["id"] == id && row.contains("error")) return row["error"];
        throw std::runtime_error("RPC should have failed");
    }
    string uri(const char* file) const { return document_file_uri(session.root / file); }
    void open(const string& uri, const string& text, int version = 1) {
        send("textDocument/didOpen", {{"textDocument", {{"uri", uri}, {"version", version}, {"languageId", "cpp"}, {"text", text}}}});
    }
    void change(const string& uri, const string& text, int version) {
        send("textDocument/didChange", {{"textDocument", {{"uri", uri}, {"version", version}}}, {"contentChanges", Json::array({{{"text", text}}})}});
    }
    Json bindings() const {
        Json result = Json::object();
        for (const auto& [uri, doc] : session.documents.items()) result[uri] = {{"text", doc.at("text")}, {"version", doc.at("version")}};
        return result;
    }
    Json import_facts(const Json& report) {
        return request("cx/updateCxcFacts", {{"snapshot", session.snapshot}, {"documents", bindings()}, {"report", report}, {"directory", u8(session.root)}});
    }
};
inline Json at(const string& uri, const string& text, std::size_t offset) {
    return {{"textDocument", {{"uri", uri}}}, {"position", offset_position(text, offset)}};
}
inline Json native(const char* spelling) {
    return {{"kind", "cx.native-type/1"}, {"provider", "typed-fixture"}, {"spelling", spelling}, {"origin", "explicit-test-observation"}};
}
inline Json typed(const string& uri, int version, Json symbols, Json types = Json::array()) {
    return {{"format", "cx-editor-facts/1"}, {"provider", "typed-fixture"}, {"language", "cpp"},
        {"documents", {{uri, {{"version", version}, {"symbols", symbols}, {"types", types}, {"diagnostics", Json::array()}, {"imports", Json::array()}}}}}};
}
inline Json conversion(const string& filename, int line, int first, int last) {
    const auto point = [&](int column) {
        return Json{{"file", filename}, {"line", line}, {"column", column}, {"columnUnit", "byte"}, {"system", false}};
    };
    return {{"schema", "cxc.diagnostic-facts.v1"}, {"kind", "diagnostic"}, {"ordinal", 1}, {"groupIndex", 1},
        {"severity", "error"}, {"location", point(first)}, {"start", point(first)}, {"end", point(last)}, {"endInclusive", true},
        {"facts", Json::array({{{"kind", "conversion"}, {"actualType", "const char*"}, {"expectedType", "int"}}})},
        {"instantiations", Json::array()}};
}
template<class Action> inline int run(Action action) {
    try { action(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
}

