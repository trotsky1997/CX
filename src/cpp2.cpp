#include "cppfront.hpp"
#include "diagnostic.hpp"
#include <algorithm>
#include <charconv>
#include <sstream>

namespace cx {
namespace {
// cppfront recognizes literal quoted includes ending in .h2". Stage them
// with collision-free names and let cppfront lower them to .h / .hpp. This
// pass does not expand macros or try to be the downstream preprocessor.
struct LineReader {
    string closing;
    string tokens(const string &line) {
        string result;
        for (size_t i = 0; i < line.size();) {
            if (!closing.empty()) {
                auto end = line.find(closing, i);
                if (end == string::npos)
                    break;
                i = end + closing.size();
                closing.clear();
                result += ' ';
                continue;
            }
            auto text = std::string_view(line).substr(i);
            if (text.starts_with("//"))
                break;
            if (text.starts_with("/*")) {
                closing = "*/";
                i += 2;
                continue;
            }
            if (text.starts_with("R\"")) {
                auto open = text.find('(');
                if (open >= 2 && open <= 18) {
                    closing = ")" + string(text.substr(2, open - 2)) + "\"";
                    result += 'R';
                    i += open + 1;
                    continue;
                }
            }
            char c = line[i++];
            result += c;
            if (c == '"' || c == '\'') {
                while (i < line.size()) {
                    char next = line[i++];
                    result += next;
                    if (next == c)
                        break;
                    if (next == '\\' && i < line.size())
                        result += line[i++];
                }
            }
        }
        return trim(result);
    }
};

enum class ModuleLine { none, global, named };

// The global fragment can use tabs or comments between its tokens. Keep
// contextual identifiers such as "module_name" and "module_type" intact.
ModuleLine module_line(const string &tokens) {
    std::istringstream words(tokens);
    string first, next;
    words >> first;
    bool exporting = first == "export";
    if (exporting)
        words >> first;
    if (!exporting && first == "module;")
        return words >> next ? ModuleLine::none : ModuleLine::global;
    if (first != "module" || !(words >> next))
        return ModuleLine::none;
    if (!exporting && next == ";")
        return words >> next ? ModuleLine::none : ModuleLine::global;
    return ModuleLine::named;
}

string literal_include(const string &tokens) {
    if (!tokens.starts_with('#'))
        return {};
    auto rest = trim(tokens.substr(1));
    if (!rest.starts_with("include"))
        return {};
    auto literal = trim(rest.substr(7));
    if (literal.size() < 3 || literal.front() != '"' || literal.back() != '"' ||
        literal.find('"', 1) != literal.size() - 1)
        return {};
    return literal.substr(1, literal.size() - 2);
}

string filename(const Path &file) {
    auto name = u8(file);
    if (name.find_first_of("\"\r\n\\") != string::npos)
        fail("cppfront", "path cannot be represented in a C++ include: " + name);
    return name;
}

string replace_text(string data, const string &from, const string &to) {
    size_t i = 0;
    while ((i = data.find(from, i)) != string::npos) {
        data.replace(i, from.size(), to);
        i += to.size();
    }
    return data;
}

// local() resolves links. Require the selected cache path to remain exactly
// the requested one even when an alias happens to point back into the cache.
Path product(const Path &dir, const string &name) {
    auto wanted = dir / path(name);
    if (fs::is_symlink(wanted) || local(dir, name, "cppfront product") != wanted)
        fail("path", "unsafe cppfront product " + u8(wanted));
    return wanted;
}

Path map_file(const Path &file) {
    return product(file.parent_path(), u8(file.filename()) + ".cxmap");
}

unsigned number(std::string_view value, const Path &name) {
    unsigned result{};
    auto end = value.data() + value.size();
    auto parsed = std::from_chars(value.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !result)
        fail("cppfront", "invalid Cpp2 line number in " + u8(name));
    return result;
}

// In an interface consisting of C++ directives and a Cpp2 header, the
// translator emits cpp2util.h only in the header. Its first inclusion
// inside an export block would attach library declarations to the named
// module. Load it after the user's global includes but before the module
// declaration. Give synthetic lines no source location.
void module_support(string &code, string &table, const Path &path, const Strings &flags) {
    LineReader reader;
    size_t pos = 0, line_no = 1;
    while (pos < code.size()) {
        auto end = code.find('\n', pos);
        auto tokens = reader.tokens(code.substr(pos, end - pos));
        if (module_line(tokens) == ModuleLine::named)
            break;
        if (end == string::npos)
            return;
        pos = end + 1;
        ++line_no;
    }
    if (pos == code.size())
        return;
    string support;
    for (const auto &flag : flags) {
        if (flag == "-fno-exceptions")
            support += "#define CPP2_NO_EXCEPTIONS Yes\n";
        if (flag == "-fno-rtti")
            support += "#define CPP2_NO_RTTI Yes\n";
    }
    support += "#include <cpp2util.h>\n";
    code.insert(pos, support);
    size_t extra = std::count(support.begin(), support.end(), '\n');
    std::istringstream rows(table);
    string row;
    table.clear();
    while (std::getline(rows, row)) {
        auto tab = row.find('\t');
        if (tab == string::npos)
            fail("cppfront", "malformed Cpp2 source map " + u8(path));
        size_t generated = number(std::string_view(row).substr(0, tab), path);
        if (generated >= line_no)
            generated += extra;
        table += std::to_string(generated) + row.substr(tab) + "\n";
    }
}

struct Input {
    Path source, output, definitions;
    string original, staged, name, digest;
    bool global_fragment = false;
    Strings headers;

