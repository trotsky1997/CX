// SPDX-License-Identifier: Apache-2.0
#include "cps_pkgconfig_import.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace cx::cps {
namespace {
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
string trim(std::string_view text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return string(text);
}
class Importer {
    const PkgConfigImportOptions& limits_;
    Path source_;
    std::map<string,string> variables_, fields_, cache_;
    std::set<string> active_;
    std::size_t expanded_ = 0;
    std::unexpected<Error> error(const string& code, const string& message) const { return std::unexpected(Error{"cps-pkgconfig-" + code, message, source_}); }
    Result<string> variable(const string& name, std::size_t depth) {
        if (const auto found = cache_.find(name); found != cache_.end()) return found->second;
        const auto found = variables_.find(name);
        if (found == variables_.end()) return error("variable", "Undefined .pc variable: " + name);
        if (!active_.insert(name).second) return error("variable-cycle", "Recursive .pc variable: " + name);
        auto value = expand(found->second, depth + 1); active_.erase(name);
        if (!value) return std::unexpected(value.error());
        cache_[name] = *value; return value;
    }
    Result<string> expand(std::string_view text, std::size_t depth) {
        if (depth > limits_.max_depth) return error("limit", "Variable expansion depth exceeded");
        string result;
        for (std::size_t i = 0; i < text.size();) {
            if (text[i] != '$') { result.push_back(text[i++]); }
            else if (i+1 < text.size() && text[i+1] == '$') { result.push_back('$'); i += 2; }
            else {
                if (i+1 >= text.size() || text[i+1] != '{') return error("variable", "Only ${name} and $$ variable syntax is supported");
                const auto end = text.find('}', i+2);
                if (end == std::string_view::npos || end == i+2) return error("variable", "Invalid .pc variable reference");
                auto value = variable(string(text.substr(i+2, end-i-2)), depth);
                if (!value) return std::unexpected(value.error());
                if (value->size() > limits_.max_expanded_bytes - std::min(limits_.max_expanded_bytes, result.size())) return error("limit", "Expanded .pc value exceeds its byte bound");
                result += *value; i = end+1;
            }
            if (result.size() > limits_.max_expanded_bytes) return error("limit", "Expanded .pc value exceeds its byte bound");
        }
        if (result.size() > limits_.max_expanded_bytes - std::min(limits_.max_expanded_bytes, expanded_)) return error("limit", "Total .pc expansion byte bound exceeded");
        expanded_ += result.size(); return result;
    }
    Result<Strings> flags(std::string_view value) const {
        Strings result; string token; char quote = 0; bool present = false;
        const auto finish = [&] { if (present) { result.push_back(std::move(token)); token.clear(); present = false; } };
        for (std::size_t i=0; i<value.size(); ++i) {
            const char c = value[i];
            if (quote == '\'') { if (c == quote) quote = 0; else token.push_back(c); present = true; }
            else if (c == '\\') {
                if (i+1 == value.size()) return error("flags", "Trailing flag escape");
                const char next = value[i+1];
                if (quote == '"' && next != '"' && next != '\\' && next != '$' && next != '`') token.push_back(c);
                else { token.push_back(next); ++i; }
                present = true;
            } else if (quote) { if (c == quote) quote = 0; else token.push_back(c); present = true; }
            else if (c == '\'' || c == '"') { quote = c; present = true; }
            else if (space(c)) finish();
            else { token.push_back(c); present = true; }
            if (result.size() > limits_.max_flags) return error("limit", "Flag count exceeded");
        }
        if (quote) return error("flags", "Unterminated flag quote");
        finish(); if (result.size() > limits_.max_flags) return error("limit", "Flag count exceeded");
        for (const auto& token : result) if (token.empty()) return error("flags", "Empty compiler/linker flag token");
        return result;
    }
    Result<void> requirements(const string& text, Json& declarations, Strings& names) const {
        std::size_t at = 0;
        while (at < text.size()) {
            while (at < text.size() && (space(text[at]) || text[at] == ',')) ++at;
            if (at == text.size()) break;
            const auto begin = at;
            while (at < text.size() && !space(text[at]) && text[at] != ',' && string("<>=!").find(text[at]) == string::npos) ++at;
            const auto name = text.substr(begin, at-begin);
            auto reference = parse_component(name);
            if (name.empty() || !reference || reference->package != name || !reference->component.empty()) return error("requires", "Invalid public .pc requirement name");
            while (at < text.size() && space(text[at])) ++at;
            string expression;
            if (at < text.size() && string("<>=!").find(text[at]) != string::npos) {
                string op(1, text[at++]);
                if (at < text.size() && text[at] == '=') op.push_back(text[at++]);
                if (op == "=") op = "==";
                if (op != "==" && op != "!=" && op != "<" && op != ">" && op != "<=" && op != ">=") return error("requires", "Unsupported requirement comparator");
                while (at < text.size() && space(text[at])) ++at;
                const auto first = at; while (at < text.size() && !space(text[at]) && text[at] != ',') ++at;
                const auto version = text.substr(first, at-first);
                if (version.empty() || version.find_first_of("<>=!&|()") != string::npos) return error("requires", "Invalid public requirement version");
                expression = op + version;
            }
            if (!declarations.contains(name)) { declarations[name] = Json::object(); names.push_back(name); }
            if (!expression.empty()) {
                const auto prior = declarations[name].value("version", string{});
                declarations[name]["version"] = prior.empty() ? expression : "(" + prior + ") && (" + expression + ")";
            }
        }
        return {};
    }
    Result<void> link_flags(const Strings& values) const {
        for (std::size_t i=0; i<values.size(); ++i) {
            if (values[i] == "-L" || values[i] == "-l") {
                const bool directory = values[i] == "-L";
                if (++i == values.size() || values[i].empty()) return error("flags", "Missing link option operand");
                if (directory && !path(values[i]).is_absolute()) return error("unsupported", "Relative library search paths require an explicit installation mapping");
            } else if (values[i].empty() || values[i].front() != '-')
                return error("unsupported", "Literal library files/framework operands require an explicit CPS material mapping");
            else if (values[i].starts_with("-L") && !path(values[i].substr(2)).is_absolute()) return error("unsupported", "Relative library search paths require an explicit installation mapping");
        }
        return {};
    }
public:
    Importer(const Path& source, const PkgConfigImportOptions& options) : limits_(options), source_(source) {
        variables_["pcfiledir"] = u8(fs::absolute(source).lexically_normal().parent_path());
    }
    Result<PkgConfigImport> run(std::string_view content) {
        if (content.size() > limits_.max_bytes || content.find('\0') != std::string_view::npos) return error("input", "Expected bounded .pc text without NUL");
        std::istringstream input{string(content)}; string line, logical; std::size_t number = 0;
        bool pending_continuation = false;
        while (std::getline(input, line)) {
            ++number; if (!line.empty() && line.back() == '\r') line.pop_back();
            std::size_t slashes = 0; for (auto i=line.size(); i && line[i-1]=='\\'; --i) ++slashes;
            const bool continued = slashes%2 != 0; pending_continuation = continued;
            if (continued) line.pop_back(); logical += line;
            if (continued) continue;
            const auto value = trim(logical); logical.clear(); if (value.empty() || value.front() == '#') continue;
            const auto equal = value.find('='), colon = value.find(':');
            const bool variable = equal != string::npos && (colon == string::npos || equal < colon);
            const auto separator = variable ? equal : colon;
            if (separator == string::npos) return error("syntax", "Expected variable assignment or field at line " + std::to_string(number));
            const auto key = trim(std::string_view(value).substr(0, separator));
            auto& table = variable ? variables_ : fields_;
            if (key.empty() || table.contains(key) || variables_.size()+fields_.size() >= 4096) return error("syntax", "Empty/duplicate .pc key or key count limit at line " + std::to_string(number));
            table[key] = trim(std::string_view(value).substr(separator+1));
        }
        if (pending_continuation) return error("syntax", "Unfinished .pc line continuation");
        for (const auto& [name, unused] : variables_) { (void)unused; auto value=variable(name,0); if (!value) return std::unexpected(value.error()); }
        std::map<string,string> fields;
        for (const auto& [name, raw] : fields_) { auto value=expand(raw,0); if (!value) return std::unexpected(value.error()); fields[name]=std::move(*value); }
        if (fields["Name"].empty() || fields["Version"].empty()) return error("fields", "Name and Version fields are required");
        if (!fields["Requires.private"].empty() || !fields["Conflicts"].empty()) return error("unsupported", "Nonempty Requires.private and Conflicts need a separate compatibility mapping");
        const auto name = limits_.name.empty() ? u8(source_.stem()) : limits_.name;
        auto root = parse_component(name + ":" + limits_.component);
        if (!root || root->package != name || root->component != limits_.component || (limits_.language != "cpp" && limits_.language != "c")) return error("identity", "Invalid CPS package/component/language for import");
        auto cflags = flags(fields["Cflags"]), libs = flags(fields["Libs"]), private_libs = flags(fields["Libs.private"]);
        if (!cflags) return std::unexpected(cflags.error()); if (!libs) return std::unexpected(libs.error()); if (!private_libs) return std::unexpected(private_libs.error());
        auto public_ok = link_flags(*libs), private_ok = link_flags(*private_libs);
        if (!public_ok) return std::unexpected(public_ok.error()); if (!private_ok) return std::unexpected(private_ok.error());
        Json component{{"type", "interface"}, {"link_flags", *libs}};
        Strings includes, remaining; Json definitions = Json::object();
        for (std::size_t i=0; i<cflags->size(); ++i) {
            const auto& flag = (*cflags)[i]; string operand;
            if (flag == "-I" || flag == "-D") { if (++i == cflags->size()) return error("flags", "Missing compile option operand"); operand=(*cflags)[i]; }
            else if (flag.starts_with("-I") || flag.starts_with("-D")) operand=flag.substr(2);
            else { remaining.push_back(flag); continue; }
            if (operand.empty()) return error("flags", "Empty include or definition operand");
            if (flag.starts_with("-I")) {
                if (!path(operand).is_absolute()) return error("unsupported", "Relative include flags require an explicit installation mapping");
                includes.push_back(operand);
            } else {
                const auto equal=operand.find('='); const auto key=operand.substr(0,equal);
                if (key.empty()) return error("flags", "Empty definition name");
                definitions[key] = equal == string::npos ? Json(nullptr) : Json(operand.substr(equal+1));
            }
        }
        component["includes"] = includes; component["definitions"] = {{limits_.language, definitions}};
        component["compile_flags"] = {{limits_.language, remaining}};
        Json required = Json::object(); Strings names;
        auto req = requirements(fields["Requires"], required, names); if (!req) return std::unexpected(req.error());
        component["requires"] = names;
        Json descriptor{{"cps_version", "0.15"}, {"name", name}, {"version", fields["Version"]}, {"cps_path", "@prefix@"},
            {"default_components", Json::array({limits_.component})}, {"requires", required}, {"components", {{limits_.component, component}}}};
        if (!fields["Description"].empty()) descriptor["description"] = fields["Description"];
        Json metadata{{"source", u8(source_)}, {"displayName", fields["Name"]}, {"fields", fields}, {"variables", cache_},
            {"linkFlagDialect", "pkg-config-gnu-flags"}, {"materialized", false}, {"relocatable", false}};
        if (!private_libs->empty()) {
            const auto private_name=limits_.component+"-private", static_name=limits_.component+"-static";
            descriptor["components"][private_name]={{"type","interface"},{"link_flags",*private_libs}};
            descriptor["components"][static_name]={{"type","interface"},{"requires",Json::array({":" + limits_.component})},{"link_requires",Json::array({":" + private_name})}};
            metadata["staticComponent"]=static_name;
        }
        return PkgConfigImport{std::move(descriptor),std::move(metadata)};
    }
};
}
Result<PkgConfigImport> pkgconfig_import(std::string_view text, const Path& source, const PkgConfigImportOptions& options) {
    if (source.empty()) return std::unexpected(Error{"cps-pkgconfig-source", "An explicit local .pc identity is required", source});
    return Importer(source,options).run(text);
}
}
