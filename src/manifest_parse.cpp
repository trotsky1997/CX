// SPDX-License-Identifier: Apache-2.0
#include "manifest_toml_detail.hpp"
#include "project_model_work.hpp"
#include <cmath>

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

namespace {
[[noreturn]] void parse_issue(const string &file, const toml::source_position &pos,
                              const string &message) {
    throw ManifestProblem(message, {{"file", file}, {"line", pos.line}, {"column", pos.column}});
}

}
namespace toml_detail {
Json to_json(const toml::node &n, const string &origin, unsigned depth) {
    project_model_count(&ProjectModelWork::manifestNodes,1,project_manifest_nodes,
        "manifest TOML node budget exceeded (262144)");
    if (depth > 96)
        parse_issue(origin, n.source().begin, "nested too deeply");
    if (auto table = n.as_table()) {
        Json obj = Json::object();
        for (auto &&[key, value] : *table) {
            auto name = string(key.str());
            if (name.contains('\0'))
                parse_issue(origin, key.source().begin, "NUL in key");
            obj[name] = to_json(value, origin, depth + 1);
        }
        return obj;
    }
    if (auto array = n.as_array()) {
        Json out = Json::array();
        for (auto &&value : *array)
            out.push_back(to_json(value, origin, depth + 1));
        return out;
    }
    if (auto s = n.as_string()) {
        if (s->get().contains('\0'))
            parse_issue(origin, n.source().begin, "embedded NUL in string");
        return s->get();
    }
    if (auto number = n.as_integer())
        return number->get();
    if (auto number = n.as_floating_point()) {
        if (!std::isfinite(number->get()))
            parse_issue(origin, n.source().begin, "configuration values must be finite");
        return number->get();
    }
    if (auto flag = n.as_boolean())
        return flag->get();
    parse_issue(origin, n.source().begin, "use a quoted ISO string for a date or time");
}

}

Json parse_toml(const string &text, const string &origin) {
    ProjectModelScope scope;
    if (text.size() > project_manifest_bytes)
        fail("toml", origin + ": manifest exceeds 32 MiB");
    try {
        return toml_detail::to_json(toml::parse(text, origin), origin);
    } catch (const toml::parse_error &e) {
        parse_issue(origin, e.source().begin, string(e.description()));
    }
}

} // namespace cx
