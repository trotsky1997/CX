// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_import_edits.hpp"
#include <cctype>
#include <set>
namespace cx::editor {
namespace {
bool module_name(const string& value) {
    bool first = true;
    if (value.empty() || value.size() > 4096) return false;
    for (const unsigned char c : value) {
        if (c == '.') { if (first) return false; first = true; continue; }
        if (!(c >= 128 || c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (!first && c >= '0' && c <= '9'))) return false;
        first = false;
    }
    return !first;
}
std::size_t trivia(const string& text, std::size_t position, bool& complete) {
    while (position < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[position]))) { ++position; continue; }
        if (text.compare(position, 2, "//") == 0) {
            const auto end = text.find('\n', position + 2); position = end == string::npos ? text.size() : end + 1; continue;
        }
        if (text.compare(position, 2, "/*") == 0) {
            const auto end = text.find("*/", position + 2);
            if (end == string::npos) { complete = false; return text.size(); }
            position = end + 2; continue;
        }
        break;
    }
    return position;
}
struct Prelude {
    std::set<string> headers, modules;
    std::size_t header_anchor = 0, module_anchor = 0;
    bool named_module = false, global_fragment = false, safe = true;
};
bool exact_header(const string& declaration, string& key) {
    auto body = trim(declaration);
    if (!body.starts_with('#')) return false;
    body = trim(body.substr(1));
    if (!body.starts_with("include") || body.size() < 8 || !std::isspace(static_cast<unsigned char>(body[7]))) return false;
    body = trim(body.substr(7));
    if (body.size() < 3 || (body.front() != '<' && body.front() != '"')) return false;
    const auto close = body.front() == '<' ? '>' : '"';
    const auto end = body.find(close, 1);
    if (end == string::npos || !trim(body.substr(end + 1)).empty()) return false;
    key = body.substr(0, end + 1); return true;
}
Prelude prelude(const string& text) {
    Prelude result;
    const auto bom = text.starts_with("\xef\xbb\xbf") ? std::size_t{3} : 0;
    result.header_anchor = result.module_anchor = bom;
    bool complete = true;
    auto position = trivia(text, bom, complete);
    for (std::size_t count = 0; position < text.size() && count < 512; ++count) {
        const auto newline = text.find('\n', position);
        const auto end = newline == string::npos ? text.size() : newline + 1;
        auto line = trim(text.substr(position, end - position));
        const auto comment = line.find("//"); if (comment != string::npos) line = trim(line.substr(0, comment));
        string header;
        if (exact_header(line, header)) {
            result.headers.insert(header);
            if (result.named_module) { result.safe = false; break; }
            result.header_anchor = result.module_anchor = end;
        } else if (line == "#pragma once" || line == "# pragma once") {
            if (result.named_module || result.global_fragment) { result.safe = false; break; }
            result.header_anchor = result.module_anchor = end;
        } else if (line == "module;") {
            if (result.named_module || result.global_fragment) { result.safe = false; break; }
            result.global_fragment = true; result.header_anchor = result.module_anchor = end;
        } else {
            auto declaration = line;
            if (declaration.starts_with("export ")) declaration = trim(declaration.substr(7));
            if (declaration.starts_with("module ") && declaration.ends_with(';')) {
                auto name = trim(declaration.substr(7, declaration.size() - 8));
                const auto partition = name.find(':');
                if (partition != string::npos) name.replace(partition, 1, ".");
                if (!module_name(name) || result.named_module || !result.modules.empty()) { result.safe = false; break; }
                result.named_module = true; result.module_anchor = end;
            } else if (declaration.starts_with("import ") && declaration.ends_with(';')) {
                const auto name = trim(declaration.substr(7, declaration.size() - 8));
                if (!module_name(name) || (result.global_fragment && !result.named_module)) { result.safe = false; break; }
                result.modules.insert(name); result.module_anchor = end;
            } else {
                if (line.starts_with('#') || line.starts_with("module") || line.starts_with("export module") || line.starts_with("import") || line.starts_with("export import")) result.safe = false;
                break;
            }
        }
        position = trivia(text, end, complete);
        if (!complete) break;
        if (count == 511 && position < text.size()) result.safe = false;
    }
    result.safe = result.safe && complete;
    return result;
}
}
CompletionImportEdits completion_import_edits(const string& source, const Json& origin, std::size_t main_begin, std::size_t main_end) {
    const auto unavailable = [](const string& reason) { return CompletionImportEdits{false, nullptr, {}, reason}; };
    if (main_begin > main_end || main_end > source.size()) return unavailable("invalid-main-range");
    if (origin.is_null()) return {true, nullptr, {}, "no-import-required"};
    if (!origin.is_object()) return unavailable("invalid-origin");
    for (const char* field : {"kind", "name", "header", "module", "style"})
        if (origin.contains(field) && !origin.at(field).is_string()) return unavailable("invalid-origin-field");
    if (origin.contains("required") && !origin.at("required").is_boolean()) return unavailable("invalid-origin-required-state");
    if (origin.contains("required") && origin.at("required") == false) return {true, nullptr, {}, "provider-declared-visible"};
    const auto kind = origin.value("kind", origin.contains("header") ? string("header") : origin.contains("module") ? string("module") : string{});
    auto name = origin.value("name", origin.value(kind == "header" ? "header" : "module", string{}));
    if (name.empty() || name.size() > 4096 || name.find('\0') != string::npos || name.find_first_of("\r\n") != string::npos) return unavailable("invalid-origin-name");
    auto style = origin.value("style", string("angle"));
    string directive, header;
    if (kind == "header") {
        if (name.size() > 2 && ((name.front() == '<' && name.back() == '>') || (name.front() == '"' && name.back() == '"'))) {
            style = name.front() == '<' ? "angle" : "quote"; name = name.substr(1, name.size() - 2);
        }
        if ((style != "angle" && style != "quote") || name.empty() || name.front() == '/' || name.find_first_of("<>\"\\:") != string::npos)
            return unavailable("unsupported-header-spelling");
        header = style == "angle" ? "<" + name + ">" : "\"" + name + "\"";
        directive = "#include " + header;
    } else if (kind == "module" && module_name(name)) directive = "import " + name + ";";
    else return unavailable("unsupported-origin-kind-or-module-name");
    const auto parsed = prelude(source);
    if ((kind == "header" && parsed.headers.contains(header)) || (kind == "module" && parsed.modules.contains(name)))
        return {true, nullptr, {}, "already-declared-in-preamble"};
    if (!parsed.safe) return unavailable("unsupported-or-conditional-preamble");
    if (kind == "header" && parsed.named_module && !parsed.global_fragment) return unavailable("named-module-has-no-global-fragment");
    const auto anchor = kind == "header" ? parsed.header_anchor : parsed.module_anchor;
    if (anchor > main_begin) return unavailable("import-insertion-would-overlap-completion");
    const auto eol = source.find("\r\n") == string::npos ? string("\n") : string("\r\n");
    auto inserted = directive + eol;
    if (anchor && source[anchor - 1] != '\n' && !(anchor == 3 && source.starts_with("\xef\xbb\xbf"))) inserted = eol + inserted;
    if (anchor == main_begin) return {true, nullptr, inserted, "composed-with-main-edit"};
    const auto position = offset_position(source, anchor);
    return {true, {{"range", {{"start", position}, {"end", position}}}, {"newText", inserted}}, {}, "additional-import-edit"};
}
}
