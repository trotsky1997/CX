#include "diagnostic.hpp"
#include <algorithm>
#include <fstream>
#include <tuple>

namespace cx {
namespace {
// The frontend emits identifiers and typed arguments, not formatted output.
// Pair them with SARIF by physical source, line and severity, in occurrence
// order. A GCC diagnostic's caret, byte location and highlighted *start*
// are different coordinates, especially after a tab or in UTF-8 source.
using Group = std::tuple<string, int, string>;
using Groups = std::map<Group, std::vector<size_t>>;

const Json &member(const Json &object, const char *key) {
    static const Json empty;
    return object.is_object() && object.contains(key) ? object.at(key) : empty;
}
string label(const Json &a, const char *key, size_t max = 384) {
    auto &v = member(a, key);
    if (!v.is_string())
        return {};
    auto &s = v.get_ref<const string &>();
    if (s.size() > max || s.find_first_of("\r\n") != string::npos || s.contains('\0'))
        return {};
    return s;
}

Json location(const Json &raw, const Path &cwd) {
    auto file = label(raw, "file", 4096);
    auto &line = member(raw, "line");
    auto &col = member(raw, "column");
    if (file.empty() || !line.is_number_integer() || line <= 0 || line > 0x7fffffff ||
        !col.is_number_integer() || col < 0 || col > 0x7fffffff ||
        label(raw, "columnUnit") != "byte")
        return nullptr;
    Json loc{{"source", u8((cwd / path(file)).lexically_normal())}, {"line", line},
             {"column", col}, {"columnUnit", "byte"}, {"provenance", "cxc"}};
    if (member(raw, "system").is_boolean())
        loc["system"] = raw.at("system");
    return loc;
}

string diagnostic_level(string level) {
    if (level == "fatal" || level == "fatal error")
        return "error";
    return level;
}

void group(Groups &groups, const Json &loc, string level, size_t i) {
    level = diagnostic_level(std::move(level));
    if (level != "error" && level != "warning" && level != "note")
        return;
    const auto &source = member(loc, "source");
    const auto &line = member(loc, "line");
    if (source.is_string() && !source.get_ref<const string&>().empty() &&
        line.is_number_integer() && line > 0 && line <= 0x7fffffff)
        groups[{source.get<string>(), line.get<int>(), level}].push_back(i);
}

Json read_facts(const Path &file) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file) || fs::file_size(file) > 8 * 1024 * 1024)
        return nullptr;
    std::ifstream stream(file, std::ios::binary);
    Json facts = Json::array();
    string line;
    while (std::getline(stream, line)) {
        if (line.size() > 256 * 1024 || facts.size() >= 4096)
            return nullptr;
        auto record = Json::parse(line, nullptr, false);
        if (!record.is_object() || label(record, "schema") != "cxc.diagnostic-facts.v1" ||
            label(record, "kind") != "diagnostic" || !member(record, "ordinal").is_number_integer() ||
            member(record, "ordinal") != facts.size() + 1)
            return nullptr;
        facts.push_back(std::move(record));
    }
    if (!stream.eof())
        return nullptr;
    return facts;
}

Json operation(const Json &frame, const Path &cwd) {
    Json op = {{"name", label(frame, "name")}, {"owner", label(frame, "owner")}};
    auto &parameters = member(frame, "parameterFacts");
    if (!parameters.is_array() || parameters.size() != 1)
        return op;
    const auto &p = parameters.front();
    op["binding"] = label(p, "binding", 12);
    op["parameterType"] = label(p, "referredType");
    const auto &deleted = member(p, "deletedCopy");
    if (label(deleted, "kind") == "deleted-copy") {
        auto declaration = location(member(deleted, "declaration"), cwd);
        if (declaration.is_object()) {
            declaration["signature"] = label(deleted, "signature");
            declaration["owner"] = label(deleted, "owner");
            op["deletedCopy"] = std::move(declaration);
        }
    }
    const auto &args = member(frame, "arguments");
    if (!args.is_array() || args.size() != 1)
        return op;
    const auto &arg = args.front();
    auto use = location(member(arg, "location"), cwd);
    auto name = label(arg, "name", 192);
    if (!name.empty() && use.is_object()) {
        use["name"] = name;
        if (member(arg, "const").is_boolean())
            use["const"] = arg.at("const");
        auto origin = location(member(arg, "declaration"), cwd);
        if (origin.is_object())
            use["declaration"] = std::move(origin);
        op["argument"] = std::move(use);
    }
    return op;
}

