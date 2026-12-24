// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "cxfmt.hpp"
#include "cxfmt_range_edits.hpp"
#include "cxlint.hpp"
#include "editor_lint.hpp"
#include <algorithm>
#include <optional>

namespace cx::editor {
namespace {
std::optional<fmt::Language> language(const Json& document) {
    const auto id = document.value("languageId", string{});
    if (id == "c") return fmt::Language::c;
    if (id == "cpp" || id == "c++") return fmt::Language::cpp;
    if (id == "cpp2") return fmt::Language::cpp2;
    if (id == "toml") return fmt::Language::toml;
    if (id == "json") return fmt::Language::json;
    if (id == "markdown") return fmt::Language::markdown;
    if (id == "capnp") return fmt::Language::capnp;
    return fmt::language_for_path(document.value("uri", string{}));
}
Json byte_range(const string& text, std::size_t begin, std::size_t end) {
    if (begin > end || end > text.size()) throw RpcFault(-32603, "Editor tool returned an out-of-document byte range");
    return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
}
string selection(const Json& configuration) {
    return editor_lint_selection(configuration);
}
bool lint_enabled(const Json& configuration) {
    return editor_lint_enabled(configuration);
}
Json lint_diagnostic(const string& text, const lint::Finding& finding) {
    return editor_lint_diagnostic(text,finding);
}
Json formatting(const Json& document, const Json& params, bool ranged) {
    const auto selected = language(document);
    if (!selected) throw RpcFault(-32602, "CXFMT does not support this document language");
    const auto& text = document["text"].get_ref<const string&>();
    fmt::Style style;
    if (params.contains("options")) {
        if (!params["options"].is_object()) throw RpcFault(-32602, "Formatting options must be an object");
        const auto& options = params["options"];
        if (options.contains("tabSize")) {
            if (!options["tabSize"].is_number_integer() || options["tabSize"] < 1 || options["tabSize"] > 16)
                throw RpcFault(-32602, "CXFMT tabSize must be between 1 and 16");
            style.indent_width = options["tabSize"].get<unsigned>();
            style.continuation_indent = style.indent_width;
        }
        if (options.contains("insertSpaces")) {
            if (!options["insertSpaces"].is_boolean()) throw RpcFault(-32602, "insertSpaces must be boolean");
            style.use_tabs = !options["insertSpaces"].get<bool>();
        }
    }
    std::optional<fmt::ByteRange> requested;
    if (ranged) {
        if (!params.contains("range") || !params["range"].is_object() || !params["range"].contains("start") || !params["range"].contains("end"))
            throw RpcFault(-32602, "Range formatting requires a range");
        requested = fmt::ByteRange{position_offset(text, params["range"]["start"]), position_offset(text, params["range"]["end"])};
        if (requested->begin > requested->end) throw RpcFault(-32602, "Formatting range is reversed");
    }
    const auto result = requested
        ? fmt::format_range_edits(text,*selected,style,{
            fmt::Position{params["range"]["start"]["line"].get<std::size_t>()+1,params["range"]["start"]["character"].get<std::size_t>()+1},
            fmt::Position{params["range"]["end"]["line"].get<std::size_t>()+1,params["range"]["end"]["character"].get<std::size_t>()+1}})
        : fmt::format(text,*selected,style);
    if (!result.ok) {
        Json errors = Json::array();
        for (const auto& diagnostic : result.diagnostics)
            errors.push_back({{"code", diagnostic.code}, {"message", diagnostic.message},
                {"range", byte_range(text, diagnostic.range.begin, diagnostic.range.end)}});
        throw RpcFault(-32803, "CXFMT could not format this document", {{"diagnostics", errors}});
    }
    Json edits = Json::array();
    for (const auto& edit : result.edits) {
        // The core formatter may expand to complete lines. LSP range requests
        // return only its real edits contained by the exact requested span.
        if (requested && (edit.range.begin < requested->begin || edit.range.end > requested->end)) continue;
        edits.push_back({{"range", byte_range(text, edit.range.begin, edit.range.end)}, {"newText", edit.replacement}});
    }
    return edits;
}
Json diagnostics(const Json& document, const Json& configuration) {
    Json result = Json::array();
    const auto selected = language(document);
    if (!selected) return result;
    const auto& text = document["text"].get_ref<const string&>();
    const auto formatted = fmt::format(text, *selected);
    for (const auto& diagnostic : formatted.diagnostics) {
        if (result.size() >= 2048) break;
        result.push_back({{"range", byte_range(text, diagnostic.range.begin, diagnostic.range.end)},
            {"severity", diagnostic.error ? 1 : 2}, {"source", "cxfmt"},
            {"code", diagnostic.code}, {"message", diagnostic.message}});
    }
    if ((*selected == fmt::Language::c || *selected == fmt::Language::cpp || *selected == fmt::Language::cpp2) && lint_enabled(configuration))
        for (const auto& finding : lint::analyze(text, selection(configuration))) {
            if (result.size() >= 2048) break;
            result.push_back(lint_diagnostic(text, finding));
        }
    return result;
}
Json code_actions(const Json& document, const Json& params) {
    Json actions = Json::array();
    const auto selected = language(document);
    if (!selected || (*selected != fmt::Language::c && *selected != fmt::Language::cpp && *selected != fmt::Language::cpp2)) return actions;
    if (params.contains("context") && params["context"].is_object() && params["context"].contains("only")) {
        const auto& only = params["context"]["only"];
        if (!only.is_array()) throw RpcFault(-32602, "Code action context.only must be an array");
        bool quickfix = only.empty();
        for (const auto& kind : only) if (kind == "quickfix") quickfix = true;
        if (!quickfix) return actions;
    }
    const auto& text = document["text"].get_ref<const string&>();
    std::size_t begin = 0, end = text.size();
    if (params.contains("range")) {
        const auto& range = params["range"];
        if (!range.is_object() || !range.contains("start") || !range.contains("end")) throw RpcFault(-32602, "Invalid code action range");
        begin = position_offset(text, range["start"]); end = position_offset(text, range["end"]);
        if (begin > end) throw RpcFault(-32602, "Code action range is reversed");
    }
    const auto settings = document.value("editorConfiguration", Json::object());
    if (!lint_enabled(settings)) return actions;
    for (const auto& finding : lint::analyze(text, selection(settings), true)) {
        if (!finding.edit || finding.offset > end || finding.length > text.size() - std::min(finding.offset, text.size()) ||
            finding.offset + finding.length < begin) continue;
        if (actions.size() >= 128) break;
        const auto& edit = *finding.edit;
        if (edit.offset > text.size() || edit.length > text.size() - edit.offset)
            throw RpcFault(-32603, "CX lint returned an out-of-document fix");
        const Json edits = Json::array({{{"range", byte_range(text, edit.offset, edit.offset + edit.length)}, {"newText", edit.replacement}}});
        const Json change{{"textDocument", {{"uri", document["uri"]}, {"version", document["version"]}}}, {"edits", edits}};
        actions.push_back({{"title", "Fix " + finding.rule}, {"kind", "quickfix"},
            {"diagnostics", Json::array({lint_diagnostic(text, finding)})},
            {"edit", {{"documentChanges", Json::array({change})}}},
            {"data", {{"provider", "cxlint"}, {"version", document["version"]}}}});
    }
    return actions;
}
}
LspTools native_tools() {
    return {formatting, code_actions, diagnostics};
}
} // namespace cx::editor
