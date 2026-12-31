// SPDX-License-Identifier: Apache-2.0
#include "manifest_toml_detail.hpp"
#include "project_model_work.hpp"

namespace cx {
namespace {
string location_text(const Json &at) {
    auto out = at.at("file").get<string>();
    if (at.contains("line"))
        out += ":" + at.at("line").dump() + ":" + at.at("column").dump();
    if (auto name = at.value("field", ""); !name.empty())
        out += ": " + name;
    return out;
}

string diagnostic_text(const string &reason, const Json &at, const Json &related) {
    auto out = location_text(at) + ": " + reason;
    for (auto &previous : related)
        out += "\n  previously declared at " + location_text(previous);
    return out;
}

} // namespace

ManifestProblem::ManifestProblem(const string &reason, Json location, Json related)
    : internal::Failure("toml", diagnostic_text(reason, location, related)),
      diagnostic(std::move(location)) {
    diagnostic["code"] = code;
    diagnostic["message"] = reason;
    if (!related.empty())
        diagnostic["related"] = std::move(related);
}

namespace toml_detail {
using namespace toml_native;
namespace {
Json location(const string &file, SourcePoint point) {
    return {{"file", file}, {"line", point.line}, {"column", point.column}};
}
[[noreturn]] void parse_issue(const string &file, SourcePoint point, const string &reason) {
    throw ManifestProblem(reason, location(file, point));
}

const char *syntax_error(const ParseDiagnostic &error) {
    switch (error.lexical) {
    case LexError::invalid_utf8: return "invalid UTF-8";
    case LexError::lone_cr: return "expected LF after CR";
    case LexError::coordinate_overflow: return "TOML position out of range";
    case LexError::raw_control: return "invalid control character";
    case LexError::invalid_key: return "invalid TOML key";
    case LexError::unterminated_string: return "unterminated string";
    case LexError::newline_in_string: return "unexpected newline in string";
    case LexError::multiline_key: return "multiline string cannot be a key";
    case LexError::invalid_escape: return "invalid escape in string";
    case LexError::invalid_unicode_escape: return "invalid Unicode escape";
    case LexError::quote_run: return "too many consecutive quotes";
    case LexError::none: break;
    }
    switch (error.code) {
    case ParseError::expected_key: return "expected a TOML key";
    case ParseError::expected_equal: return "expected '=' after key";
    case ParseError::expected_value: return "expected a TOML value";
    case ParseError::expected_comma_or_close: return "expected comma or closing delimiter";
    case ParseError::inline_newline: return "unexpected newline in inline table";
    case ParseError::duplicate_key: return "duplicate TOML key";
    case ParseError::table_conflict: return "conflicting TOML table declaration";
    case ParseError::invalid_scalar: return "invalid TOML scalar";
    case ParseError::unsupported_scalar: return "unsupported TOML scalar";
    case ParseError::resource_limit: return "TOML resource limit exceeded";
    case ParseError::expected_line_end: return "expected end of line";
    case ParseError::expected_header_close: return "expected closing bracket in table header";
    default: return "invalid TOML syntax";
    }
}
} // namespace

void read_tree(const string &text, const string &origin, Tree &tree) {
    if (text.size() > project_manifest_bytes)
        fail("toml", origin + ": manifest exceeds 32 MiB");
    ParseDiagnostic error;
    ParseLimits limits;
    limits.max_nodes = project_manifest_nodes;
    if (parse_document(bytes(text), tree, error, limits))
        return;
    if (error.node_limit) {
        // The bounded builder stopped before conversion could charge the
        // accepted prefix. Preserve the per-command exhaustion counter.
        if (project_model_work)
            project_model_work->manifestNodes = project_manifest_nodes;
        fail("project-budget", "manifest TOML node budget exceeded (262144)");
    }
    auto related = Json::array();
    if (error.has_related)
        related.push_back(location(origin, error.related));
    throw ManifestProblem(syntax_error(error), location(origin, error.point), std::move(related));
}

Json to_json(const Tree &tree, NodeId id, const string &origin, unsigned depth) {
    project_model_count(&ProjectModelWork::manifestNodes, 1, project_manifest_nodes,
                        "manifest TOML node budget exceeded (262144)");
    const auto &node = tree.node(id);
    const auto point = node.span.begin;
    if (depth > 96)
        parse_issue(origin, point, "nested too deeply");
    switch (node.kind) {
    case NodeKind::table: {
        auto result = Json::object();
        for (auto i = node.first_child; i != no_node; i = tree.entry(i).next) {
            const auto &entry = tree.entry(i);
            if (entry.key.find('\0') != string::npos)
                parse_issue(origin, entry.key_span.begin, "NUL in key");
            result[entry.key] = to_json(tree, entry.value, origin, depth + 1);
        }
        return result;
    }
    case NodeKind::array: {
        auto result = Json::array();
        for (auto i = node.first_child; i != no_node; i = tree.entry(i).next)
            result.push_back(to_json(tree, tree.entry(i).value, origin, depth + 1));
        return result;
    }
    case NodeKind::string:
        if (node.text.find('\0') != string::npos)
            parse_issue(origin, point, "embedded NUL in string");
        return node.text;
    case NodeKind::integer: return node.scalar.integer;
    case NodeKind::floating:
        if (!node.scalar.floatingFinite)
            parse_issue(origin, point, "configuration values must be finite");
        return node.scalar.floating;
    case NodeKind::boolean: return node.scalar.boolean;
    default: parse_issue(origin, point, "use a quoted ISO string for a date or time");
    }
}

Json read_values(const string &text, const string &origin, Tree &tree) {
    ProjectModelScope scope;
    read_tree(text, origin, tree);
    return to_json(tree, 0, origin);
}
} // namespace toml_detail

Json parse_toml(const string &text, const string &origin) {
    toml_native::Tree tree;
    return toml_detail::read_values(text, origin, tree);
}
} // namespace cx