void attach(Json &row, const Json &raw, const Path &cwd, const Path &input) {
    // Project only reviewed fields. Facts may contain deep, compiler-specific
    // trees and paths. Never use them to open arbitrary files.
    row["frontendOrdinal"] = raw.at("ordinal");
    // The frontend reports a physical byte column; the existing row may
    // instead contain a display column or SARIF region start. Keep both.
    row["frontendLocation"] = location(member(raw, "location"), cwd);
    if (diagnostic_level(label(raw, "severity")) == "error") {
        for (auto &frame : member(raw, "instantiations")) {
            auto loc = location(member(frame, "location"), cwd);
            if (!loc.is_object() || loc.value("system", false) ||
                path(label(loc, "source", 4096)) != input || member(frame, "substitution") == true)
                continue;
            row["instantiation"] = std::move(loc);
            row["operation"] = operation(frame, cwd);
        }
    }
    for (auto &f : member(raw, "facts")) {
        auto kind = label(f, "kind");
        Json fact{{"kind", kind}};
        if (kind == "conversion") {
            auto expected = label(f, "expectedType");
            auto actual = label(f, "actualType");
            if (expected.empty() || actual.empty())
                continue;
            fact["actualType"] = actual;
            fact["expectedType"] = expected;
        } else if (kind == "constraint") {
            auto expr = label(f, "expression");
            if (expr.empty() || (member(f, "evaluatedTo") != false && member(f, "invalidRequirement") != true))
                continue;
            fact["expression"] = expr;
            if (member(f, "evaluatedTo") == false)
                fact["evaluatedTo"] = false;
            if (member(f, "invalidRequirement") == true)
                fact["invalidRequirement"] = true;
            for (const auto &c : member(f, "concepts")) {
                auto name = label(c, "name", 128);
                auto expression = label(c, "expression", 240);
                if (!name.empty() && !expression.empty() && fact["concepts"].size() < 6) {
                    Json wanted{{"name", name}, {"expression", expression}};
                    auto decl = location(member(c, "declaration"), cwd);
                    if (decl.is_object())
                        wanted["declaration"] = std::move(decl);
                    fact["concepts"].push_back(std::move(wanted));
                }
            }
            for (const auto &t : member(f, "templateTypes")) {
                auto type = label(t, "type", 160);
                if (!type.empty() && fact["types"].size() < 4)
                    fact["types"].push_back(type);
            }
        } else if (kind == "deleted-copy" || kind == "deleted-function") {
            auto decl = location(member(f, "declaration"), cwd);
            if (decl.is_object())
                fact["declaration"] = std::move(decl);
        } else {
            continue;
        }
        for (auto k : {"name", "owner", "signature"}) {
            auto value = label(f, k);
            if (!value.empty())
                fact[k] = value;
        }
        row["fact"] = std::move(fact);
        break;
    }
}
} // namespace

void join_diagnostic_facts(const Path &stream, const Path &cwd, const Path &input, Json &rows) {
    try {
        auto facts = read_facts(stream);
        if (!facts.is_array() || facts.empty())
            return;
        Groups primary, extra;
        for (size_t i = 0; i < rows.size(); ++i)
            group(primary, rows[i], label(rows[i], "severity"), i);
        for (size_t i = 0; i < facts.size(); ++i)
            group(extra, location(member(facts[i], "location"), cwd), label(facts[i], "severity"), i);
        Json result = rows;
        for (auto &[key, indexes] : primary) {
            auto other = extra.find(key);
            if (other == extra.end() || other->second.size() != indexes.size())
                continue;
            for (size_t i = 0; i < indexes.size(); ++i)
                attach(result[indexes[i]], facts[other->second[i]], cwd, input);
        }
        rows.swap(result);
    } catch (const std::exception &) {
        // An incomplete optional evidence stream must never hide the error.
    }
}
} // namespace cx