    Cpp2SourceMap mapping(const Path &file) const {
        Cpp2SourceMap map{source, digest, {}};
        auto table = map_file(file);
        std::istringstream rows(read(table));
        auto code = read(file);
        const size_t limit = std::count(code.begin(), code.end(), '\n') +
                             (!code.empty() && code.back() != '\n');
        const size_t count = std::count(staged.begin(), staged.end(), '\n');
        unsigned last = 0;
        string row;
        while (std::getline(rows, row)) {
            auto tab = row.find('\t');
            if (tab == string::npos)
                fail("cppfront", "malformed Cpp2 source map for " + original);
            std::string_view view(row);
            auto output_line = number(view.substr(0, tab), table);
            auto source_line = number(view.substr(tab + 1), table);
            // The module preamble was inserted after transcription.
            if (output_line <= last || output_line + size_t(global_fragment) > limit ||
                source_line > count)
                fail("cppfront", "out-of-range Cpp2 source map for " + original);
            last = output_line;
            map.lines.emplace_hint(map.lines.end(), output_line + unsigned(global_fragment),
                                   source_line);
        }
        return map;
    }
};

struct Translation {
    Path root, directory, program, include;
    std::vector<Path> search;
    Strings flags;
    bool pure, force;
    std::map<Path, Input> inputs;
    Json reports = Json::array();
    bool hit = true;

    Path resolve(const Path &from, const string &name) const {
        auto relative = path(name);
        if (relative.has_root_path() || name.contains('\\') || name.contains(':'))
            fail("path", "Cpp2 headers need relative forward-slash paths: " + name);
        auto dirs = search;
        dirs.insert(dirs.begin(), from.parent_path());
        for (const auto &dir : dirs) {
            auto file = (dir / relative).lexically_normal();
            if (!fs::is_regular_file(file))
                continue;
            auto support = file.parent_path() == include && (file.filename() == "cpp2regex.h2" ||
                                                             file.filename() == "cpp2taylor.h2");
            if ((!support && !inside(root, file)) || fs::is_symlink(file) ||
                fs::canonical(file) != file)
                fail("path", "Cpp2 header outside its package or symlinked: " + u8(file));
            return file;
        }
        fail("cppfront", "missing Cpp2 header " + name + " included by " + u8(from));
    }

    const Input &collect(const Path &file, size_t depth = 0) {
        if (auto previous = inputs.find(file); previous != inputs.end())
            return previous->second;
        if (depth > 128)
            fail("cppfront", "Cpp2 header nesting exceeds 128 levels at " + u8(file));
        auto &input = inputs[file];
        input.source = file;
        input.original = filename(file);
        auto logical = file.lexically_relative(root);
        auto suffix = file.extension() == ".h2" ? ".h" : ".cpp";
        input.name = "cx2_" + hash(u8(logical)).substr(0, 24) + suffix;
        input.output = product(directory, input.name);
        if (pure && file.extension() == ".h2")
            input.definitions = product(directory, input.name + "pp");
        auto source = read(file);
        input.digest = hash(source);
        if (source.starts_with("\xef\xbb\xbf"))
            source.erase(0, 3);
        if (source.contains('\0'))
            fail("cppfront", "NUL byte in " + input.original);
        std::istringstream lines(source);
        LineReader reader;
        string line;
        bool first = true;
        while (std::getline(lines, line)) {
            if (line.ends_with('\r'))
                line.pop_back();
            auto tokens = reader.tokens(line);
            auto literal = literal_include(tokens);
            if (literal.ends_with(".h2")) {
                auto &child = collect(resolve(file, literal), depth + 1);
                input.headers.push_back(child.name);
                line = "#include \"" + child.name + "2\"";
            } else if (!literal.empty() && file.extension() == ".h2") {
                // A nested header's local C++ include belongs to that header's
                // directory, not the root source or the generated directory.
                auto adjacent = file.parent_path() / path(literal);
                if (fs::is_regular_file(adjacent))
                    line = "#include \"" + filename(adjacent.lexically_normal()) + "\"";
            }
            if (first && !tokens.empty()) {
                first = false;
                if (!pure && file.extension() == ".cpp2") {
                    // Upstream emits cpp2util.h before the first Cpp1 line.
                    // A global module fragment must precede that include.
                    auto directive = module_line(tokens);
                    input.global_fragment = directive != ModuleLine::none;
                    if (directive == ModuleLine::global)
                        line.clear();
                }
            }
            input.staged += line + '\n';
        }
        return input;
    }

