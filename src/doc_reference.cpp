// SPDX-License-Identifier: Apache-2.0
#include "doc_reference.hpp"
#include <iostream>
#include "doc_citation.hpp"
#include "doc_core.hpp"
#include "output.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <tuple>

namespace cx::reference {
namespace {
using View = std::string_view;
bool space(char c) { return std::isspace(static_cast<unsigned char>(c)); }
bool identifier(char c) {
    auto ch = static_cast<unsigned char>(c);
    return std::isalnum(ch) || c == '_' || ch >= 128;
}
string lower(string value) {
    for (auto &c : value)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
string compact(View data) {
    string out;
    for (char c : data)
        if (!space(c))
            out += c;
    return out;
}
string without_templates(View name) {
    string result;
    int depth = 0;
    for (char c : name) {
        if (!depth && c == '<' && result.ends_with("operator"))
            return string(name);
        if (c == '<')
            ++depth;
        else if (depth && c == '>')
            --depth;
        else if (!depth)
            result += c;
    }
    return depth ? string(name) : result;
}
// Compare written parameter lists. This is deliberately independent of name
// lookup, implicit conversions, template deduction and overload resolution.
struct Arguments {
    string written, types, qualifiers;
};

string qualifiers(View tail) {
    auto rest = compact(tail);
    string result;
    for (auto token : {"const", "volatile", "const", "&&", "&"}) {
        if (rest.starts_with(token)) {
            result += token;
            rest.erase(0, View(token).size());
        }
    }
    if (result.starts_with("volatileconst"))
        result.replace(0, 13, "constvolatile");
    return result;
}

size_t parameters_end(View text, size_t open) {
    int depth = 1;
    for (size_t i = open + 1; i < text.size(); ++i) {
        if (text[i] == '(')
            ++depth;
        else if (text[i] == ')' && --depth == 0)
            return i;
    }
    return string::npos;
}

Arguments arguments(const string &leaf, const string &signature) {
    auto token = signature.find(leaf);
    auto begin = string::npos;
    while (token != string::npos) {
        auto next = signature.find_first_not_of(" \t\r\n", token + leaf.size());
        if (next != string::npos && signature[next] == '(' &&
            (!token || !identifier(signature[token - 1]))) {
            begin = next;
            break;
        }
        token = signature.find(leaf, token + 1);
    }
    if (begin == string::npos)
        begin = signature.find('(');
    if (begin == string::npos)
        return {};
    auto end = parameters_end(signature, begin);
    if (end == string::npos)
        return {};
    auto params = signature.substr(begin + 1, end - begin - 1);
    // Clang indexes can contain a function type. Source declarations often
    // carry names and defaults as well as the parameter types.
    int depth = 0;
    Strings types;
    size_t pos = 0, limit = params.size();
    for (size_t i = 0; i <= params.size(); ++i) {
        char c = i == params.size() ? ',' : params[i];
        if (!depth && c == '=')
            limit = std::min(i, limit);
        if (!depth && c == ',') {
            auto param = trim(params.substr(pos, std::min(limit, i) - pos));
            auto tail = param.size();
            while (tail && identifier(param[tail - 1]))
                --tail;
            auto suffix = param.substr(tail);
            auto prefix = trim(param.substr(0, tail));
            if (!prefix.empty() && !prefix.ends_with("::") && prefix != "const" &&
                prefix != "volatile" && prefix != "struct" && prefix != "class" &&
                suffix != "const" && suffix != "volatile" && suffix != "int" && suffix != "long" &&
                suffix != "short" && suffix != "char" && suffix != "double" && suffix != "float" &&
                suffix != "signed" && suffix != "unsigned")
                param = prefix;
            if (!param.empty() && param != "void")
                types.push_back(compact(param));
            pos = i + 1;
            limit = params.size();
        }
        if (View("(<[{").contains(c))
            ++depth;
        else if (depth && View(")>]}").contains(c))
            --depth;
    }
    return {"(" + compact(params) + ")", "(" + join(types, ",") + ")",
            qualifiers(View(signature).substr(end + 1))};
}

bool arguments_match(const Query &query, const string &signature) {
    if (query.arguments.empty())
        return true;
    auto actual = arguments(query.leaf, signature);
    auto match = [&](const string &list) {
        return !list.empty() && (query.arguments == list || query.arguments == list + actual.qualifiers);
    };
    return match(actual.written) || match(actual.types);
}

bool has_overloads(const Json &matches) {
    std::map<string, std::set<string>> forms, identities;
    for (const auto &item : matches) {
        auto name = text(item, "qualified");
        auto kind = text(item, "kind");
        if (kind != "Function" && kind != "Operator" && kind != "FunctionTemplate" &&
            kind != "CXXMethod" && kind != "CXXConstructor" && kind != "CXXConversion")
            continue;
        auto args = arguments(text(item, "name"), text(item, "signature"));
        if (!args.types.empty() && forms[name].insert(args.types + args.qualifiers).second &&
            forms[name].size() > 1)
            return true;
        auto usr = text(item, "usr");
        if (!usr.empty() && identities[name].insert(usr).second && identities[name].size() > 1)
            return true;
    }
    return false;
}

int rank(const Json &item) {
    auto origin = text(item, "source");
    if (origin == "api")
        return item.value("historical", false) ? 4 : 0;
    if (origin == "declaration" || origin == "comment")
        return 1;
    return origin == "markdown" ? 2 : 3;
}
bool same_location(const Json &a, const Json &b) {
    string x = text(a, "file"), y = text(b, "file");
    if (x.empty() || y.empty() || a.value("line", 0) != b.value("line", 0))
        return false;
    if (x != y || a.value("historical", false) || b.value("historical", false))
        return false;
    int c = a.value("column", 0), d = b.value("column", 0);
    return c == 0 || d == 0 || c == d;
}
} // namespace

string normalized(View input) {
    string out;
    bool pending = false;
    for (unsigned char c : input) {
        if (space(static_cast<char>(c)) || c < 32 || c == 127) {
            pending = !out.empty();
            continue;
        }
        if (pending)
            out += ' ';
        pending = false;
        out += static_cast<char>(c);
    }
    return out;
}
string bounded(View input, size_t limit) {
    if (input.size() <= limit)
        return string(input);
    while (limit && (static_cast<unsigned char>(input[limit]) & 0xc0) == 0x80)
        --limit;
    return string(input.substr(0, limit)) + "…";
}
string text(const Json &item, const string &key) {
    if (!item.is_object() || !item.contains(key) || !item.at(key).is_string())
        return {};
    return item.at(key).get<string>();
}
string relative(const Path &root, const Path &file) {
    auto p = file.lexically_relative(root);
    return p.empty() || *p.begin() == ".." ? u8(file) : u8(p);
}
string unqualified(const string &name) {
    auto pos = name.rfind("::");
    return pos == string::npos ? name : name.substr(pos + 2);
}
bool Query::matches(View candidate) const {
    if (candidate.starts_with("::"))
        candidate.remove_prefix(2);
    if (name == candidate)
        return true;
    if (!qualified && candidate.size() > name.size() + 1 && candidate.ends_with(name) &&
        candidate.substr(candidate.size() - name.size() - 2, 2) == "::")
        return true;
    if (candidate.contains('<')) {
        string base = without_templates(candidate);
        return name == base || (!qualified && unqualified(base) == name);
    }
    return false;
}
Query parse_query(string value) {
    value = trim(value);
    if (value.size() > 512 || value.empty() ||
        std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; }))
        fail("arguments", "expected cx doc reference SYMBOL [PATH]");
    bool global = value.starts_with("::");
    if (global)
        value.erase(0, 2);
    string arguments;
    auto start = value.find('(');
    if (start != string::npos && trim(value.substr(0, start)).ends_with("operator") &&
        value.substr(start).starts_with("()"))
        start = value.find('(', start + 2);
    if (start != string::npos) {
        auto end = parameters_end(value, start);
        if (end == string::npos)
            fail("arguments", "expected a complete parenthesized parameter list");
        auto tail = compact(View(value).substr(end + 1));
        static const std::set<string> valid = {
            "", "&", "&&", "const", "const&", "const&&", "volatile", "volatile&", "volatile&&",
            "constvolatile", "constvolatile&", "constvolatile&&", "volatileconst",
            "volatileconst&", "volatileconst&&"};
        if (!valid.contains(tail))
            fail("arguments", "expected a parameter list with optional cv and reference qualifiers");
        arguments = compact(View(value).substr(start, end - start + 1)) + qualifiers(tail);
        value = trim(value.substr(0, start));
    }
    if (value.starts_with('<') && value.ends_with('>'))
        return {value, value, arguments, true};
    auto name = without_templates(value);
    if (!name.contains("operator "))
        name = compact(name);
    if (name.empty() || name.ends_with(':') ||
        (name.contains('/') && !name.ends_with("operator/")) || name.contains('\\') ||
        name.contains(char(96)) || name.contains('"') || name.contains(';') || name.contains('{') ||
        name.contains('}'))
        fail("arguments", "expected a C++ symbol name");
    return {name, unqualified(name), arguments, global || name.contains("::")};
}

