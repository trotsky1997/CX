#include "cx.hpp"
#include <cctype>
#include <iostream>
#include <algorithm>
#include <sstream>

namespace cx {
namespace {
string escape(const string &s) {
    string out;
    for (char c : s)
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
        }
    return out;
}
string slug(const string &source) {
    string s;
    for (unsigned char c : source)
        s += std::isalnum(c) ? static_cast<char>(std::tolower(c)) : '-';
    return s;
}
bool doc_file(const Path &f) {
    return f.extension() == ".cpp2" || f.extension() == ".h2" || f.extension() == ".cppm" ||
           f.extension() == ".cpp" || f.extension() == ".ixx" || f.extension() == ".hpp" ||
           f.extension() == ".h" || f.extension() == ".md";
}
std::vector<Path> docs(const Path &dir) {
    std::vector<Path> files;
    auto keep = [&](const Path &p) {
        if (!fs::is_symlink(p) && fs::is_regular_file(p) && inside(dir, p) && doc_file(p))
            files.push_back(p);
    };
    keep(dir / "README.md");
    for (auto sub : {"docs", "src"}) {
        auto base = dir / sub;
        if (!fs::is_directory(base) || fs::is_symlink(base))
            continue;
        for (auto &entry : fs::recursive_directory_iterator(base))
            keep(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}
struct Example {
    string label, source, body;
    int line;
};
std::vector<Example> snippets(const Path &dir) {
    std::vector<Example> examples;
    for (auto &f : docs(dir)) {
        std::istringstream lines(read(f));
        int line = 0, begin = 0;
        string body, text;
        while (std::getline(lines, text)) {
            ++line;
            if (f.extension() != ".md") {
                text = trim(text);
                if (!text.starts_with("///"))
                    continue;
                text = text.substr(3);
                if (text.starts_with(" "))
                    text.erase(0, 1);
            }
            auto marker = trim(text);
            if (!begin) {
                if (marker == "```cpp test" || marker == "```c++ test")
                    begin = line;
            } else if (marker == "```") {
                auto rel = u8(f.lexically_relative(dir));
                if (trim(body).empty())
                    fail("doc", "empty test block in " + rel);
                auto id = "doc-" + slug(u8(f.stem())).substr(0, 30) + "-" +
                          hash(rel + ":" + std::to_string(begin)).substr(0, 9);
                examples.push_back({id, rel, body, begin + 1});
                begin = 0;
                body.clear();
            } else
                body += text + "\n";
        }
        if (begin)
            fail("doc", "unclosed test block in " + u8(f));
    }
    return examples;
}
string page_start() {
    return R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline'">
<title>CX · API reference</title><style>
[hidden]{display:none!important}*{box-sizing:border-box}body{margin:0;color:#182e38;background:#f6f8f8;font:16px/1.62 system-ui,sans-serif}
a{color:#006e68;text-decoration:none}a:hover{text-decoration:underline}code,pre,.mono{font-family:ui-monospace,'DejaVu Sans Mono',monospace}
header{background:#102f3c;color:white}header>div,.layout{max-width:1120px;padding:0 30px;margin:auto}
header>div{height:68px;display:flex;gap:24px;align-items:center}header strong{font:700 26px monospace;letter-spacing:-2px;color:#7be2c4}
header a{color:#bdeede;font-size:14px}header span{margin-right:auto;color:#deeaea;font-size:15px}
.layout{display:grid;grid-template-columns:248px minmax(0,1fr);gap:52px}
aside{position:sticky;top:0;align-self:start;padding-top:42px;max-height:100vh;overflow-y:auto}
input{font:inherit;width:100%;border:1px solid #b6cecb;background:white;padding:10px 13px;border-radius:7px}
input:focus{outline:3px solid #55bea8}nav a{display:block;padding:5px 0;font:14px/1.65 monospace;overflow-wrap:anywhere}
h1{font-size:clamp(32px,4.5vw,52px);line-height:1.1;letter-spacing:-1.8px;margin:10px 0 14px}
h2{font-size:25px;letter-spacing:-.5px;margin:38px 0 14px}
h3{font-size:19px;letter-spacing:-.4px;overflow-wrap:anywhere;line-height:1.35;margin:10px 0 12px}
h4,.label{color:#43706f;font-size:11px;letter-spacing:1.4px;font-weight:720;text-transform:uppercase}
h4{margin:26px 0 8px}.meta{font-size:14px;color:#52707b;overflow-wrap:anywhere}.tag{font-size:12px;padding:3px 9px;background:#d5f4e8;color:#075f4e;border-radius:5px;font-weight:600}
main{padding:42px 0 90px;min-width:0}article{padding:22px 24px;background:white;border:1px solid #dae5e5;border-radius:12px;margin:14px 0;scroll-margin:24px}
article:target{border-color:#00816c;box-shadow:0 0 0 2px #a3e6d8}
pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#102f3c;color:#ecf8f6;padding:16px 18px;border-radius:7px;overflow:auto;font-size:14px;line-height:1.6}
p{margin:12px 0;white-space:pre-wrap;overflow-wrap:anywhere}small{color:#57717d}footer{border-top:1px solid #cedbde;padding-top:18px;margin-top:42px;font-size:13px;color:#57717d}
@media(max-width:740px){header>div,.layout{padding:0 16px;gap:14px}.layout{display:block}aside{padding-top:20px;position:static;max-height:none}nav{display:none}main{padding-top:26px}article{padding:16px}header a{font-size:12px}header span{font-size:13px}}
</style></head><body><header><div><strong>CX</strong><span>API reference</span><a href="README.md">Markdown</a><a href="api.json">JSON</a></div></header>
<div class="layout"><aside><input type="search" id="q" placeholder="Filter symbols…" aria-label="Filter symbols and examples"><nav>
)HTML";
}
} // namespace
std::map<string, string> documentation_tests(const Path &dir) {
    std::map<string, string> result;
    for (auto &s : snippets(dir))
        result[s.label] = s.body;
    return result;
}
namespace {
Json api_index(const Json &api) {
    Json result = Json::object();
    for (auto &pkg : api.at("packages"))
        for (auto &mod : pkg.at("modules")) {
            auto key = Json::array({pkg.at("name"), mod}).dump();
            result[key] = {{"kind", "Module"}, {"qualified", mod}, {"module", mod}};
        }
    for (auto &sym : api.at("symbols")) {
        auto key = Json::array({sym.at("package"), sym.at("module"), sym.at("qualified"),
                                sym.at("kind"), sym.at("usr")})
                       .dump();
        Json facts = Json::object();
        for (auto field : {"kind", "module", "qualified", "type", "layout", "constant",
                           "constraint", "attributes", "constexpr", "signature"})
            if (sym.contains(field))
                facts[field] = sym.at(field);
        result[key] = std::move(facts);
    }
    return result;
}
Json read_api(const Plan &plan, const string &name) {
    auto input = path(name);
    if (fs::is_directory(input))
        input /= "api.json";
    Json api;
    if (fs::is_regular_file(input)) {
        if (fs::is_symlink(input) || fs::file_size(input) > 64 * 1024 * 1024)
            fail("api", "invalid baseline file");
        api = Json::parse(read(input));
    } else
        api = load_snapshot(plan.root, "api/" + name);
    if (!api.is_object() || api.value("schema", 0) != 1 || !api.contains("surfaceSha256"))
        fail("api",
             "expected a named API snapshot or a cx doc api.json generated with layout support");
    if (api.at("surfaceSha256") != hash(api_index(api).dump()))
        fail("api", "baseline surface digest mismatch");
    return api;
}
Json api_changes(const Json &old, const Json &now) {
    if (old.at("private") != now.at("private") || old.at("target") != now.at("target") ||
        old.at("compiler").at("version") != now.at("compiler").at("version"))
        fail("api",
             "use the same target, Clang version and public/private selection for both sides");
    auto selection = [](const Json &api) {
        std::map<string, string> result;
        for (auto &pkg : api.at("packages"))
            result[pkg.at("id").get<string>()] = pkg.at("name").get<string>();
        return result;
    };
    if (selection(old) != selection(now))
        fail("api", "package selection changed");
    auto a = api_index(old), b = api_index(now);
    Json changes = Json::array();
    int breaking = 0, review = 0;
    auto note = [&](const Json &entry, const string &state, const string &reason,
                    const Json &fields = Json::array()) {
        if (state == "breaking")
            ++breaking;
        if (state == "review")
            ++review;
        changes.push_back({{"name", entry.at("qualified")},
                           {"kind", entry.at("kind")},
                           {"module", entry.at("module")},
                           {"state", state},
                           {"reason", reason},
                           {"fields", fields}});
    };
    std::set<string> names;
    for (auto &[key, entry] : a.items()) {
        names.insert(Json::array({entry.at("module"), entry.at("qualified")}).dump());
        if (!b.contains(key)) {
            note(entry, "breaking", "removed declaration or changed overload identity");
            continue;
        }
        if (b.at(key) == entry)
            continue;
        const auto &current = b.at(key);
        Json fields = Json::array();
        bool incompatible = false;
        for (auto field :
             {"type", "layout", "constant", "constraint", "attributes", "constexpr", "signature"}) {
            auto before = entry.value(field, Json(nullptr)),
                 after = current.value(field, Json(nullptr));
            if (before == after)
                continue;
            fields.push_back({{"field", field}, {"before", before}, {"after", after}});
            if (string(field) == "layout" || string(field) == "type" ||
                (string(field) == "constexpr" && before == true && after != true))
                incompatible = true;
        }
        note(entry, incompatible ? "breaking" : "review",
             incompatible ? "type, layout or constexpr guarantee changed"
                          : "review declaration, constraint, attributes or value",
             fields);
    }
    for (auto &[key, entry] : b.items())
        if (!a.contains(key)) {
            bool overload =
                names.contains(Json::array({entry.at("module"), entry.at("qualified")}).dump());
            note(entry, overload ? "review" : "added",
                 overload ? "additional declaration may affect overload resolution"
                          : "new declaration");
        }
    return {{"format", "cx-api-diff/1"},
            {"baseline", old.at("surfaceSha256")},
            {"candidate", now.at("surfaceSha256")},
            {"changes", changes},
            {"breaking", breaking},
            {"review", review},
            {"unchanged", changes.empty()},
            {"scope", "selected module exports and concrete record layouts. No proof of binary "
                      "compatibility, runtime behavior or downstream resolution"}};
}
} // namespace
int documentation(const Plan &plan, const Options &opts, const Json &report) {
    Path output =
        opts.out.empty() ? plan.root / ".cx/doc" : fs::absolute(path(opts.out)).lexically_normal();
    if (fs::is_symlink(output) || output == plan.root)
        fail("doc", "choose a dedicated documentation directory");

    Json symbols = Json::array(), examples = Json::array(), packages = Json::array();
    std::set<string> selected(plan.roots.begin(), plan.roots.end()), seen;
    for (const auto &id : plan.roots) {
        const auto &node = plan.nodes.at(id);
        packages.push_back({{"id", id},
                            {"name", node.cfg.at("name")},
                            {"version", node.cfg.at("version")},
                            {"modules", node.cfg.value("exports", Strings{})}});
        auto add = [&](const string &label, const string &source, const string &code, int line) {
            auto key = node.alias + "/" + label;
            auto &tests = report.at("examples");
            auto status = tests.contains(key)
                              ? (tests.at(key).at("status") == 0 ? "passed" : "failed")
                              : "not run";
            examples.push_back({{"id", key},
                                {"package", id},
                                {"source", source},
                                {"line", line},
                                {"status", status},
                                {"code", code}});
        };
        for (auto &s : snippets(node.dir))
            add(s.label, s.source, s.body, s.line);
        auto dir = node.dir / "examples";
        if (fs::is_directory(dir) && !fs::is_symlink(dir))
            for (const auto &file : fs::recursive_directory_iterator(dir)) {
                auto p = file.path();
                if (!file.is_regular_file() || fs::is_symlink(file.path()) ||
                    !inside(node.dir, p) ||
                    (p.extension() != ".cpp" && p.extension() != ".cpp2" &&
                     p.extension() != ".cc" && p.extension() != ".cxx"))
                    continue;
                add(u8(p.stem()), u8(p.lexically_relative(node.dir)), read(p), 1);
            }
    }
    for (auto row : report.at("symbols")) {
        string pkg = row.at("package"), mod = row.at("module");
        if (!selected.contains(pkg) || row.at("kind") == "Namespace" || row.at("kind") == "ParmVar")
            continue;
        auto exports = plan.nodes.at(pkg).cfg.value("exports", Strings{});
        if (!opts.include_tests &&
            (!row.at("exported").get<bool>() ||
             std::find(exports.begin(), exports.end(), mod) == exports.end()))
            continue;
        auto key = Json::array({pkg, mod, row.at("usr"), row.at("qualified")}).dump();
        if (!seen.insert(key).second)
            continue;
        // Keep the inspected bytes bound to the row without storing a host
        // absolute path. Source hashes do not participate in the API surface.
        const auto source = row.at("source").get<string>();
        const auto file = path(source);
        if (file.is_absolute() && inside(plan.root, file)) {
            row["sourcePath"] = u8(file.lexically_relative(plan.root));
            row["sourceSha256"] = report.at("files").at(source);
        }
        row.erase("source");
        if (!opts.include_tests && row.contains("layout"))
            for (auto &field : row.at("layout").at("fields"))
                if (!field.value("public", true)) {
                    field["typeSha256"] = hash(field.at("type").dump());
                    field.erase("type");
                    field.erase("name");
                }
        row["anchor"] = "s-" + hash(key).substr(0, 14);
        symbols.push_back(row);
    }
    std::sort(examples.begin(), examples.end(),
              [](const Json &a, const Json &b) { return a.at("id") < b.at("id"); });
    string name =
        packages.size() == 1 ? packages[0].at("name").get<string>() : u8(plan.root.filename());
    size_t passed = 0, failed = 0;
    for (const auto &ex : examples) {
        if (ex.at("status") == "passed")
            ++passed;
        else if (ex.at("status") == "failed")
            ++failed;
    }
    const bool incomplete = opts.doc_test && passed != examples.size();
    Json api = {{"schema", 1},
                {"packages", packages},
                {"target", plan.target.id},
                {"compiler", report.at("compiler")},
                {"symbols", symbols},
                {"examples", examples},
                {"passed", passed},
                {"failed", failed},
                {"notRun", examples.size() - passed - failed},
                {"private", opts.include_tests}};
    api["analysis"] = "clang-ast";
    api["surfaceSha256"] = hash(api_index(api).dump());
    bool incompatible = false;
    if (!opts.baseline.empty()) {
        auto delta = api_changes(read_api(plan, opts.baseline), api);
        incompatible = delta.at("breaking") != 0;
        std::cerr << "     API  " << delta.at("breaking").dump() << " breaking, " << delta.at("review").dump()
             << " for review\n";
        if (opts.api_check) {
            *opts.api_check = {{"comparison", delta},
                               {"files", report.at("files")},
                               {"compiler", report.at("compiler")}};
            return incompatible ? 1 : 0;
        }
        api["comparison"] = std::move(delta);
    }
    if (!opts.save.empty() && !incomplete && !(opts.deny_breaking && incompatible)) {
        if (opts.save == opts.baseline)
            fail("api", "keep the original baseline. Choose a new name for this snapshot");
        auto record = api;
        record.erase("comparison");
        save_snapshot(plan.root, "api/" + opts.save, record);
    }
    string md = "# " + name + " · API reference\n\n";
    string top = page_start(), content = "<main><div class=\"label\">" + escape(plan.target.id) +
                                         " · Clang " +
                                         escape(report.at("compiler").at("version").get<string>()) +
                                         "</div><h1>" + escape(name) + "</h1>";
    string stats =
        std::to_string(packages.size()) + (packages.size() == 1 ? " package · " : " packages · ") +
        std::to_string(symbols.size()) + (symbols.size() == 1 ? " symbol · " : " symbols · ") +
        (examples.empty() ? "No examples"
         : !opts.doc_test ? std::to_string(examples.size()) + " examples not run"
                          : std::to_string(passed) + " of " + std::to_string(examples.size()) +
                                " examples passed");
    content += "<div class=\"meta\">" + stats + "</div>";
    md += stats + "\n\n";
    string section;
    if (api.contains("comparison")) {
        const auto &delta = api.at("comparison");
        content += "<h2>Changes from baseline</h2><article><p>" +
                   escape(delta.at("scope").get<string>()) + "</p>";
        md += "## Changes from baseline\n\n" + delta.at("scope").get<string>() + "\n\n";
        if (delta.at("unchanged") == true) {
            content += "<p>No changes detected.</p>";
            md += "No changes detected.\n\n";
        }
        for (auto &item : delta.at("changes")) {
            auto label = item.at("state").get<string>() + " · " + item.at("name").get<string>() +
                         " · " + item.at("reason").get<string>();
            content += "<p>" + escape(label) + "</p>";
            md += "- " + escape(label) + "\n";
        }
        content += "</article>";
        md += "\n";
    }
    for (auto &s : symbols) {
        string mod = s.at("module"), full = s.at("qualified"), kind = s.at("kind"),
               anchor = s.at("anchor");
        auto group = mod.empty() ? s.at("package").get<string>() : mod;
        if (section != group) {
            section = group;
            top += "<h4>" + escape(group) + "</h4>";
            content += "<h2>" + escape(group) + "</h2>";
            md += "## " + group + "\n\n";
        }
        string pos = s.at("label").get<string>() + ":" + s.at("line").dump();
        string comment = s.value("comment", ""),
               type = trim(s.value("signature", s.at("type").get<string>()));
        if (kind == "FunctionTemplate")
            kind = "Function template";
        top += "<a data-to=\"" + anchor + "\" href=\"#" + anchor + "\">" + escape(full) + "</a>";
        content += "<article id=\"" + anchor + "\"><div class=\"label\">" + escape(kind) +
                   "</div><h3 class=\"mono\">" + escape(full) + "</h3>";
        if (!type.empty())
            content += "<pre>" + escape(type) + "</pre>";
        if (s.contains("layout")) {
            const auto &layout = s.at("layout");
            auto summary = layout.at("sizeBytes").dump() + " bytes · alignment " +
                           layout.at("alignmentBytes").dump();
            content += "<p class=\"mono\">" + summary + "</p>";
            if (!type.empty())
                type += "\n";
            type += summary;
            for (auto &field : layout.at("fields"))
                if (field.contains("name")) {
                    auto value = field.at("name").get<string>() + " · offset " +
                                 field.at("offsetBits").dump() + " bits";
                    content += "<small>" + escape(value) + "</small><br>";
                    type += "\n" + value;
                }
        }
        if (!comment.empty())
            content += "<p>" + escape(comment) + "</p>";
        content += "<small>" + escape(pos) + "</small></article>";
        md += "### `" + full + "`\n\n" + (type.empty() ? "" : "`" + type + "`\n\n") +
              escape(comment) + "\n\n" + "Source · `" + pos + "`\n\n";
    }
    if (symbols.empty())
        content += "<p>No public module declarations in this selection.</p>";
    if (!examples.empty()) {
        top += "<h4>Examples</h4>";
        content += "<h2>Examples</h2>";
        md += "## Examples\n\n";
        size_t n = 0;
        for (auto &e : examples) {
            auto id = "e-" + std::to_string(++n),
                 label = e.at("source").get<string>() + ":" + e.at("line").dump();
            string code = e.at("code"), status = e.at("status");
            top += "<a data-to=\"" + id + "\" href=\"#" + id + "\">" + escape(label) + "</a>";
            content += "<article id=\"" + id + "\"><span class=\"tag\">" + status + "</span><h3>" +
                       escape(label) + "</h3><pre>" + escape(code) + "</pre></article>";
            md += "### " + label + " · " + status + "\n\n````cpp\n" + code + "\n````\n\n";
        }
    }
    string html =
        top + "</nav></aside>" + content +
        R"HTML(<p hidden id="empty">No matching entries.</p><footer>Generated by CX · Local reference · Only executed examples carry a passing result.</footer></main></div>
<script>
const q=document.getElementById('q');
q.addEventListener('input',()=>{
 const term=q.value.toLocaleLowerCase().trim(); let count=0;
 document.querySelectorAll('article').forEach(a=>{a.hidden=!a.textContent.toLocaleLowerCase().includes(term);if(!a.hidden)count++});
 document.querySelectorAll('nav a').forEach(a=>{a.hidden=document.getElementById(a.dataset.to).hidden});
 document.querySelectorAll('h2,h4').forEach(a=>{let n=a.nextElementSibling;a.hidden=true;while(n && !n.matches('h2,h4,footer,p')){if(!n.hidden){a.hidden=false;break}n=n.nextElementSibling}});
 document.getElementById('empty').hidden=!!count;
});
</script></body></html>)HTML";
    std::map<string, string> data = {
        {"api.json", api.dump(2) + "\n"}, {"README.md", md}, {"index.html", html}};
    auto mark = output / ".cx-doc";
    bool managed =
        fs::is_regular_file(mark) && !fs::is_symlink(mark) && read(mark) == "cx-doc-v1\n";
    for (auto &[key, _] : data)
        if (fs::is_symlink(output / key) || (!managed && fs::exists(output / key)))
            fail("doc", "refusing to replace an unmanaged file: " + u8(output / key));
    if (fs::is_symlink(mark) || (fs::exists(mark) && !managed))
        fail("doc", "unmanaged marker file");
    write(mark, "cx-doc-v1\n");
    for (auto &[key, value] : data)
        write(output / key, value);
    std::cerr << "     Doc  " << stats << "\n";
    if (opts.json)
        std::cout << api.dump(2) << "\n";
    else
        std::cout << u8(output / "index.html") << "\n";
    if (incomplete)
        std::cerr << "cx[doc] not all documentation examples passed. API snapshot was not saved.\n";
    return incomplete || (opts.deny_breaking && incompatible) ? 1 : 0;
}
} // namespace cx
