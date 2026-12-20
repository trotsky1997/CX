#include "conan.hpp"
#include <yaml.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <regex>
#include <sstream>

namespace cx {
namespace {
// Never resolve tags or implicit scalar types. Versions such as 1.10 must survive unchanged.
struct Yaml {
    yaml_document_t *doc;
    size_t remaining = 90000, bytes = 12 * 1024 * 1024;
    std::set<yaml_node_t *> visited;
    Json decode(yaml_node_t *node, int depth = 0) {
        if (!node || depth > 32 || remaining-- == 0 || !visited.insert(node).second)
            fail("conan", "invalid, recursive or aliased YAML document");
        if (node->type == YAML_SCALAR_NODE) {
            size_t size = node->data.scalar.length;
            if (size > bytes || size > 1024 * 1024)
                fail("conan", "oversized YAML scalar");
            bytes -= size;
            return string(reinterpret_cast<const char *>(node->data.scalar.value), size);
        }
        if (node->type == YAML_MAPPING_NODE) {
            Json result = Json::object();
            for (auto i = node->data.mapping.pairs.start; i != node->data.mapping.pairs.top; ++i) {
                auto key = decode(yaml_document_get_node(doc, i->key), depth + 1);
                if (!key.is_string() || key == "" || result.contains(key.get<string>()))
                    fail("conan", "invalid or duplicate YAML key");
                result[key.get<string>()] =
                    decode(yaml_document_get_node(doc, i->value), depth + 1);
            }
            return result;
        }
        if (node->type == YAML_SEQUENCE_NODE) {
            Json result = Json::array();
            for (auto i = node->data.sequence.items.start; i != node->data.sequence.items.top; ++i)
                result.push_back(decode(yaml_document_get_node(doc, *i), depth + 1));
            return result;
        }
        fail("conan", "unsupported YAML value");
    }
};
bool safe_file(const string &s) {
    if (s.empty() || s.size() > 1024 || s.front() == '/' || s.contains("..") || s.contains("//"))
        return false;
    return s.find_first_not_of(
               "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._+/") ==
           string::npos;
}
struct Token {
    string text;
    bool literal = false;
};
using Line = std::vector<Token>;
// Read logical Python lines without importing the recipe or evaluating expressions.
// Only plain literals become provider facts. Computed edges require a project decision.
template <class F> void python_lines(const string &text, F visit) {
    if (text.size() > 2 * 1024 * 1024)
        fail("recipe", "Conan recipe exceeds 2 MiB");
    Line line;
    int depth = 0, indent = 0;
    bool continuation = false;
    size_t n = text.size();
    for (size_t i = 0; i < n;) {
        unsigned char c = text[i++];
        if (c == '#') {
            while (i < n && text[i] != '\n')
                ++i;
        } else if (c == '\\' && i < n && (text[i] == '\n' || text[i] == '\r')) {
            continuation = true;
        } else if (c == '\n' || (c == ';' && !depth)) {
            if (!depth && !continuation) {
                if (!line.empty())
                    visit(indent, line);
                line.clear();
                if (c == '\n')
                    indent = 0;
            }
            continuation = false;
        } else if (std::isspace(c)) {
            if (line.empty())
                indent += c == '\t' ? 8 : 1;
        } else if (c == '\'' || c == '"') {
            bool triple = i + 1 < n && text[i] == c && text[i + 1] == c;
            if (triple)
                i += 2;
            string value;
            bool done = false, plain = true;
            for (; i < n;) {
                unsigned char ch = text[i++];
                if (ch == c && (!triple || (i + 1 < n && text[i] == c && text[i + 1] == c))) {
                    if (triple)
                        i += 2;
                    done = true;
                    break;
                }
                if (ch == '\\' && i < n) {
                    ch = text[i++];
                    if (ch == 'n' || ch == 't' || ch == 'r')
                        ch = ' ';
                    else if (ch != '\\' && ch != '\'' && ch != '"')
                        plain = false;
                }
                value += char(ch);
            }
            if (!done)
                fail("recipe", "unterminated Python literal");
            line.push_back({value, plain});
        } else if (std::isalnum(c) || c == '_') {
            auto begin = i - 1;
            while (i < n && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_'))
                ++i;
            line.push_back({text.substr(begin, i - begin)});
        } else {
            if (c == '(' || c == '[' || c == '{')
                ++depth;
            if (c == ')' || c == ']' || c == '}')
                --depth;
            if (depth < 0 || depth > 128)
                fail("recipe", "unbalanced recipe declaration");
            line.push_back({string(1, char(c))});
        }
        if (line.size() > 32768)
            fail("recipe", "oversized Python declaration");
    }
    if (depth)
        fail("recipe", "incomplete recipe declaration");
    if (!line.empty())
        visit(indent, line);
}
string role(const string &key) {
    if (key == "requires")
        return "target";
    if (key == "build_requires" || key == "tool_requires" || key == "python_requires")
        return "build";
    if (key == "test_requires")
        return "dev";
    return {};
}
// Keep a small, non-executing subset of dependency conditions. At a
// nested level an unknown controlling statement always needs an adapter.
struct Guard {
    int indent;
    string option;
    bool positive;
};
struct Binding {
    int indent;
    string value, source;
};
bool ident(const string &x) {
    return !x.empty() && !std::isdigit(static_cast<unsigned char>(x.front())) &&
           x.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
               string::npos;
}
struct Requirements {
    std::vector<Guard> guards;
    std::map<string, Binding> aliases;
    void update(const Line &line, int indent, const Json &data, const string &version) {
        auto eq = [&](size_t i, const string &text) {
            return i < line.size() && !line[i].literal && line[i].text == text;
        };
        auto attr = [&](size_t i, const string &key) {
            return eq(i, "self") && eq(i + 1, ".") && eq(i + 2, key);
        };
        std::erase_if(aliases, [&](const auto &b) { return b.second.indent > indent; });
        Guard previous{-1, "", false};
        while (!guards.empty() && guards.back().indent >= indent) {
            previous = guards.back();
            guards.pop_back();
        }
        if (eq(line.size() - 1, ":")) {
            Guard next{indent, "", true};
            if (eq(0, "if")) {
                next.positive = !eq(1, "not");
                size_t i = next.positive ? 1 : 2;
                if (attr(i, "options") && eq(i + 3, ".")) {
                    if (line.size() == i + 6 && !line[i + 4].literal && ident(line[i + 4].text))
                        next.option = line[i + 4].text;
                    else if (line.size() == i + 9 && eq(i + 4, "get_safe") && eq(i + 5, "(") &&
                             line[i + 6].literal && eq(i + 7, ")"))
                        next.option = line[i + 6].text;
                }
            } else if (eq(0, "else") && previous.indent == indent && line.size() == 2) {
                next.option = previous.option;
                next.positive = !previous.positive;
            }
            guards.push_back(next);
        }
        if (line.size() >= 3 && !line[0].literal && ident(line[0].text) && eq(1, "=")) {
            auto key = line[0].text;
            aliases.erase(key);
            if (line.size() == 13 && attr(2, "conan_data") && eq(5, "[") && line[6].literal &&
                eq(7, "]") && eq(8, "[") && attr(9, "version") && eq(12, "]")) {
                auto mapping = line[6].text;
                if (data.contains(mapping) && data.at(mapping).is_object()) {
                    auto &table = data.at(mapping);
                    if (table.contains(version) && table.at(version).is_string())
                        aliases[key] = {indent, table.at(version).get<string>(),
                                        mapping + "[" + version + "]"};
                }
            } else if (line.size() == 3 && line[2].literal)
                aliases[key] = {indent, line[2].text, "literal"};
        }
    }
    bool expand(const string &text, string &output, Json &origins) const {
        // f strings consist only of literal characters and known scalar
        // variables. No format specs, calls, attribute chains or Python eval.
        size_t pos = 0;
        for (;;) {
            auto start = text.find('{', pos);
            output += text.substr(pos, start - pos);
            if (start == string::npos)
                break;
            auto end = text.find('}', start + 1);
            if (end == string::npos)
                return false;
            auto key = text.substr(start + 1, end - start - 1);
            auto it = aliases.find(key);
            if (it == aliases.end() || it->second.value.size() > 128)
                return false;
            output += it->second.value;
            if (output.size() > 512)
                return false;
            origins[key] = it->second.source;
            pos = end + 1;
        }
        return !output.contains('}');
    }
    Json conditions(bool &conditional, int statement, int indent) const {
        Json when = Json::array();
        if (guards.empty() && statement != indent)
            conditional = true;
        for (const auto &guard : guards) {
            if (guard.option.empty())
                conditional = true;
            else
                when.push_back({{"option", guard.option}, {"equals", guard.positive}});
        }
        return when;
    }
};
void defaults(Json &facts, const Line &line, bool declarations) {
    auto eq = [&](size_t i, const string &text) {
        return i < line.size() && !line[i].literal && line[i].text == text;
    };
    if (!eq(2, "{") || !eq(line.size() - 1, "}"))
        return;
    int depth = 0;
    for (size_t i = 3; i + 2 < line.size(); ++i) {
        if (eq(i, "{") || eq(i, "[") || eq(i, "("))
            ++depth;
        if (eq(i, "}") || eq(i, "]") || eq(i, ")"))
            --depth;
        if (depth != 0 || !line[i].literal || !eq(i + 1, ":") || !ident(line[i].text))
            continue;
        auto key = line[i].text;
        if (!declarations) {
            if ((eq(i + 2, "True") || eq(i + 2, "False")) && (eq(i + 3, ",") || eq(i + 3, "}")))
                facts["optionDefaults"][key] = eq(i + 2, "True");
        } else if ((eq(i + 2, "[") || eq(i + 2, "(")) && eq(i + 4, ",") &&
                   (eq(i + 6, "]") || eq(i + 6, ")")) &&
                   ((eq(i + 3, "True") && eq(i + 5, "False")) ||
                    (eq(i + 3, "False") && eq(i + 5, "True"))))
            facts["booleanOptions"].push_back(key);
    }
}
bool literal_ref(Json &facts, const string &value, const string &kind, bool conditional) {
    auto slash = value.find('/');
    if (slash == string::npos || slash == 0 || slash + 1 >= value.size() || value.size() > 512)
        return false;
    auto name = value.substr(0, slash), version = value.substr(slash + 1);
    static const std::regex id("^[a-zA-Z0-9_+][a-zA-Z0-9_.+-]{0,127}$");
    if (!std::regex_match(name, id) || version.contains('{') || version.contains('}'))
        return false;
    Json edge = {{"name", name}, {"version", version}, {"declaration", value}, {"role", kind}};
    // A user/channel cannot be silently rebound to the default namespace.
    if (conditional || version.contains('@') ||
        ((version.contains('[') || version.contains(']')) && !conan_range(version)))
        edge["condition"] =
            conditional ? "conditional Python declaration" : "Conan scope or unsupported range";
    facts["dependencies"].push_back(edge);
    return true;
}
} // namespace

Json conan_yaml(const string &text, const string &label) {
    if (text.empty() || text.size() > 8 * 1024 * 1024)
        fail("conan", "invalid YAML size in " + label);
    yaml_parser_t parser{};
    if (!yaml_parser_initialize(&parser))
        fail("conan", "cannot initialize YAML parser");
    std::unique_ptr<yaml_parser_t, decltype(&yaml_parser_delete)> p(&parser, yaml_parser_delete);
    yaml_parser_set_input_string(p.get(), reinterpret_cast<const unsigned char *>(text.data()),
                                 text.size());
    yaml_document_t doc{};
    if (!yaml_parser_load(&parser, &doc))
        fail("conan",
             "malformed " + label + " at line " + std::to_string(parser.problem_mark.line + 1));
    std::unique_ptr<yaml_document_t, decltype(&yaml_document_delete)> d(&doc, yaml_document_delete);
    Yaml decoder{&doc, 90000, 12 * 1024 * 1024, {}};
    auto data = decoder.decode(yaml_document_get_root_node(&doc));
    yaml_document_t extra{};
    if (!yaml_parser_load(&parser, &extra))
        fail("conan", "malformed trailing YAML document in " + label);
    bool more = yaml_document_get_root_node(&extra) != nullptr;
    yaml_document_delete(&extra);
    if (!data.is_object() || more)
        fail("conan", "expected one YAML mapping in " + label);
    return data;
}

Json conan_python(const string &text, const string &name, const string &version, const Json &data) {
    Requirements state;
    Json facts = {{"dependencies", Json::array()}};
    int classIndent = -1, bodyIndent = -1, methodIndent = -1, statementIndent = -1;
    string method;
    bool haveClass = false, conanClass = false;
    auto unresolved = [&](const string &what) { facts["unresolved"].push_back(what); };
    python_lines(text, [&](int indent, const Line &line) {
        auto match = [&](size_t n, const char *s) {
            return n < line.size() && !line[n].literal && line[n].text == s;
        };
        if (indent <= classIndent) {
            classIndent = -1;
            conanClass = false;
        }
        if (match(0, "class")) {
            conanClass = std::ranges::any_of(line, [](const Token &t) {
                return !t.literal && (t.text == "ConanFile" || t.text == "ConanFileBase");
            });
            if (conanClass) {
                if (haveClass)
                    fail("recipe", "multiple ConanFile declarations need review");
                haveClass = true;
                classIndent = indent;
                bodyIndent = -1;
                methodIndent = -1;
                method.clear();
            }
            return;
        }
        if (!conanClass)
            return;
        if (bodyIndent < 0)
            bodyIndent = indent;
        if (indent <= methodIndent) {
            method.clear();
            methodIndent = -1;
        }
        if (match(0, "def") && line.size() > 1) {
            method = line[1].text;
            methodIndent = indent;
            statementIndent = -1;
            state = {};
            if (match(line.size() - 1, ":"))
                return;
        } else if (methodIndent >= 0 && statementIndent < 0)
            statementIndent = indent;
        if (method == "requirements" && indent > methodIndent)
            state.update(line, indent, data, version);
        if (line.size() >= 3 && indent == bodyIndent && match(1, "=")) {
            auto key = line[0].text;
            if (key == "default_options" || key == "options")
                defaults(facts, line, key == "options");
            if ((key == "name" || key == "version") && line[2].literal && line.size() == 3 &&
                line[2].text != (key == "name" ? name : version))
                fail("integrity", "Conan recipe " + key + " does not match its coordinate");
            if (key == "homepage" || key == "license" || key == "description" ||
                key == "package_type" || key == "settings" || key == "options") {
                Json values = Json::array();
                for (size_t i = 2; i < line.size(); ++i)
                    if (line[i].literal && (key != "options" || match(i + 1, ":")))
                        values.push_back(line[i].text);
                if (!values.empty()) {
                    if (key == "description")
                        facts[key] = join(values.get<Strings>(), " ");
                    else if (key == "settings" || key == "options")
                        facts[key == "options" ? "optionNames" : key] = values;
                    else
                        facts[key == "package_type" ? "packageType" : key] =
                            values.size() == 1 ? values[0] : values;
                }
            }
            auto kind = role(key);
            if (!kind.empty()) {
                bool list = true;
                for (size_t i = 2; i < line.size(); ++i)
                    if (!line[i].literal && !match(i, ",") && !match(i, "[") && !match(i, "]") &&
                        !match(i, "(") && !match(i, ")"))
                        list = false;
                if (list) {
                    for (size_t i = 2; i < line.size(); ++i)
                        if (line[i].literal && !literal_ref(facts, line[i].text, kind, false) &&
                            kind == "target")
                            unresolved(key);
                } else if (kind == "target")
                    unresolved(key);
            }
        }
        for (size_t i = 0; i + 3 < line.size(); ++i) {
            if (!match(i, "self") || !match(i + 1, "."))
                continue;
            auto kind = role(line[i + 2].text);
            if (kind.empty())
                continue;
            if (!match(i + 3, "(")) {
                if (kind == "target" && method == "requirements")
                    unresolved("indirect self.requires");
                continue;
            }
            bool conditional = (i != 0 || (kind == "target" && method != "requirements"));
            auto when = state.conditions(conditional, statementIndent, indent);
            bool resolved = i + 5 < line.size() && line[i + 4].literal &&
                            (match(i + 5, ")") || match(i + 5, ","));
            Json origins = Json::object();
            string reference;
            if (resolved)
                reference = line[i + 4].text;
            else if (i + 6 < line.size() && match(i + 4, "f") && line[i + 5].literal &&
                     (match(i + 6, ")") || match(i + 6, ",")))
                resolved = state.expand(line[i + 5].text, reference, origins);
            for (size_t arg = i + 5; arg + 2 < line.size(); ++arg)
                if (match(arg + 1, "=")) {
                    if (match(arg, "build") && match(arg + 2, "True"))
                        kind = "build";
                    if (match(arg, "test") && match(arg + 2, "True"))
                        kind = "dev";
                    if (match(arg, "override") || match(arg, "force") || match(arg, "options"))
                        conditional = true;
                }
            if (resolved)
                resolved = literal_ref(facts, reference, kind, conditional);
            if (resolved) {
                auto &edge = facts["dependencies"].back();
                if (!origins.empty())
                    edge["versionSources"] = origins;
                if (!when.empty())
                    edge["when"] = when;
            }
            if (!resolved && kind == "target")
                unresolved("computed self.requires in " + method);
        }
    });
    if (!haveClass)
        fail("recipe", "no statically recognizable ConanFile class");
    return facts;
}

void conan_options(Json &record, const Json &overrides) {
    Json values = record.value("optionDefaults", Json::object());
    auto allowed = record.value("booleanOptions", Strings{});
    for (const auto &[k, v] : overrides.items()) {
        if (!v.is_boolean() || std::ranges::find(allowed, k) == allowed.end())
            fail("adapter", "unknown or non-boolean Conan option " + k);
        values[k] = v;
    }
    if (!values.empty())
        record["selectedOptions"] = values;
    for (auto &edge : record.at("dependencies")) {
        if (!edge.contains("when"))
            continue;
        bool known = true, enabled = true;
        for (const auto &term : edge.at("when")) {
            string key = term.at("option");
            if (!values.contains(key) || !values[key].is_boolean() ||
                std::ranges::find(allowed, key) == allowed.end()) {
                known = false;
                continue;
            }
            if (values.at(key) != term.at("equals"))
                enabled = false;
        }
        if (edge.value("condition", "") == "unresolved Conan option")
            edge.erase("condition");
        if (!known && enabled) {
            if (!edge.contains("condition"))
                edge["condition"] = "unresolved Conan option";
            edge.erase("active");
        } else
            edge["active"] = enabled;
    }
}

void conan_sources(Json &recipe, const Json &data, const string &version, const string &folder,
                   bool remote) {
    auto sources = data.value("sources", Json::object());
    if (!sources.is_object() || !sources.contains(version) || !sources.at(version).is_object())
        fail("recipe", "expected conandata.yml sources for " + version);
    const auto &src = sources.at(version);
    auto locs = src.value("url", Json(nullptr));
    if (locs.is_string())
        locs = Json::array({locs});
    if (!locs.is_array() || locs.empty() || locs.size() > 16)
        fail("recipe", "expected Conan source URL or mirrors");
    for (const auto &val : locs) {
        if (!val.is_string())
            fail("recipe", "invalid Conan source URL");
        auto url = val.get<string>();
        if (!url.starts_with("https://"))
            continue;
        if (url.size() > 4096 || url.substr(8, url.find('/', 8) - 8).contains('@') ||
            url.contains('\\') ||
            std::ranges::any_of(url, [](unsigned char ch) { return ch <= 32 || ch == 127; }))
            fail("recipe", "unsafe Conan source URL");
        recipe["urls"].push_back(url);
    }
    if (recipe.at("urls").empty())
        fail("recipe", "Conan source must provide an HTTPS archive");
    for (string algo : {"sha256", "sha512", "sha384"}) {
        if (!src.contains(algo))
            continue;
        auto digest = src.at(algo).get<string>();
        if (digest.size() != (algo == "sha256"   ? 64u
                              : algo == "sha512" ? 128u
                                                 : 96u) ||
            digest.find_first_not_of("0123456789abcdefABCDEF") != string::npos)
            fail("integrity", "invalid " + algo + " in Conan source");
        std::transform(digest.begin(), digest.end(), digest.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        recipe["integrity"] = algo + ":" + digest;
        break;
    }
    if (!recipe.contains("integrity"))
        fail("recipe", "Conan archives require SHA-256, SHA-384 or SHA-512");
    if (src.contains("strip_root")) {
        string flag = src.at("strip_root");
        if (flag == "false" || flag == "False" || flag == "0")
            recipe["stripPrefix"] = "";
        else if (flag != "true" && flag != "True" && flag != "1")
            fail("recipe", "invalid Conan strip_root");
    }
    if (!data.contains("patches") || !data.at("patches").contains(version))
        return;
    const auto &patches = data.at("patches").at(version);
    if (!patches.is_array() || patches.size() > 512)
        fail("recipe", "invalid Conan patch list");
    for (const auto &patch : patches) {
        if (!patch.is_object() || !patch.contains("patch_file") ||
            patch.value("base_path", ".") != "." || patch.contains("patch_string") ||
            patch.contains("patch_url"))
            fail("recipe", "Conan patch needs a literal patch_file relative to the archive root");
        auto file = patch.at("patch_file").get<string>();
        if (!safe_file(file))
            fail("patch", "unsafe Conan patch filename");
        auto raw = patch.value("strip", "1");
        int strip = 0;
        auto [end, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), strip);
        if (ec != std::errc{} || end != raw.data() + raw.size() || strip < 0 || strip > 64)
            fail("patch", "invalid Conan patch strip count");
        Json item = {{"strip", strip}};
        if (remote)
            item["member"] = file;
        else
            item["file"] = folder + file;
        if (patch.contains("sha256"))
            item["integrity"] = "sha256:" + patch.at("sha256").get<string>();
        if (patch.contains("patch_description"))
            item["description"] = patch.at("patch_description");
        recipe["patches"].push_back(item);
    }
}
} // namespace cx
