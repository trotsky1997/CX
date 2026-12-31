#include "native_cxc_profile.hpp"
#include <iostream>
#include "native_cpp2_profile.hpp"
#include "native_incremental_cache.hpp"
#include "native_production_facts.hpp"
#include "build_state.hpp"
#include "diagnostic.hpp"
#include "cpp2_compile_material.hpp"
#include "analyzer_compiler.hpp"
#include "analyzer_project.hpp"
#include "diagnostic_patterns.hpp"
#include "safety.hpp"
#include "output.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <sstream>
#include <syncstream>

namespace cx {
namespace {
const Json &field(const Json &object, const char *key) {
    static const Json empty;
    return object.is_object() && object.contains(key) ? object.at(key) : empty;
}
const Json &first(const Json &list) {
    static const Json empty;
    return list.is_array() && !list.empty() ? list.front() : empty;
}
string text(const Json &obj, const char *key) {
    auto &value = field(obj, key);
    return value.is_string() ? value.get<string>() : string();
}
int number(const Json &value, int fallback = 0) {
    if (value.is_number_integer() && value > 0 && value <= 0x7fffffff)
        return value.get<int>();
    return fallback;
}

string normal_uri(string uri, const Path &cwd) {
    // File locations are metadata. They never authorize reading a different
    // file, and the renderer does not load a path named by the compiler.
    if (uri.empty())
        return {};
    // GCC 17 uses literal file names for its relative and absolute paths.
    // Percent escapes have meaning only in an actual file URI.
    if (!uri.starts_with("file://"))
        return u8((cwd / path(uri)).lexically_normal());
    if (uri.starts_with("file://")) {
        uri.erase(0, 7);
#ifdef _WIN32
        if (uri.size() > 2 && uri[0] == '/' && uri[2] == ':')
            uri.erase(0, 1);
#endif
    }
    string value;
    for (size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            unsigned char c = 0;
            const char *start = uri.data() + i + 1;
            auto r = std::from_chars(start, start + 2, c, 16);
            if (r.ec == std::errc{} && r.ptr == start + 2) {
                if (c == 0)
                    return {};
                value += static_cast<char>(c);
                i += 2;
                continue;
            }
        }
        value += uri[i];
    }
    return u8((cwd / path(value)).lexically_normal());
}

// Retain positions and small annotated excerpts. Discard invocations,
// environment variables, complete source artifacts and unrelated headers.
Json position(const Json &physical, const Path &cwd) {
    auto &r = field(physical, "region");
    auto line = number(field(r, "startLine"));
    auto col = number(field(r, "startColumn"));
    auto source = normal_uri(text(field(physical, "artifactLocation"), "uri"), cwd);
    if (source.empty() || !line)
        return nullptr;
    Json p = {{"source", source}, {"line", line}, {"column", col}};
    if (number(field(r, "endColumn"))) {
        p["endLine"] = number(field(r, "endLine"), line);
        p["endColumn"] = number(field(r, "endColumn"));
    }
    auto &context = field(physical, "contextRegion");
    auto snippet = text(field(context, "snippet"), "text");
    auto start = number(field(context, "startLine"), line);
    if (!snippet.empty() && snippet.size() <= 16384 && start <= line) {
        std::istringstream lines(snippet);
        string s;
        while (start <= line && std::getline(lines, s)) {
            if (s.ends_with('\r'))
                s.pop_back();
            if (start++ == line && !s.empty() && s.size() <= 2048)
                p["excerpt"] = s;
        }
    }
    return p;
}

Json fixes(const Json &result, const Path &cwd, const string &source) {
    Json actions = Json::array();
    // A backend edit is a proposal. Even a syntactically valid spelling
    // substitution may silently select the wrong declaration.
    for (const auto &fix : field(result, "fixes")) {
        Json changes = Json::array();
        bool applicable = true;
        for (const auto &file : field(fix, "artifactChanges")) {
            auto name = normal_uri(text(field(file, "artifactLocation"), "uri"), cwd);
            if (name != source || name.empty()) {
                applicable = false;
                break;
            }
            for (const auto &replacement : field(file, "replacements")) {
                const auto &r = field(replacement, "deletedRegion");
                const auto &insert = field(field(replacement, "insertedContent"), "text");
                int from = number(field(r, "startLine")), col = number(field(r, "startColumn"));
                int last = number(field(r, "endLine"), from), end = number(field(r, "endColumn"));
                if (!from || !col || !end || from > last || (from == last && col > end) ||
                    !insert.is_string() || insert.get_ref<const string &>().size() > 2048 ||
                    changes.size() >= 12) {
                    applicable = false;
                    break;
                }
                changes.push_back({{"file", name},
                                   {"line", from},
                                   {"column", col},
                                   {"endLine", last},
                                   {"endColumn", end},
                                   {"replacement", insert}});
            }
        }
        if (applicable && !changes.empty() && actions.size() < 4)
            actions.push_back({{"title", text(field(fix, "description"), "text")},
                               {"applicability", "review"},
                               {"edits", std::move(changes)}});
    }
    return actions;
}

Json read_sarif(const Path &stream, const Path &cwd) {
    if (!fs::is_regular_file(stream) || fs::is_symlink(stream) ||
        fs::file_size(stream) > 8 * 1024 * 1024)
        return nullptr;
    // These files are from the same compiler invocation, never from stdout
    // of a program, a build script or a previously cached .sarif artifact.
    auto data = Json::parse(read(stream), nullptr, false);
    auto &run = first(field(data, "runs"));
    auto &results = field(run, "results");
    if (!results.is_array() || results.size() > 4096)
        return nullptr;
    Json rows = Json::array();
    for (const auto &result : results) {
        auto loc = position(field(first(field(result, "locations")), "physicalLocation"), cwd);
        auto message = text(field(result, "message"), "text");
        if (message.empty())
            continue;
        auto id = text(result, "ruleId");
        Json row{{"severity", text(result, "level")},
                 {"message", message.substr(0, 4096)},
                 {"code", id.starts_with("-W") ? id : "compiler"},
                 {"backendRule", id},
                 {"provenance", "sarif"}};
        if (!loc.is_null()) {
            row.update(loc);
            auto actions = fixes(result, cwd, row.at("source").get<string>());
            if (!actions.empty())
                row["actions"] = std::move(actions);
        }
        rows.push_back(std::move(row));
        // GCC represents overloads and failed constraints as related locations
        // but produces independent records for Strict notes. Normalize both.
        for (const auto &note : field(result, "relatedLocations")) {
            auto explanation = text(field(note, "message"), "text");
            if (explanation.empty())
                continue;
            auto site = position(field(note, "physicalLocation"), cwd);
            Json related{{"severity", "note"},
                         {"code", "compiler"},
                         {"message", explanation.substr(0, 2048)},
                         {"provenance", "sarif"}};
            if (site.is_object())
                related.update(site);
            rows.push_back(std::move(related));
        }
    }
    annotate_safety(rows);
    return rows;
}

int positive(std::string_view digits) {
    int value = 0;
    auto end = digits.data() + digits.size();
    auto result = std::from_chars(digits.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end && value > 0 ? value : 0;
}

string source_line(const Path &input, int n) {
    std::error_code ec;
    if (n < 1 || n > 1000000 || !fs::is_regular_file(input, ec) ||
        fs::file_size(input, ec) > 8 * 1024 * 1024)
        return {};
    std::ifstream in(input, std::ios::binary);
    string item;
    for (int i = 0; i < n; ++i)
        if (!std::getline(in, item))
            return {};
    if (item.ends_with('\r'))
        item.pop_back();
    return item.size() <= 2048 ? item : string{};
}

// Some GCC releases omit the template instantiation stack from SARIF. A
// project call in that stack is a place to start, not a cause inferred by
// proximity. Never join a call site to a different backend error.
void template_site(Json &rows, const string &raw, const Path &cwd, const Path &input) {
    Json *root = nullptr;
    for (auto &r : rows) {
        if (r.value("severity", "") != "note") {
            root = r.value("severity", "") == "error" ? &r : nullptr;
            continue;
        }
        if (!root || root->contains("frontendOrdinal") || text(*root, "source") == u8(input) ||
            text(r, "source") != u8(input))
            continue;
        auto msg = text(r, "message");
        if (!msg.starts_with("in instantiation of ") || !msg.ends_with("requested here"))
            continue;
        (*root)["instantiation"] = {{"source", u8(input)},
                                    {"line", r.at("line")},
                                    {"column", r.value("column", 0)},
                                    {"columnUnit", "byte"},
                                    {"provenance", "template-trace"}};
    }
    if (std::count_if(rows.begin(), rows.end(),
                      [](const Json &r) { return r.value("severity", "") == "error"; }) != 1 ||
        raw.size() > 4 * 1024 * 1024)
        return;
    auto primary = std::find_if(rows.begin(), rows.end(),
                                [](const Json &r) { return r.value("severity", "") == "error"; });
    if (primary == rows.end() || primary->contains("instantiation") ||
        !primary->contains("source") || path(primary->at("source").get<string>()) == input)
        return;
    std::istringstream stream(raw);
    string row;
    while (std::getline(stream, row)) {
        if (row.find(": error: ") != string::npos || row.find(": fatal error: ") != string::npos)
            break;
        auto tag = row.find("required from");
        if (tag == string::npos || row.size() > 8192)
            continue;
        auto loc = trim(row.substr(0, tag));
        if (!loc.ends_with(':'))
            continue;
        loc.pop_back();
        auto after = loc.rfind(':');
        if (!after || after == string::npos)
            continue;
        auto before = loc.rfind(':', after - 1);
        if (before == string::npos)
            continue;
        auto line = positive(std::string_view(loc).substr(before + 1, after - before - 1));
        auto column = positive(std::string_view(loc).substr(after + 1));
        if (line && column && (cwd / path(loc.substr(0, before))).lexically_normal() == input) {
            (*primary)["instantiation"] = {{"source", u8(input)},
                                           {"line", line},
                                           {"column", column},
                                           {"provenance", "template-trace"},
                                           {"excerpt", source_line(input, line)}};
        }
    }
}

// Use a separate, private stream for one frontend job. Compiler failures
// and compiler bugs must remain visible even if this extra output is missing.
struct Capture {
    Path file, facts;
    Strings command;
    string columns;
    Capture(const Compiler &cc, const Strings &args, const Path &input)
        : command(args), columns(cc.clang ? "byte" : "display") {
        for (const auto &arg : args)
            if (arg.starts_with("-fdiagnostics-column-"))
                columns = "backend";
        // Older GCC drivers record temporary -fdiagnostics-add-output paths
        // in DW_AT_producer and .GCC.command.line. Only the paired CXC
        // frontend excludes them. Never change an object's bytes for display.
        if (!cc.has_diagnostic_facts || cc.family != "cxc" || cc.compile_device_backend == "native" || cc.wasm || cc.clang ||
            std::any_of(args.begin(), args.end(), [](const string &arg) {
                return arg.starts_with("-fdiagnostics-") &&
                       (arg.contains("-output=") || arg.contains("-format="));
            }))
            return;
        // A thread processes one frontend at a time. A private directory
        // avoids polluting a watched project and amortizes mkdir on Windows.
        static thread_local Temp scratch;
        auto name = scratch.dir / (nonce() + ".sarif");
        if (u8(name).find_first_of(",\r\n") != string::npos)
            return;
        file = name;
        command.insert(command.begin(),
                       "-fdiagnostics-add-output=sarif:version=2.1,file=" + u8(file));
        if (cc.has_diagnostic_facts && input.extension() != ".c" &&
            std::none_of(args.begin(), args.end(),
                         [](auto &a) { return a.starts_with("-fcx-diagnostic-facts="); })) {
            facts = name;
            facts.replace_extension(".jsonl");
            command.insert(command.begin(), "-fcx-diagnostic-facts=" + u8(facts));
        }
    }
    ~Capture() {
        std::error_code ignored;
        if (!file.empty())
            fs::remove(file, ignored);
        if (!facts.empty())
            fs::remove(facts, ignored);
    }
    Json collect(const internal::ProcessResult &result, const Path &cwd, const Path &src) const {
        Json rows;
        if (!file.empty()) {
            try {
                rows = read_sarif(file, cwd);
            } catch (const std::exception &) {
                rows = nullptr;
            }
        }
        if (!rows.is_array() || rows.empty() ||
            (result.status && std::none_of(rows.begin(), rows.end(), [](const auto &r) {
                 return r.value("severity", "") == "error";
             }))) {
            rows = compiler_messages(result.err + "\n" + result.out);
            for (auto &r : rows) {
                if (r.contains("source"))
                    r["source"] = u8((cwd / path(r.at("source").get<string>())).lexically_normal());
                r["provenance"] = "compiler-text";
                if (r.contains("column"))
                    r["columnUnit"] = columns;
            }
        }
        if (!rows.empty()) {
            const auto origin = (cwd / src).lexically_normal();
            if (!facts.empty())
                join_diagnostic_facts(facts, cwd, origin, rows);
            template_site(rows, result.err, cwd, origin);
        }
        return rows;
    }
};
} // namespace

// A later spelling may be a different binding or be in a different
// branch. It only makes a suggested move more risky. It cannot establish
// a safety violation, authorize an edit, or change the backend diagnosis.
void describe_ownership(Json &records, const Path &input) {
    for (auto &row : records) {
        auto code = row.value("code", "");
        if ((code != "CX4007" && code != "CX4015") || text(row, "source") != u8(input) ||
            row.contains("generatedLocation"))
            continue;
        auto call = text(row, "excerpt");
        auto col = row.value("column", 0);
        if (col < 1 || call.empty())
            continue;
        string name;
        size_t start = 0;
        bool immutable = false;
        auto &arg = field(field(row, "operation"), "argument");
        if (arg.is_object()) {
            if (text(arg, "source") != u8(input) || arg.at("line") != row.at("line") ||
                arg.value("column", 0) < 1)
                continue;
            start = arg.at("column").get<size_t>() - 1;
            name = text(arg, "name");
            if (name.empty() || start >= call.size() || call.substr(start, name.size()) != name)
                continue;
            immutable = arg.value("const", false);
            row["callLocation"] = {{"file", u8(input)},
                                   {"line", row.at("line")},
                                   {"column", col},
                                   {"columnUnit", "byte"}};
            row["columnUnit"] = "byte";
            row["primaryRole"] = "argument";
        } else {
            // Limited fallback for an old frontend with only a call caret.
            auto paren = call.find('(');
            if (paren == string::npos ||
                !std::string_view(call).substr(0, paren).ends_with("push_back") ||
                call.find_first_of("\t\r\n") != string::npos ||
                std::any_of(call.begin(), call.end(), [](unsigned char c) { return c >= 128; }))
                continue;
            start = call.find_first_not_of(' ', paren + 1);
            if (start == string::npos)
                continue;
            size_t end = start;
            while (end < call.size() &&
                   (std::isalnum(static_cast<unsigned char>(call[end])) || call[end] == '_'))
                ++end;
            if (end == start || std::isdigit(static_cast<unsigned char>(call[start])) ||
                !trim(call.substr(end)).starts_with(')') || size_t(col - 1) > end ||
                size_t(col - 1) < call.find("push_back"))
                continue;
            name = call.substr(start, end - start);
            row["callLocation"] = {{"file", u8(input)},
                                   {"line", row.at("line")},
                                   {"column", col},
                                   {"columnUnit", row.value("columnUnit", "backend")}};
            row["columnUnit"] = "display";
            row["primaryRole"] = "argumentSpelling";
        }
        row["column"] = start + 1;
        row["endLine"] = row.at("line");
        row["endColumn"] = start + name.size() + 1;
        row["argument"] = name;
        if (code != "CX4007")
            continue;
        row["title"] = "push_back would copy '" + name + "', a std::unique_ptr";
        row["explanation"] = "This overload copies the element. A std::unique_ptr has one owner.";
        if (immutable)
            continue;
        auto at = row.at("line").get<int>();
        std::error_code ec;
        if (at <= 0 || at > 1000000 || fs::file_size(input, ec) > 8 * 1024 * 1024)
            continue;
        std::ifstream file(input, std::ios::binary);
        string s;
        for (int n = 1; n <= at && file; ++n)
            std::getline(file, s);
        if (s.ends_with('\r'))
            s.pop_back();
        if (!file || s != call)
            continue;
        for (int n = at + 1; n <= at + 12 && std::getline(file, s); ++n) {
            if (s.ends_with('\r'))
                s.pop_back();
            if (s.size() > 2048 || s.contains('\t') ||
                std::any_of(s.begin(), s.end(), [](unsigned char c) { return c >= 128; }))
                break;
            auto boundary = s.find_first_of("{}#\"'\\");
            boundary = std::min({boundary, s.find("/*"), s.find("//")});
            auto tokens = std::string_view(s).substr(0, boundary);
            auto ident = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
            auto pos = tokens.find(name);
            while (pos != string::npos) {
                auto next = pos + name.size();
                if ((!pos || (!ident(tokens[pos - 1]) && tokens[pos - 1] != '.' &&
                              tokens[pos - 1] != '>' && tokens[pos - 1] != ':')) &&
                    (next == tokens.size() || !ident(tokens[next])))
                    break;
                pos = tokens.find(name, next);
            }
            if (pos == string::npos) {
                if (boundary != string::npos &&
                    !std::string_view(s).substr(boundary).starts_with("//"))
                    break;
                continue;
            }
            row["related"].push_back({{"source", u8(input)},
                                      {"line", n},
                                      {"column", pos + 1},
                                      {"endColumn", pos + name.size() + 1},
                                      {"endLine", n},
                                      {"columnUnit", "display"},
                                      {"role", "possibleLaterUse"},
                                      {"provenance", "spelling"},
                                      {"excerpt", s},
                                      {"message", "The same name appears again here."}});
            row["suggestions"] = Json::array({"Check the later use of '" + name +
                                              "' before moving it. If the container should own it, "
                                              "read through the stored owner after insertion."});
            break;
        }
    }
}

[[noreturn]] void fail_source(const string &kind, const string &message, const Path &input,
                              const Path &cwd, const Options *options) {
    internal::Failure failure(kind, message);
    try {
        auto rows = compiler_messages(message);
        auto file = (cwd / input).lexically_normal();
        for (auto &row : rows) {
            auto name = text(row, "source");
            if (name.empty())
                continue;
            auto where = (cwd / path(name)).lexically_normal();
            row["source"] = u8(where);
            row["provenance"] = kind == "cppfront" ? "cppfront" : "compiler-text";
            if (where == file)
                row["excerpt"] = source_line(file, row.value("line", 0));
        }
        if (options)
            remap_cpp2_diagnostics(*options, rows);
        auto records = diagnostic_rows(kind, message, std::move(rows));
        for (auto &row : records)
            if (kind == "compiler")
                row["stage"] = "preprocess";
        describe_locations(records);
        failure.diagnostics = std::move(records);
    } catch (const std::exception &) {
        // Never replace the original frontend failure with a formatting failure.
    }
    throw failure;
}

string compile_source(const Compiler &cc, const Path &project, const Path &cwd, const Path &source,
                      const Strings &args, const string &action, Json &records,
                      const Options &opt, const DiagnosticPatternPolicy *policy, Json *compile_facts) {
    Capture output(cc, args, source);
    std::unique_ptr<Temp> material;
    Path report;
    std::optional<string> source_text;
    if (compile_facts && (opt.compile_facts || opt.analyzer_collect_semantic)) {
        *compile_facts = {{"status", "unsupported"}, {"directory", u8(cwd)}, {"compilerSource", u8((cwd / source).lexically_normal())}};
        const auto local_source = (cwd / source).lexically_normal();
        if (fs::is_regular_file(local_source) && fs::file_size(local_source) <= 16u * 1024u * 1024u) {
            source_text = read(local_source); (*compile_facts)["sourceText"] = *source_text;
        }
        if (opt.compile_facts && cc.family == "cxc" && cc.compile_device_backend == "native") {
            material = std::make_unique<Temp>();
            report = material->dir / "compile-facts.json";
            output.command.push_back("--emit-compile-facts=" + u8(report));
        }
    }
    std::unique_ptr<Temp> production_material;
    Path typed_file,impact_file,diagnostic_file,production_object;
    std::optional<int> production_edition;
    std::optional<Json> typed_report,impact_report,diagnostic_report;
    const auto production_source=(cwd/source).lexically_normal();
    std::map<string,string> production_imports;
    if(opt.typed_facts || opt.diagnostic_facts || opt.impact_facts) {
        if(!compile_facts || !native_cxc_sdk(cc) || opt.compile_facts || opt.analyzer_collect_semantic)
            fail("facts","Native production facts require a distinct actual Native compile action");
        const auto out=std::find(output.command.begin(),output.command.end(),"-o");
        production_edition=native_edition_argument(output.command);
        if(!production_edition || out==output.command.end() || out+1==output.command.end() ||
           std::count(output.command.begin(),output.command.end(),"-o")!=1)
            fail("facts","missing selected Native production facts edition or object");
        production_object=(cwd/path(*(out+1))).lexically_normal();
        if(production_object.extension()!=".o")fail("facts","Native production facts require an object compile");
        for(const auto& argument:output.command)if(argument.starts_with("--module-import=")){
            const auto mapping=argument.substr(string("--module-import=").size());
            const auto separator=mapping.find('=');
            if(separator==string::npos || separator==0 || separator+1==mapping.size() ||
               !production_imports.emplace(mapping.substr(0,separator),mapping.substr(separator+1)).second)
                fail("facts","invalid explicit Native module mapping");
        }
        *compile_facts=Json::object();
        production_material=std::make_unique<Temp>();
        if(opt.impact_facts) {
            if(opt.typed_facts || opt.execution_mode!="ordinary-native" || opt.bootstrap_stage!="S40" ||
               !production_imports.empty() || native_strict_request(opt))
                fail("impact-facts","compact impact requires an ordinary non-module bootstrap unit");
            impact_file=production_object;
            impact_file.replace_extension(".impact.json");
            if(fs::is_symlink(impact_file)||fs::exists(impact_file))
                fail("impact-facts","Native bootstrap impact file already exists");
            output.command.push_back("--impact-facts="+u8(impact_file));
        }
        if(opt.typed_facts){
            typed_file=production_material->dir/"typed.json";
            output.command.push_back("--typed-facts="+u8(typed_file));
        }
        if(opt.diagnostic_facts){
            if(opt.execution_mode=="ordinary-native" && opt.bootstrap_stage=="S40") {
                // The DAG transaction owns this sidecar. It publishes the
                // actual compiler bytes and the object in one generation.
                diagnostic_file=production_object;
                diagnostic_file.replace_extension(".diagnostics.json");
                if(fs::is_symlink(diagnostic_file) || fs::exists(diagnostic_file))
                    fail("diagnostic-facts","Native bootstrap diagnostic file already exists");
            } else diagnostic_file=production_material->dir/"diagnostics.json";
            output.command.push_back("--diagnostic-facts="+u8(diagnostic_file));
        }
    }
    // The built-in Cpp2 frontend sees the original physical source and
    // emits its own accepted facts in the same actual compiler transaction.
    std::unique_ptr<Temp> cpp2_material;
    Path cpp2_file,cpp2_object,cpp2_sidecar,cpp2_depfile,cpp2_dep_sidecar;
    std::optional<int> cpp2_edition;
    std::optional<std::uintmax_t> cpp2_extent;
    std::optional<Json> cpp2_report,cpp2_dependencies;
    string cpp2_bytes,cpp2_dep_bytes;
    if(native_cpp2_source(production_source)) {
        if(!compile_facts || !native_cxc_sdk(cc) || !native_cpp2_capability(cc.native_sdk_discovery) ||
           std::ranges::find(output.command,"-x")!=output.command.end() ||
           std::ranges::find(output.command,"-fsyntax-only")!=output.command.end())
            fail("cpp2","built-in Cpp2 requires the original source and actual Native object compile");
        const auto out=std::find(output.command.begin(),output.command.end(),"-o");
        cpp2_edition=native_edition_argument(output.command);
        cpp2_extent=native_cpp2_source_extent(production_source);
        if(!cpp2_edition||!cpp2_extent||out==output.command.end()||out+1==output.command.end()||
           std::count(output.command.begin(),output.command.end(),"-o")!=1)
            fail("cpp2","missing built-in Cpp2 source extent, edition or object");
        cpp2_object=(cwd/path(*(out+1))).lexically_normal();
        if(cpp2_object.extension()!=".o")fail("cpp2","built-in Cpp2 requires an object product");
        cpp2_material=std::make_unique<Temp>();
        cpp2_file=cpp2_material->dir/"cpp2.json";
        output.command.push_back("--cpp2-facts="+u8(cpp2_file));
        fs::remove(cpp2_object);
        if(native_strict_request(opt)) {
            cpp2_sidecar=native_cpp2_sidecar(cpp2_object);
            cpp2_dep_sidecar=native_cpp2_dependency_sidecar(cpp2_object);
            fs::remove(cpp2_sidecar);fs::remove(cpp2_dep_sidecar);
            cpp2_depfile=cpp2_material->dir/"cpp2-dependencies.json";
            output.command.push_back("--dependency-facts="+u8(cpp2_depfile));
        }
    }
    Path native_object,native_report,native_sidecar;
    std::unique_ptr<Temp> native_evidence;
    std::optional<int> native_compilation_edition;
    if(native_strict_request(opt)) {
        if(!native_cxc_sdk(cc))fail("safety","Native ABI/symbol safety requires CXCfronted");
        const auto out=std::find(output.command.begin(),output.command.end(),"-o");
        if(out==output.command.end() || out+1==output.command.end() ||
           std::count(output.command.begin(),output.command.end(),"-o")!=1 ||
           std::ranges::find(output.command,"--strict")==output.command.end())
            fail("safety","missing Native ABI/symbol compile output or Strict selection");
        native_object=(cwd/path(*(out+1))).lexically_normal();
        if(native_object.extension()!=".o")fail("safety","Native ABI/symbol compile requires a generated object output");
        native_compilation_edition=native_edition_argument(output.command);
        if(!native_compilation_edition)fail("safety","missing or conflicting canonical CXCfronted C++ edition");
        native_sidecar=native_runtime_strict_sidecar(native_object);
        fs::remove(native_object);fs::remove(native_sidecar);
        native_evidence=std::make_unique<Temp>();
        native_report=native_evidence->dir/"native-safety.jsonl";
        output.command.push_back("--safety-report="+u8(native_report));
    }
    auto result = run_process(cc.exe, output.command, cwd);
    if(cpp2_material) {
        const auto cleanup=[&] {
            fs::remove(cpp2_object);
            if(!native_sidecar.empty())fs::remove(native_sidecar);
            if(!cpp2_sidecar.empty())fs::remove(cpp2_sidecar);
            if(!cpp2_dep_sidecar.empty())fs::remove(cpp2_dep_sidecar);
        };
        if(result.status) {
            cleanup();
            if(fs::exists(cpp2_file)||(!cpp2_depfile.empty()&&fs::exists(cpp2_depfile)))
                fail("cpp2","rejected CXCfronted Cpp2 compile unexpectedly published accepted facts");
        } else {
            const auto extent=native_cpp2_source_extent(production_source);
            std::error_code ec;
            const bool object_ok=fs::is_regular_file(cpp2_object,ec)&&!ec&&!fs::is_symlink(cpp2_object,ec)&&!ec;
            const auto object_bytes=object_ok?fs::file_size(cpp2_object,ec):0;
            if(extent&&extent==cpp2_extent&&object_ok&&!ec&&fs::is_regular_file(cpp2_file)&&
               !fs::is_symlink(cpp2_file)&&fs::file_size(cpp2_file)<=native_cpp2_report_limit) {
                cpp2_bytes=read(cpp2_file);
                cpp2_report=native_cpp2_report(cpp2_bytes,cwd,production_source,cpp2_object,
                    *cpp2_edition,native_strict_request(opt),*extent,object_bytes);
            }
            if(cpp2_report&&!cpp2_depfile.empty()&&fs::is_regular_file(cpp2_depfile)&&
               !fs::is_symlink(cpp2_depfile)&&fs::file_size(cpp2_depfile)<=4*1024*1024) {
                cpp2_dep_bytes=read(cpp2_depfile);
                auto deps=native_tu_dependency_report(cpp2_dep_bytes,production_source,*cpp2_edition);
                if(deps&&native_cpp2_dependency_matches(deps->report,production_source,*extent)&&
                   native_tu_dependency_object_matches(deps->report,cpp2_object,object_bytes,"strict")) {
                    // Same current input identity as the real producer's raw
                    // original-source dependency. No generated file substitute.
                    auto current=native_incremental_content(production_source);
                    if(current&&deps->observed_inputs.size()==1&&*current==deps->observed_inputs.front())
                        cpp2_dependencies=std::move(deps->report);
                }
            }
            if(!cpp2_report||(!cpp2_depfile.empty()&&!cpp2_dependencies)) {
                cleanup();
                fail("cpp2","missing, malformed or contradictory original-source Native Cpp2 facts");
            }
        }
    }
    if(production_material) {
        const auto read_report=[](const Path& file){
            if(!fs::is_symlink(file) && fs::is_regular_file(file) &&
               fs::file_size(file)<=native_production_facts_limit)return read(file);
            return string{};
        };
        const auto invalid=[&](const string& kind,const string& message){
            fs::remove(production_object);
            if(!native_sidecar.empty())fs::remove(native_sidecar);
            fail(kind,message+(result.status?": "+trim(result.err+"\n"+result.out):""));
        };
        if(opt.diagnostic_facts){
            diagnostic_report=native_diagnostic_facts(read_report(diagnostic_file),cwd,
                                                      production_source,result.status==0);
            if(!diagnostic_report)
                invalid("diagnostic-facts","missing, malformed or contradictory CXCfronted diagnostic facts");
        }
        if(opt.impact_facts && !result.status) {
            impact_report=native_impact_facts(read_report(impact_file),cwd,production_source,*production_edition);
            if(!impact_report)invalid("impact-facts","missing, malformed or contradictory Native impact report");
        } else if(opt.impact_facts && fs::exists(impact_file))
            invalid("impact-facts","a rejected compile published an accepted impact report");
        if(opt.typed_facts && !result.status){
            typed_report=native_typed_facts(read_report(typed_file),cwd,production_source,
                                            *production_edition,native_strict_request(opt),production_imports);
            if(!typed_report)
                invalid("typed-facts","missing, malformed or contradictory CXCfronted typed facts");
        }else if(opt.typed_facts && fs::exists(typed_file))
            invalid("typed-facts","rejected CXCfronted compile unexpectedly published accepted typed facts");
    }
    if(native_evidence) {
        string bytes;
        if(fs::is_regular_file(native_report) && !fs::is_symlink(native_report) &&
           fs::file_size(native_report)<=1024*1024) bytes=read(native_report);
        auto evidence=native_runtime_strict_evidence(bytes,*native_compilation_edition);
        const bool accepted=evidence && evidence->at("summary").at("accepted").get<bool>();
        // The producer validates the actual serialized native object. Tie
        // its byte count to the fresh regular file before admitting it.
        // No independent ABI/relocation algorithm or hash is invented here.
        bool materialized=false;
        if(!result.status && accepted) {
            std::error_code ec;
            if(fs::is_regular_file(native_object,ec) && !ec &&
               !fs::is_symlink(native_object,ec) && !ec) {
                const auto bytes_on_disk=fs::file_size(native_object,ec);
                materialized=!ec && bytes_on_disk==evidence->at("summary").at("objectBytes").get<std::uintmax_t>();
            }
        }
        if(result.status || !accepted || !materialized) {
            fs::remove(native_object);
            fs::remove(native_sidecar);
            auto detail=result.status ? trim(result.err+"\n"+result.out) :
                accepted ? string("generated object does not match verified CXCfronted objectBytes") :
                string("missing, malformed, unsafe or unsupported CXCfronted report");
            internal::Failure error("safety","Native ABI/symbol Strict rejected "+u8(source)+": "+detail);
            // Only a well-formed rejected report from a failing invocation can
            // supply structured diagnostics. Missing or contradictory reports
            // remain a failed compile, with no made-up typed observations.
            if(result.status && evidence && !accepted) {
                error.evidence={{"nativeSafety",*evidence}};
                error.diagnostics=Json::array();
                for(const auto& d:evidence->at("diagnostics"))
                    error.diagnostics.push_back({{"severity","error"},{"code",d.at("code")},
                        {"source",d.at("file")},{"line",d.at("line")},{"column",d.at("column")},
                        {"message",d.at("message")},{"unsupported",d.at("unsupported")},
                        {"origin","CXCfronted"}});
            }
            if(diagnostic_report && result.status) {
                if(!error.evidence.is_object())error.evidence=Json::object();
                error.evidence["nativeDiagnosticFacts"]=*diagnostic_report;
                error.diagnostics=native_production_diagnostics(*diagnostic_report);
            }
            throw error;
        }
        try {write(native_sidecar,bytes);}
        catch (...) {fs::remove(native_object);fs::remove(native_sidecar);throw;}
    }
    if(production_material && !result.status) {
        if(impact_report)(*compile_facts)["impactFacts"]=std::move(*impact_report);
        if(typed_report)(*compile_facts)["typedFacts"]=*typed_report;
        if(diagnostic_report)(*compile_facts)["diagnosticFacts"]=*diagnostic_report;
    }
    if(cpp2_report && !result.status) {
        (*compile_facts)["nativeCpp2"]=*cpp2_report;
        if(cpp2_dependencies)(*compile_facts)["nativeCpp2Dependencies"]=*cpp2_dependencies;
        if(!cpp2_sidecar.empty()) {
            try {
                write(cpp2_sidecar,cpp2_bytes);
                write(cpp2_dep_sidecar,cpp2_dep_bytes);
            } catch(...) {
                fs::remove(cpp2_object);fs::remove(native_sidecar);
                fs::remove(cpp2_sidecar);fs::remove(cpp2_dep_sidecar);throw;
            }
        }
    }
    if (!result.status && material) {
        constexpr std::uintmax_t max_report_bytes = 32 * 1024 * 1024;
        if (!fs::is_regular_file(report) || fs::file_size(report) > max_report_bytes)
            fail("compile-facts", "compiler did not produce a bounded LowIR report for " + u8(source));
        auto data = Json::parse(read(report), nullptr, false);
        if (!data.is_object() || data.value("factsSchema", string{}) != "cxc.lowir-facts.v1")
            fail("compile-facts", "compiler returned an unsupported LowIR report for " + u8(source));
        *compile_facts = {{"status", "collected"}, {"directory", u8(cwd)}, {"compilerSource", u8((cwd / source).lexically_normal())}, {"report", std::move(data)}};
        if (source_text) (*compile_facts)["sourceText"] = std::move(*source_text);
    }
    if (!result.status && compile_facts && opt.analyzer_collect_semantic) {
        Json semantic;
        const auto configured_compiler = opt.project_analyzer.value("compiler", string{});
        const auto device = opt.project_analyzer.value("compileDevice", string("cpu"));
        try {
            if (configured_compiler.empty()) semantic = collect_analyzer_semantics(cc, cwd, source, args, device);
            else {
                auto executable = path(configured_compiler);
                if (executable.is_relative()) executable = path(opt.project_analyzer.value("directory", u8(project))) / executable;
                semantic = collect_analyzer_semantics(analyzer_semantic_invocation(executable.lexically_normal(), args, cwd, source, device));
            }
        } catch (const std::exception& error) {
            semantic = {{"status", "unsupported"}, {"compilerExecuted", nullptr}, {"executionStatus", "unknown"}, {"reason", "native-semantic-collection-unavailable"}, {"detail", error.what()}};
        }
        if (semantic.value("status", string{}) == "collected") {
            if (compile_facts->contains("sourceText") && compile_facts->at("sourceText") != semantic.at("sourceText")) {
                semantic["status"] = "stale"; semantic["reason"] = "source-changed-between-compile-and-semantic-collection"; semantic.erase("report"); (*compile_facts)["status"] = "stale"; compile_facts->erase("report");
            } else if (!compile_facts->contains("report")) {
                (*compile_facts)["status"] = "collected"; (*compile_facts)["report"] = semantic.at("report"); (*compile_facts)["sourceText"] = semantic.at("sourceText");
            }
        }
        (*compile_facts)["semantic"] = std::move(semantic);
        if (compile_facts->at("semantic").value("status", string{}) == "collected") (*compile_facts)["inputMaterials"] = analyzer_observed_inputs(project, compile_facts->at("semantic").at("report"), cwd);
    }
    if(diagnostic_report) {
        records=native_production_diagnostics(*diagnostic_report);
        if(policy)apply_diagnostic_pattern_policy(records,*policy);
        if(result.status){
            internal::Failure failure("compiler",action+" failed (exit "+std::to_string(result.status)+")\n"+
                                      trim(result.err+"\n"+result.out));
            failure.evidence={{"nativeDiagnosticFacts",*diagnostic_report}};
            failure.diagnostics=std::move(records);
            throw failure;
        }
        if(verbose || records.empty())std::osyncstream(std::cerr)<<result.err;
        else if(!opt.json)print_diagnostics(records);
        return result.err;
    }
    if (!result.status && result.err.empty())
        return {};
    string details = action + " failed (exit " + std::to_string(result.status) + ")\n" +
                     trim(result.err + "\n" + result.out);
    try {
        records = output.collect(result, cwd, source);
        auto absolute = (cwd / source).lexically_normal();
        for (auto &record : records) {
            auto name = text(record, "source");
            if (!name.empty() && path(name) == absolute && !record.contains("excerpt"))
                record["excerpt"] = source_line(absolute, record.value("line", 0));
            if (!name.empty() && !inside(project, path(name)))
                record.erase("excerpt");
            if (record.contains("instantiation")) {
                auto &site = record["instantiation"];
                if (text(site, "source") == u8(absolute) && inside(project, absolute))
                    site["excerpt"] = source_line(absolute, site.value("line", 0));
            }
        }
        if (!records.empty())
            remap_cpp2_diagnostics(opt, records);
        records = diagnostic_rows("compiler", result.err, std::move(records));
        for (auto &r : records) {
            int at = r.value("line", 0);
            if (at > 1 && r.value("code", "") == "CX4013" &&
                r.value("primaryRole", "") == "detectedAt" && text(r, "source") == u8(absolute) &&
                !r.contains("generatedLocation") && inside(project, absolute)) {
                auto previous = source_line(absolute, at - 1);
                if (!trim(previous).empty())
                    r["related"].push_back({{"role", "context"},
                                            {"source", u8(absolute)},
                                            {"message", "Previous line"},
                                            {"line", at - 1},
                                            {"locationPrecision", "line"},
                                            {"excerpt", previous}});
            }
        }
        if (inside(project, absolute))
            describe_ownership(records, absolute);
        describe_locations(records);
    } catch (const std::exception &) {
        // Decoding a diagnostic can never convert a failure to success.
        records = nullptr;
    }
    if (policy)
        apply_diagnostic_pattern_policy(records, *policy);
    if (result.status) {
        internal::Failure failure("compiler", details);
        failure.diagnostics = std::move(records);
        throw failure;
    }
    if (verbose || records.empty())
        std::osyncstream(std::cerr) << result.err;
    else if (!opt.json)
        print_diagnostics(records);
    return result.err;
}
void publish_compile_facts(const Path& root, const Options& opt, Json& summary) {
    if (!opt.compile_facts && !opt.analyzer_collect_semantic && opt.project_analyzer.empty()) return;
    Json units = Json::array();
    for (const auto& unit : summary.value("units", Json::array())) {
        if (!unit.is_object()) continue;
        auto entry = unit.value("compileFacts", Json{{"status","unsupported"}});
        entry["source"] = unit.value("source",string{});
        entry["package"] = unit.value("package",string{});
        for (const char* field : {"arguments", "directory", "generatedSource", "frontend", "language", "originalSource", "sourceMap", "dependencies", "generatedInputs", "inputs", "imports", "module", "interface", "partition"}) if (unit.contains(field)) entry[field] = unit.at(field);
        append_cpp2_compile_materials(root, entry);
        units.push_back(std::move(entry));
    }
    auto file = artifact_root(root) / "compile_facts.json";
    Json collection{{"format","cx-compile-facts/1"},{"context",analyzer_collection_context(root,opt,summary)},{"units",std::move(units)}};
    write(file,collection.dump(2)+"\n");
    summary["compileFactsFile"] = u8(file);
    if (!opt.json) std::cerr << "Compile facts  " << u8(file) << "\n";
    publish_project_analyzer(root,opt,summary,collection);
}
} // namespace cx