    void lower(const Input &input) const {
        // Both filenames are stable ASCII aliases. No user-controlled path
        // can become a flag. A separate private cwd also contains cppfront's
        // auxiliary files, including its automatically created shell script.
        Temp stage;
        auto source = input.name + "2";
        write(stage.dir / source, input.staged);
        auto args = flags;
        args.insert(args.end(), {"-output", input.name, source});
        auto r = run_process(program, args, stage.dir);
        if (r.status) {
            auto text = replace_text(r.err + r.out, source, input.original);
            fail_source("cppfront", "translating " + input.original + " failed (status " +
                                        std::to_string(r.status) + ")\n" + trim(text),
                        input.source, root);
        }
        auto script = stage.dir / "cpp2_post_build.sh";
        if (fs::is_regular_file(script) && fs::file_size(script))
            fail("cppfront", "generated post-build scripts are not executed: " + input.original);
        auto publish = [&](const Path &dest) {
            auto file = stage.dir / dest.filename();
            if (fs::is_symlink(file) || !fs::is_regular_file(file))
                fail("cppfront",
                     "missing generated " + u8(dest.filename()) + " for " + input.original);
            auto table = map_file(file);
            if (!fs::is_regular_file(table) || fs::is_symlink(table))
                fail("cppfront", "missing CX Cpp2 source map for " + input.original);
            auto code = read(file);
            auto original = "\"" + input.original + "\"";
            code = replace_text(std::move(code), "\"" + source + "\"", original);
            auto rows = read(table);
            if (input.global_fragment) {
                if (!input.headers.empty())
                    module_support(code, rows, table, flags);
                code.insert(0, "module;\n");
            }
            // Cppfront 0.8.2 writes the definitions separately under -pure-cpp2.
            // Its .hpp files chain nested definitions. The .cpp entry still
            // needs to pull in the direct ones after all declarations.
            if (pure && input.source.extension() == ".cpp2")
                for (const auto &header : input.headers)
                    code += "\n#include \"" + header + "pp\"\n";
            write(dest, code);
            write(map_file(dest), rows);
        };
        publish(input.output);
        if (!input.definitions.empty())
            publish(input.definitions);
    }