void Index::note(const string &code, const string &message) {
    if (notes.size() < 20)
        notes.push_back({{"code", code}, {"message", message}});
}
bool Index::accepts(View kind) const {
    auto &source = request.source;
    return source == "all" || source == "auto" || source == kind ||
           (source == "local" && kind != "cppreference");
}
void Index::add(const string &name, const string &kind, const string &signature, const string &doc,
                Json source, const Json &metadata) {
    auto origin = text(source, "kind");
    if (!accepts(origin) || !query.matches(name) ||
        (origin != "cppreference" && !arguments_match(query, signature)))
        return;
    if (results.size() >= 1000) {
        truncated = true;
        return;
    }
    if (origin != "cppreference" && origin != "api") {
        source["jump"] = citation::position(root / path(text(source, "file")), source);
        source["sha256"] = scanned_digest;
    }
    string evidence = origin == "api"            ? "api-snapshot"
                      : origin == "cppreference" ? "reference-page"
                                                 : "source-text";
    source["evidence"] = evidence;
    Json item = {{"qualified", name},
                 {"evidence", evidence},
                 {"name", unqualified(name)},
                 {"kind", kind},
                 {"source", origin},
                 {"signature", bounded(normalized(signature), 4096)},
                 {"documentation", bounded(doc, 8192)},
                 {"sources", Json::array({source})}};
    for (auto key : {"file", "line", "column", "url"})
        if (source.contains(key))
            item[key] = source.at(key);
    item.update(metadata);
    if (origin == "cppreference" && !query.arguments.empty()) {
        if (related.empty())
            note("reference-signature", "A reference page cannot verify a specific overload.");
        if (related.size() < static_cast<size_t>(request.limit))
            related.push_back(std::move(item));
        else
            truncated = true;
        return;
    }
    if (origin == "declaration" && metadata.contains("commentLine")) {
        Json comment = {{"kind", "comment"}, {"file", source.at("file")},
                        {"line", metadata.at("commentLine")}, {"endLine", metadata.at("commentEndLine")},
                        {"evidence", "source-text"}, {"sha256", scanned_digest}};
        comment["jump"] = citation::position(root / path(text(source, "file")), comment);
        item["sources"].push_back(std::move(comment));
    }
    for (auto &prior : results) {
        if (prior.at("qualified") != name)
            continue;
        if (rank(prior) == 3 && origin == "cppreference" &&
            prior.value("url", "") == item.value("url", ""))
            return;
        if (!same_location(prior, item))
            continue;
        if (origin == "api" && text(prior, "source") == "api") {
            // Same physical spelling and USR can be observed in independent
            // packages/modules. The API producer scopes identity by both.
            const auto differs = [&](const char *key) {
                auto first = text(prior, key), second = text(metadata, key);
                return !first.empty() && !second.empty() && first != second;
            };
            if (differs("package") || differs("module"))
                continue;
        }
        if (origin == "api" && prior.contains("usr") && metadata.contains("usr") &&
            prior.at("usr") != metadata.at("usr"))
            continue;
        if (rank(item) < rank(prior))
            std::swap(item, prior);
        for (auto &part : item.at("sources"))
            if (std::find(prior.at("sources").begin(), prior.at("sources").end(), part) ==
                prior.at("sources").end())
                prior["sources"].push_back(part);
        // Unstamped legacy snapshots can cite the declaration but cannot
        // establish that the stored comment is still current.
        if (origin == "declaration" && text(prior, "source") == "api" &&
            text(prior.at("sources").front(), "sourceStatus") == "unverified" && !doc.empty()) {
            prior["documentation"] = item.at("documentation");
            prior["documentationSource"] = "source-text";
        }
        for (auto field : {"signature", "documentation"})
            if (prior.at(field) == "")
                prior[field] = item.at(field);
        return;
    }
    results.push_back(std::move(item));
}

