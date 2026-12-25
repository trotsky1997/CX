// SPDX-License-Identifier: Apache-2.0
#include "ninja_frontend.hpp"
#include <cctype>

namespace cx::migration::ninja {
string Scope::get(const string &key) const {
    auto it = bindings.find(key);
    if (it != bindings.end())
        return it->second;
    return parent ? parent->get(key) : "";
}
std::shared_ptr<const Rule> Scope::find(const string &key) const {
    auto it = rules.find(key);
    if (it != rules.end())
        return it->second;
    return parent ? parent->find(key) : nullptr;
}
namespace {
bool id_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; }
bool valid(const string &name) {
    return !name.empty() &&
           std::all_of(name.begin(), name.end(), [](char c) { return c == '.' || id_char(c); });
}
template <class Lookup> string expand(const string &s, const Location &at, Lookup get) {
    string out;
    for (size_t i = 0; i < s.size();) {
        char c = s[i++];
        if (out.size() >= 4 * 1024 * 1024)
            at.error("Ninja expansion exceeds size limit", "limit");
        if (c != '$') {
            out += c;
            continue;
        }
        if (i == s.size())
            at.error("unterminated Ninja escape", "syntax");
        auto ch = s[i];
        if (ch == '$' || ch == ' ' || ch == ':') {
            out += ch;
            ++i;
            continue;
        }
        string name;
        if (ch == '{') {
            auto k = s.find('}', i + 1);
            if (k == string::npos)
                at.error("unclosed Ninja variable", "syntax");
            name = s.substr(i + 1, k - i - 1);
            i = k + 1;
        } else {
            auto b = i;
            while (i < s.size() && id_char(s[i]))
                ++i;
            name = s.substr(b, i - b);
        }
        if (!valid(name))
            at.error("invalid Ninja variable or escape", "syntax");
        auto value = get(name);
        if (value.size() + out.size() > 4 * 1024 * 1024)
            at.error("Ninja expansion exceeds size limit", "limit");
        out += value;
    }
    return out;
}
string filenames(const Strings &names, bool quote, string sep = " ") {
    Strings result;
    for (auto &n : names) {
        if (!quote || n.find_first_not_of(
                          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+-./:") ==
                          string::npos)
            result.push_back(n);
        else {
            string word = "'";
            for (char ch : n)
                if (ch == '\'')
                    word += "'\\''";
                else
                    word += ch;
            result.push_back(word + "'");
        }
    }
    return join(result, sep);
}
string left_trim(const string &s) {
    auto b = s.find_first_not_of(" \t");
    return b == string::npos ? "" : s.substr(b);
}
} // namespace
std::vector<Line> logical_lines(const string &text, const string &file) {
    std::vector<Line> result;
    int number = 0;
    string merged;
    Location start{file};
    bool continuation = false;
    auto physical = split(text, '\n', true);
    // split preserves the empty field after a terminal newline; it is not
    // another physical line that could satisfy a pending continuation.
    if (text.ends_with('\n'))
        physical.pop_back();
    for (auto &part : physical) {
        ++number;
        if (!continuation) {
            if (part.empty() || left_trim(part).starts_with('#'))
                continue;
            start = {file, number, 1};
        }
        merged += continuation ? left_trim(part) : part;
        if (merged.size() > 4 * 1024 * 1024 || result.size() > 300000)
            start.error("Ninja input exceeds line limit", "limit");
        size_t count = 0;
        while (count < merged.size() && merged[merged.size() - count - 1] == '$')
            ++count;
        continuation = count % 2 != 0;
        if (continuation) {
            merged.pop_back();
            continue;
        }
        auto body = left_trim(merged);
        if (!body.empty()) {
            start.column = 1 + static_cast<int>(merged.size() - body.size());
            result.push_back({body, start, body.size() != merged.size()});
        }
        merged.clear();
    }
    if (continuation)
        start.error("unclosed Ninja continuation", "syntax");
    return result;
}
namespace {
Strings tokens(const string &s, const Location &at) {
    Strings out;
    string word;
    auto end = [&] {
        if (!word.empty()) {
            out.push_back(word);
            word.clear();
        }
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$') {
            if (i + 1 == s.size())
                at.error("unterminated Ninja escape", "syntax");
            word += s[i];
            word += s[++i];
        } else if (s[i] == ' ' || s[i] == '\t')
            end();
        else if (s[i] == ':' || s[i] == '|') {
            end();
            string symbol(1, s[i]);
            if (s[i] == '|' && i + 1 < s.size() && (s[i + 1] == '|' || s[i + 1] == '@'))
                symbol += s[++i];
            out.push_back(symbol);
        } else
            word += s[i];
    }
    end();
    return out;
}
std::pair<string, string> assignment(const Line &line) {
    auto pos = line.text.find('=');
    auto key = trim(line.text.substr(0, pos));
    if (pos == string::npos || !valid(key))
        line.at.error("expected a Ninja variable binding", "syntax");
    return {key, left_trim(line.text.substr(pos + 1))};
}
struct Parser {
    Context &ctx;
    File graph;
    std::set<Path> active;
    size_t bytes = 0;
    string immediate(const string &v, const Location &at, const Scope &env) {
        auto s = expand(v, at, [&](const string &id) { return env.get(id); });
        if ((bytes += s.size()) > 128 * 1024 * 1024)
            at.error("excessive Ninja variable expansion", "limit");
        return s;
    }
    void edge(const string &s, const Location &at, const std::shared_ptr<Scope> &env,
              const std::vector<Line> &sub) {
        auto e = std::make_shared<Edge>();
        e->at = at;
        e->env = env;
        auto args = tokens(s, at);
        bool rule = false;
        int state = 0;
        Strings *to = &e->outputs;
        for (auto &entry : args) {
            if (rule) {
                if (entry != "phony") {
                    e->rule = env->find(entry);
                    if (!e->rule)
                        at.error("unknown Ninja rule " + entry, "rule");
                }
                rule = false;
                continue;
            }
            if (entry == ":") {
                if (state > 1 || e->outputs.empty())
                    at.error("malformed Ninja output list", "syntax");
                state = 2;
                rule = true;
                to = &e->inputs;
            } else if (entry == "|" || entry == "||" || entry == "|@") {
                int next = entry == "|" ? (state < 2 ? 1 : 3) : entry == "||" ? 4 : 5;
                if (next <= state || (state < 2 && next != 1))
                    at.error("invalid Ninja dependency separator", "syntax");
                state = next;
                to = state == 1   ? &e->implicit_outputs
                     : state == 3 ? &e->implicit
                     : state == 4 ? &e->order
                                  : &e->validations;
            } else {
                string item = immediate(entry, at, *env);
                to->push_back(normalize(item, at));
            }
        }
        if (state < 2 || rule)
            at.error("missing Ninja rule name", "syntax");
        for (auto &line : sub) {
            auto [key, value] = assignment(line);
            e->local[key] = immediate(value, line.at, *env);
            e->local_origins[key] = line.at;
        }
        for (auto names : {&e->outputs, &e->implicit_outputs})
            for (auto &output : *names)
                if (!graph.by_output.emplace(output, e).second)
                    at.error("duplicate edge producing " + output, "duplicate");
        graph.edges.push_back(e);
    }
    void parse_file(const Path &input, const Location &origin, const std::shared_ptr<Scope> &env) {
        auto file = input.lexically_normal();
        if (!inside(ctx.build, file))
            origin.error("Ninja include outside build root", "path");
        if (!active.insert(file).second)
            origin.error("Ninja include cycle", "cycle");
        if (active.size() > 96)
            origin.error("Ninja include depth limit", "limit");
        auto body = logical_lines(ctx.load(file, origin), ctx.name(file));
        for (size_t i = 0; i < body.size();) {
            const auto &line = body[i++];
            auto &at = line.at;
            ctx.tick(at);
            if (line.indent)
                at.error("unexpected Ninja indentation", "syntax");
            std::vector<Line> sub;
            while (i < body.size() && body[i].indent)
                sub.push_back(body[i++]);
            auto off = line.text.find_first_of(" \t");
            auto cmd = line.text.substr(0, off);
            string args = off == string::npos ? "" : trim(line.text.substr(off));
            if (cmd == "build")
                edge(args, at, env, sub);
            else if (cmd == "rule") {
                if (!valid(args) || args == "phony")
                    at.error("invalid Ninja rule name", "syntax");
                auto r = std::make_shared<Rule>();
                r->name = args;
                r->at = at;
                static const std::set<string> allowed = {
                    "command",          "description", "depfile", "deps",
                    "msvc_deps_prefix", "generator",   "restat",  "rspfile",
                    "rspfile_content",  "pool",        "dyndep"};
                for (auto &field : sub) {
                    auto [key, value] = assignment(field);
                    if (!allowed.contains(key))
                        field.at.error("unknown rule attribute " + key, "rule");
                    r->fields[key] = value;
                    r->field_origins[key] = field.at;
                }
                if (!r->fields.contains("command") || r->fields.at("command").empty())
                    at.error("Ninja rule has no command", "rule");
                if (r->fields.contains("rspfile") != r->fields.contains("rspfile_content"))
                    at.error("response file needs a name and content", "rule");
                if (!env->rules.emplace(args, r).second)
                    at.error("duplicate Ninja rule " + args, "duplicate");
            } else if (cmd == "pool") {
                if (!valid(args) || !graph.pools.insert(args).second || sub.size() != 1)
                    at.error("invalid Ninja pool declaration", "rule");
                auto [key, value] = assignment(sub.front());
                if (key != "depth")
                    at.error("missing pool depth", "syntax");
                number(immediate(value, at, *env), at, 1, 1000000);
            } else {
                if (!sub.empty())
                    sub.front().at.error("unexpected indented bindings", "syntax");
                if (cmd == "subninja" || cmd == "include") {
                    auto pieces = tokens(args, at);
                    if (pieces.size() != 1)
                        at.error("expected a single Ninja include path", "syntax");
                    auto f = immediate(pieces.front(), at, *env);
                    if (f.empty())
                        at.error("empty include path", "syntax");
                    auto nested = env;
                    if (cmd == "subninja") {
                        nested = std::make_shared<Scope>();
                        nested->parent = env;
                    }
                    parse_file(ctx.build / path(f), at, nested);
                } else if (cmd == "default") {
                    auto pieces = tokens(args, at);
                    if (pieces.empty())
                        at.error("empty Ninja default", "syntax");
                    for (auto &item : pieces)
                        unique_add(graph.defaults, normalize(immediate(item, at, *env), at));
                } else {
                    auto [key, value] = assignment(line);
                    env->bindings[key] = immediate(value, at, *env);
                }
            }
        }
        active.erase(file);
    }
};
} // namespace
string normalize(const string &s, const Location &at) {
    if (s.empty() || s.find_first_of("\n\r") != string::npos || s.find('\0') != string::npos)
        at.error("invalid Ninja path", "path");
    auto f = path(s).lexically_normal();
    if (!f.has_filename() && f != f.root_path())
        f = f.parent_path();
    return u8(f);
}
string Edge::get(const string &key, bool escape) const {
    // Share expansions within one binding evaluation. Acyclic nested references to
    // empty fields must not trigger an exponential number of expansions.
    Variables memo;
    std::set<string> active;
    std::function<string(const string &)> lookup = [&](const string &id) -> string {
        if (auto it = memo.find(id); it != memo.end())
            return it->second;
        if (id == "in" || id == "out" || id == "in_newline")
            return memo[id] = filenames(id == "out" ? outputs : inputs, escape,
                                        id == "in_newline" ? "\n" : " ");
        if (auto it = local.find(id); it != local.end())
            return it->second;
        if (!rule || !rule->fields.contains(id))
            return env->get(id);
        if (!active.insert(id).second)
            at.error("recursive Ninja rule binding", "cycle");
        auto value = expand(rule->fields.at(id), rule->at, lookup);
        active.erase(id);
        return memo[id] = std::move(value);
    };
    return lookup(key);
}
Location Edge::binding_origin(const string& key) const {
    if (const auto origin=local_origins.find(key);origin!=local_origins.end()) return origin->second;
    if (rule) if (const auto origin=rule->field_origins.find(key);origin!=rule->field_origins.end()) return origin->second;
    return at;
}
Strings Edge::arguments() const {
    auto line = trim(get("command"));
#ifdef _WIN32
    // Decode only CMake's no-op directory wrappers. Never invoke a command processor.
    auto sep = line.find_first_of(" \t");
    auto driver = lower(u8(path(line.substr(0, sep)).filename()));
    if (driver == "cmd.exe" || driver == "cmd") {
        auto wrapped = sep == string::npos ? "" : trim(line.substr(sep));
        if (wrapped.size() <= 5 || lower(wrapped.substr(0, 4)) != "/c \"" ||
            !wrapped.ends_with('"'))
            at.error("unsupported Windows command wrapper", "command");
        line = trim(wrapped.substr(4, wrapped.size() - 5));
        if (line.starts_with("cd . && "))
            line = line.substr(8);
        if (line.ends_with(" && cd ."))
            line.resize(line.size() - 8);
        if (line.find_first_of("%^!") != string::npos)
            at.error("Windows command expansion requires a manual rule", "command");
    }
#endif
    auto cmd = words(line, at, true);
    Strings out;
    bool response = false;
    for (auto &arg : cmd) {
        if (arg.starts_with("@")) {
            if (response)
                at.error("repeated response file requires a manual rule", "command");
            response = true;
            auto name = get("rspfile", false);
            if (name.empty() || arg != "@" + name)
                at.error("external response file is not a declared Ninja rule input", "command");
            auto parts = words(get("rspfile_content"), at);
            for (auto &piece : parts)
                if (piece.starts_with('@') || piece == "&&")
                    at.error("nested response files are unsupported", "command");
            extend(out, parts);
        } else
            out.push_back(arg);
    }
    return out;
}
File parse(Context &ctx) {
    Parser parser{ctx, {}, {}};
    auto root = std::make_shared<Scope>();
    parser.parse_file(ctx.build / path(ctx.entry), Location{ctx.entry}, root);
    parser.graph.profile = ctx.opts.profile.empty() ? root->get("CONFIGURATION") : ctx.opts.profile;
    if (parser.graph.profile.empty())
        parser.graph.profile = "Ninja";
    if (!ctx.opts.profile.empty() && !root->get("CONFIGURATION").empty() &&
        root->get("CONFIGURATION") != ctx.opts.profile)
        Location{ctx.entry}.error("Ninja build graph already specifies a different configuration",
                                  "config");
    return std::move(parser.graph);
}
} // namespace cx::migration::ninja
namespace cx::migration {
std::vector<Graph> parse_ninja(Context &ctx) {
    auto file = ninja::parse(ctx);
    return {ninja::lower_graph(ctx, file)};
}
} // namespace cx::migration