    Json build(const Input &input, const string &tool) {
        auto key = hash(Json::array({"cppfront-lower/3", input.original, input.digest,
                                     hash(input.staged), input.global_fragment, flags, tool})
                            .dump());
        auto receipt = product(directory, input.name + ".json");
        std::vector<Path> products{input.output, map_file(input.output)};
        if (!input.definitions.empty()) {
            products.push_back(input.definitions);
            products.push_back(map_file(input.definitions));
        }
        for (const auto &product : products)
            if (fs::is_symlink(product) || (fs::exists(product) && !fs::is_regular_file(product)))
                fail("path", "unsafe cppfront product " + u8(product));
        Json prior;
        if (!force && fs::is_regular_file(receipt) && !fs::is_symlink(receipt) &&
            fs::file_size(receipt) < 65536)
            prior = Json::parse(read(receipt), nullptr, false);
        bool cached = prior.is_object() && prior.contains("key") && prior.at("key") == key;
        Json outputs = Json::object();
        for (const auto &file : products) {
            auto name = u8(file.filename());
            if (cached && fs::is_regular_file(file) && prior.contains(name)) {
                outputs[name] = file_hash(file);
                cached = prior.at(name) == outputs.at(name);
            } else
                cached = false;
        }
        if (!cached) {
            hit = false;
            cerr << "Cppfront  " << u8(input.source.lexically_relative(root)) << "\n";
            lower(input);
            for (const auto &file : products)
                outputs[u8(file.filename())] = file_hash(file);
            outputs["key"] = key;
            write(receipt, outputs.dump() + "\n");
        }
        if (file_hash(input.source) != input.digest)
            fail("stale", "Cpp2 input changed during translation: " + input.original);
        Json result = {{"source", input.original},
                       {"sourceSha256", input.digest},
                       {"generated", u8(input.output)},
                       {"generatedSha256", outputs.at(input.name)},
                       {"sourceMap", u8(map_file(input.output))},
                       {"sourceMapSha256", outputs.at(input.name + ".cxmap")},
                       {"generatedLineOffset", unsigned(input.global_fragment)},
                       {"key", key},
                       {"cached", cached}};
        if (!input.definitions.empty()) {
            result["definitions"] = u8(input.definitions);
            result["definitionsSha256"] = outputs.at(input.name + "pp");
            result["definitionsMap"] = u8(map_file(input.definitions));
            result["definitionsMapSha256"] = outputs.at(input.name + "pp.cxmap");
        }
        return result;
    }
};
} // namespace

std::shared_ptr<Cpp2Translation> Cppfront::translate(const Path &root, const Path &base,
                                                     const Node &node, const Path &source,
                                                     const Path &cwd, const Strings &flags,
                                                     bool force) {
    if (node.cfg.at("cpp").get<int>() < 20)
        fail("cppfront", "Cpp2 needs C++20 or later");
    auto config = node.cfg.value("cppfront", Json::object());
    auto data = inspect(root, config, true);
    bool pure = config.value("mode", "mixed") == "pure";
    bool strict = std::any_of(flags.begin(), flags.end(),
                              [](const string &arg) {
                                  return arg == "-fcx-safety=strict" ||
                                         arg == "-fcx-safety=verified";
                              });
    if (!strict)
        fail("safety", "CX Cpp2 requires a Strict or Verified CXC invocation");
    Strings options{"-quiet", "-format-colon-errors", "-cx-map"};
    if (pure)
        options.emplace_back("-pure-cpp2");
    // -pure-cpp2 otherwise asks for std.compat, which is not a CX module.
    if (pure || config.value("includeStd", false))
        options.emplace_back("-include-std");
    std::vector<Path> search;
    for (size_t i = 0; i < flags.size(); ++i) {
        auto &arg = flags[i];
        if (arg == "-fno-exceptions" || arg == "-fno-rtti")
            options.push_back(arg);
        else if ((arg == "-I" || arg == "-isystem") && i + 1 < flags.size())
            search.push_back((cwd / path(flags[++i])).lexically_normal());
        else if (arg.starts_with("-I") && arg.size() > 2)
            search.push_back((cwd / path(arg.substr(2))).lexically_normal());
    }
    auto scope = node.cfg.contains("native") ? root : node.dir;
    search.insert(search.end(), {scope / "include", scope / "src", include});
    Strings names;
    for (const auto &folder : search)
        names.push_back(u8(folder.lexically_relative(root)));
    auto id = hash(Json::array({node.id, names, options}).dump()).substr(0, 16);
    auto destination = product(product(base, "cpp2"), id);
    fs::create_directories(destination);
    Translation pipeline{scope, destination, executable, include, search, options, pure, force, {}};
    auto &entry = pipeline.collect(source);
    auto translation = std::make_shared<Cpp2Translation>();
    Json keys = Json::array();
    for (const auto &[_, input] : pipeline.inputs) {
        auto report = pipeline.build(input, data.at("sha256").get<string>());
        keys.push_back(Json::array({report.at("key"), report.at("generatedSha256"),
                                    report.value("definitionsSha256", "")}));
        translation->locations.emplace(input.output, input.mapping(input.output));
        if (!input.definitions.empty())
            translation->locations.emplace(input.definitions, input.mapping(input.definitions));
        pipeline.reports.push_back(std::move(report));
    }
    translation->source = source;
    translation->include = include;
    translation->generated = entry.output;
    if (!entry.definitions.empty()) {
        // Standalone cx check header.h2 must check both halves of a pure header.
        auto wrapper = product(destination, entry.name + ".cpp");
        auto code = "#include \"" + entry.name + "\"\n#include \"" + entry.name + "pp\"\n";
        if (!fs::is_regular_file(wrapper) || read(wrapper) != code)
            write(wrapper, code);
        translation->generated = wrapper;
    }
    translation->key = hash(keys.dump());
    data["sourceSha256"] = entry.digest;
    data["generatedSha256"] = file_hash(translation->generated);
    data["cached"] = pipeline.hit;
    data["key"] = translation->key;
    data["flags"] = options;
    data["lineDirectives"] = false;
    data["sourceMapFormat"] = "cx.cpp2.lines/1";
    data["mode"] = pure ? "pure" : "mixed";
    data["inputs"] = std::move(pipeline.reports);
    translation->data = std::move(data);
    return translation;
}
} // namespace cx