namespace {
int position(const Json &item, const string &key) {
    auto it = item.find(key);
    if (it == item.end() || !it->is_number_integer() || *it < 1 || *it > 100000000)
        return 0;
    return it->get<int>();
}
void api_index(Index &index, const Path &input, bool supplied, const Options &opt) {
    if (!index.accepts("api"))
        return;
    if (!fs::is_regular_file(input) || fs::is_symlink(input) ||
        fs::file_size(input) > 64u * 1024 * 1024) {
        if (supplied)
            fail("reference-api", "expected a regular API index of at most 64 MiB");
        return;
    }
    string body = read(input);
    auto source = reference::relative(index.root, input);
    auto doc = Json::parse(body, nullptr, false);
    if (!doc.is_object() || !doc.contains("symbols") || !doc.at("symbols").is_array() ||
        doc.at("symbols").size() > 250000) {
        if (supplied)
            fail("reference-api", "expected a cx doc api.json with a symbols array");
        index.note("reference-api", "Ignored an unrecognized API index at " + source);
        return;
    }
    auto digest = hash(body);
    citation::Snapshots sources(index, input);
    index.stats["apiIndexes"].push_back(
        {{"file", source}, {"sha256", digest}, {"symbols", doc.at("symbols").size()}});
    for (const auto &row : doc.at("symbols")) {
        auto name = text(row, "qualified");
        if (name.empty())
            name = text(row, "name");
        if (name.size() > 1024 || !index.query.matches(name))
            continue;
        auto package = text(row, "package");
        if (!opt.selector.empty() && package != opt.selector)
            continue;
        auto file = text(row, "sourcePath");
        if (file.empty())
            file = text(row, "file");
        if (file.empty())
            file = text(row, "label");
        if (file.empty())
            file = text(row, "source");
        auto signature = text(row, "signature");
        if (signature.empty())
            signature = text(row, "type");
        auto docstring = text(row, "comment");
        if (docstring.empty())
            docstring = text(row, "documentation");
        Json origin = {{"kind", "api"},
                       {"index", source},
                       {"sha256", digest},
                       {"anchor", text(row, "anchor")},
                       {"file", bounded(file, 1024)},
                       {"line", position(row, "line")},
                       {"column", position(row, "column")}};
        Json metadata = {
            {"package", package}, {"module", text(row, "module")}, {"usr", text(row, "usr")}};
        if (!sources.attach(origin, file, text(row, "sourceSha256"), supplied))
            continue;
        auto status = text(origin, "sourceStatus");
        metadata["sourceStatus"] = status;
        if (status != "matching" && status != "unverified")
            metadata["historical"] = true;
        if (text(doc, "analysis") == "clang-ast")
            origin["reportedAnalysis"] = "clang-ast";
        if (row.contains("exported") && row.at("exported").is_boolean())
            metadata["exported"] = row.at("exported");
        index.add(name, text(row, "kind"), signature, docstring, std::move(origin), metadata);
    }
}

bool is_markdown(const Path &file) {
    auto ext = lower(u8(file.extension()));
    return ext == ".md" || ext == ".mdx" || ext == ".markdown";
}
bool is_source(const Path &file) {
    static const std::set<string> types = {".cpp",  ".cc",  ".cxx", ".c++", ".h",   ".hpp",  ".hh",
                                           ".hxx",  ".h++", ".c",   ".ixx", ".mpp", ".cppm", ".ccm",
                                           ".cxxm", ".ipp", ".tpp", ".inl", ".inc"};
    return types.contains(lower(u8(file.extension())));
}
Path root_for(const Request &request) {
    if (!request.input.empty())
        return fs::absolute(path(request.input)).lexically_normal();
    auto base = fs::current_path();
    for (auto probe = base; !probe.empty(); probe = probe.parent_path()) {
        if (fs::is_regular_file(probe / "cx.toml") || fs::exists(probe / ".git"))
            return probe;
        if (probe == probe.parent_path())
            break;
    }
    return base;
}

void local_files(Index &index, const Options &opt, const Path &scope) {
    auto &req = index.request;
    auto single = fs::is_regular_file(scope) && scope.filename() != "cx.toml";
    bool api_only = single && scope.filename() == "api.json";
    if (!req.api.empty() || api_only) {
        auto target = req.api.empty() ? scope : fs::absolute(path(req.api)).lexically_normal();
        if (fs::is_directory(target))
            target /= "api.json";
        api_index(index, target, true, opt);
    } else if (!single && (!req.refresh || req.source == "api")) {
        for (auto label : {".cx/doc/api.json", "doc/api.json", "docs/api.json", "api.json"}) {
            auto file = index.root / label;
            if (fs::is_regular_file(file) && inside(index.root, file))
                api_index(index, file, false, opt);
        }
    }
    bool docs = index.accepts("markdown");
    bool code = index.accepts("declaration") || index.accepts("comment");
    if (api_only || (!docs && !code) || !opt.selector.empty())
        return;

    std::vector<Path> files;
    if (single)
        files.push_back(scope);
    else {
        static const std::set<string> skipped = {"build",
                                                 "out",
                                                 "target",
                                                 "bin",
                                                 "obj",
                                                 "node_modules",
                                                 "dist",
                                                 "vendor",
                                                 "third_party",
                                                 "__pycache__",
                                                 "CMakeFiles",
                                                 "cmake-build-debug",
                                                 "cmake-build-release"};
        std::error_code ec;
        size_t visited = 0;
        fs::recursive_directory_iterator it(index.root,
                                            fs::directory_options::skip_permission_denied, ec);
        for (fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
            if (ec || ++visited > 50000 || files.size() >= 6000) {
                index.truncated = true;
                break;
            }
            auto &file = it->path();
            auto leaf = u8(file.filename());
            if (leaf.starts_with('.') || skipped.contains(leaf) || it.depth() > 25 ||
                it->is_symlink(ec)) {
                it.disable_recursion_pending();
                continue;
            }
            if (it->is_regular_file(ec) &&
                ((docs && is_markdown(file)) || (code && is_source(file))))
                files.push_back(file);
        }
        std::sort(files.begin(), files.end());
    }
    size_t bytes = 0, scanned = 0;
    for (const Path &file : files) {
        std::error_code ec;
        auto n = fs::file_size(file, ec);
        if (ec || n > 4u * 1024 * 1024 || !inside(index.root, file)) {
            if (single)
                fail("reference-file", "expected a readable source file of at most 4 MiB");
            index.truncated = true;
            continue;
        }
        if (bytes + n > 96u * 1024 * 1024) {
            index.truncated = true;
            break;
        }
        bytes += n;
        auto body = read(file);
        ++scanned;
        auto leaf = index.query.leaf;
        if (leaf.starts_with("operator"))
            leaf = "operator";
        if (!body.contains(leaf) || body.contains('\0'))
            continue;
        auto name = reference::relative(index.root, file);
        index.scanned_digest = hash(body);
        if (is_markdown(file)) {
            if (docs)
                markdown(index, name, body);
        } else if (code)
            declarations(index, name, body);
    }
    index.stats["files"] = scanned;
    index.stats["bytes"] = bytes;
}

string mention(const Query &query, const string &line) {
    for (size_t at = 0; (at = line.find(query.leaf, at)) != string::npos; ++at) {
        auto end = at + query.leaf.size();
        if ((at && identifier(line[at - 1])) ||
            (end < line.size() && (identifier(line[end]) || line.substr(end, 2) == "::")))
            continue;
        auto start = at;
        while (start >= 2 && line.compare(start - 2, 2, "::") == 0) {
            start -= 2;
            while (start && identifier(line[start - 1]))
                --start;
        }
        auto full = line.substr(start, end - start);
        if (full.starts_with("::"))
            full.erase(0, 2);
        if (query.matches(full))
            return full;
    }
    return {};
}
} // namespace

void markdown(Index &index, const string &file, const string &content) {
    std::istringstream in(content);
    string line, heading, summary, label, fence;
    int number = 0, where = 0;
    auto flush = [&]() {
        if (!label.empty()) {
            if (summary.empty())
                summary = heading;
            index.add(
                label, "Documentation", "", summary,
                {{"kind", "markdown"}, {"file", file}, {"line", where}, {"heading", heading}});
        }
        label.clear();
        summary.clear();
    };
    while (std::getline(in, line)) {
        ++number;
        line = trim(line);
        if (line.starts_with(string(3, char(96))) || line.starts_with("~~~")) {
            if (fence.empty())
                fence = line.substr(0, 3);
            else if (line.starts_with(fence))
                fence.clear();
            continue;
        }
        if (!fence.empty())
            continue;
        if (line.starts_with('#')) {
            auto end = line.find_first_not_of('#');
            if (end != string::npos && space(line[end])) {
                flush();
                heading = bounded(trim(line.substr(end)), 512);
                label = mention(index.query, heading);
                where = number;
                continue;
            }
        }
        if (label.empty()) {
            label = mention(index.query, line);
            where = number;
        }
        if (!label.empty() && summary.size() < 1800) {
            if (!summary.empty())
                summary += '\n';
            summary += bounded(line, 1800);
        }
    }
    flush();
}

int lookup(const Request &request, const Options &opt) {
    auto query = parse_query(request.symbol);
    auto scope = root_for(request);
    if (fs::is_symlink(scope) || (!fs::is_directory(scope) && !fs::is_regular_file(scope)))
        fail("reference-path", "expected a directory or a regular file at " + u8(scope));
    Index index{request, query, fs::is_directory(scope) ? scope : scope.parent_path()};
    if (request.source != "cppreference")
        local_files(index, opt, scope);
    core::bundled(index, opt);
    core::annotate(index);
    bool standard =
        query.name == "std" || query.name.starts_with("std::") || query.name.starts_with('<');
    if (index.accepts("cppreference") &&
        (standard || index.results.empty() || request.source == "all" || !request.book.empty()))
        standard_library(index, opt.offline);
    auto &matches = index.results;
    std::stable_sort(matches.begin(), matches.end(), [](const Json &a, const Json &b) {
        auto key = [](const Json &item) {
            return std::tuple{rank(item),
                              text(item, "qualified"),
                              text(item, "file"),
                              item.value("line", 0),
                              item.value("column", 0),
                              text(item, "url")};
        };
        return key(a) < key(b);
    });
    // A Markdown cross-reference supplements a declaration. It must not turn
    // an unqualified mention into another candidate for overload resolution.
    std::set<string> names;
    size_t declarations = 0;
    for (auto &item : matches) {
        if (rank(item) == 2)
            continue;
        names.insert(text(item, "qualified"));
        ++declarations;
    }
    if (!declarations)
        for (auto &item : matches)
            names.insert(text(item, "qualified"));
    const bool found = !matches.empty(), ambiguous = names.size() > 1;
    string status = !found ? "not-found" : ambiguous ? "ambiguous" : "found";
    bool overloads = has_overloads(matches);
    auto count = matches.size();
    if (count > static_cast<size_t>(request.limit)) {
        matches.erase(matches.begin() + request.limit, matches.end());
        index.truncated = true;
    }
    Json result = {{"format", "cx-doc-reference/1"},
                   {"schema", 1},
                   {"command", "doc"},
                   {"action", "reference"},
                   {"query", request.symbol},
                   {"name", query.name},
                   {"root", u8(index.root)},
                   {"status", status},
                   {"ok", found},
                   {"exitCode", found ? 0 : 1},
                   {"ambiguous", ambiguous},
                   {"overloads", overloads},
                   {"candidates", names},
                   {"total", count},
                   {"truncated", index.truncated},
                   {"offline", opt.offline},
                   {"networkUsed", index.online},
                   {"compilerUsed", false},
                   {"related", std::move(index.related)},
                   {"refresh", request.refresh},
                   {"scan", index.stats},
                   {"diagnostics", index.notes},
                   {"matches", std::move(matches)}};
    if (!found)
        result["error"] = {{"code", "reference-missing"},
                           {"message", "No matching reference for " + request.symbol}};
    if (opt.json)
        std::cout << json_text(result);
    else {
        if (!found)
            std::cerr << "No matching reference for " << request.symbol << "\n";
        for (const auto &item : result.at("related"))
            std::cout << "Related page  " << normalized(text(item, "url")) << '\n';
        if (ambiguous)
            std::cout << "Several symbols match. Use a qualified name.\n";
        for (auto &item : result.at("matches")) {
            std::cout << normalized(text(item, "qualified")) << " [" << text(item, "source");
            if (!text(item, "sourceStatus").empty())
                std::cout << ", " << text(item, "sourceStatus");
            std::cout << "]\n";
            if (!text(item, "header").empty())
                std::cout << "  #include " << text(item, "header") << '\n';
            if (item.contains("coreReference")) {
                const auto &core = item.at("coreReference");
                std::cout << "  cxcore " << text(core, "version") << "; "
                     << text(core, "summaryOrigin") << "; "
                     << text(core, "signatureOrigin") << '\n';
                std::cout << "  #include " << text(core, "header") << '\n';
                if (text(item, "documentation") != text(core, "summary"))
                    std::cout << "  " << normalized(text(core, "summary")) << '\n';
            }
            for (auto key : {"signature", "documentation", "example"})
                if (!text(item, key).empty())
                    std::cout << "  " << normalized(text(item, key)) << '\n';
            std::set<string> locations;
            for (auto &source : item.at("sources")) {
                auto file = text(source, "file");
                if (!item.value("historical", false) && !file.empty() &&
                    locations.insert(file + ":" + std::to_string(source.value("line", 0))).second) {
                    std::cout << "  " << normalized(file);
                    if (source.value("line", 0))
                        std::cout << ":" << source.at("line").dump();
                    if (source.value("column", 0))
                        std::cout << ":" << source.at("column").dump();
                    std::cout << '\n';
                }
                if (!text(source, "htmlUri").empty())
                    std::cout << "  " << text(source, "htmlUri") << '\n';
                if (text(source, "kind") == "cppreference") {
                    auto &jump = source.at("jump");
                    if (text(jump, "kind") != "url") {
                        std::cout << "  " << text(jump, "uri");
                        if (!text(jump, "member").empty())
                            std::cout << "  " << text(jump, "member");
                        std::cout << '\n';
                    }
                }
                if (!text(source, "index").empty())
                    std::cout << "  " << normalized(text(source, "index")) << '\n';
                if (!text(source, "url").empty())
                    std::cout << "  " << normalized(text(source, "url")) << '\n';
            }
        }
        if (index.truncated)
            std::cerr << "Results are limited. Narrow the search using --path or a qualified symbol.\n";
        for (auto &item : index.notes)
            std::cerr << normalized(text(item, "message")) << '\n';
    }
    return found ? 0 : 1;
}
} // namespace cx::reference
