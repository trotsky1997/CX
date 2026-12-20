#include "cx.hpp"
#include "safety.hpp"
#include <yaml.h>
#include <algorithm>
#include <charconv>
#include <set>
#include <tuple>

namespace cx {
namespace {
Json decode(yaml_document_t *doc, yaml_node_t *node, int depth = 0) {
    if (!node || depth > 16)
        fail("lint", "invalid diagnostics document");
    if (node->type == YAML_SCALAR_NODE)
        return string(reinterpret_cast<const char *>(node->data.scalar.value),
                      node->data.scalar.length);
    if (node->type == YAML_MAPPING_NODE) {
        Json result = Json::object();
        auto pairs = node->data.mapping.pairs;
        for (auto i = pairs.start; i != pairs.top; ++i) {
            auto key = decode(doc, yaml_document_get_node(doc, i->key), depth + 1);
            result[key.get<string>()] =
                decode(doc, yaml_document_get_node(doc, i->value), depth + 1);
        }
        return result;
    }
    Json values = Json::array();
    if (node->type == YAML_SEQUENCE_NODE) {
        auto items = node->data.sequence.items;
        for (auto i = items.start; i != items.top; ++i)
            values.push_back(decode(doc, yaml_document_get_node(doc, *i), depth + 1));
    }
    return values;
}
Json diagnostics(const Path &file) {
    if (!fs::exists(file))
        return Json::array();
    auto content = read(file);
    yaml_parser_t parser{};
    yaml_document_t doc{};
    if (!yaml_parser_initialize(&parser))
        fail("lint", "unable to initialize diagnostic reader");
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char *>(content.data()),
                                 content.size());
    bool ok = yaml_parser_load(&parser, &doc);
    yaml_parser_delete(&parser);
    if (!ok)
        fail("lint", "invalid clang-tidy YAML");
    auto release = std::unique_ptr<yaml_document_t, decltype(&yaml_document_delete)>(
        &doc, yaml_document_delete);
    auto top = yaml_document_get_root_node(&doc);
    if (!top)
        return Json::array();
    return decode(&doc, top).value("Diagnostics", Json::array());
}
using Edit = std::tuple<size_t, size_t, string>;
struct Patch {
    string before, after;
    std::set<Edit> edits;
    void apply() {
        after = before;
        size_t limit = before.size() + 1;
        for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
            auto &[offset, count, replacement] = *it;
            if (offset > before.size() || count > before.size() - offset ||
                offset + count > limit || offset == limit)
                fail("fix", "overlapping or invalid suggestions, refusing to edit");
            after.replace(offset, count, replacement);
            limit = offset;
        }
    }
};
} // namespace

int lint_project(const Options &opt) {
    Options build = opt;
    Project project(fs::current_path());
    auto selected = plans(project, opt);
    bool checked = opt.safe_fixes || (!selected.empty() && semantic_safety(selected.front(), opt));
    if (build.compiler.empty())
        build.compiler = checked ? "cxc" : "clang";
    if (build.compiler != (checked ? "cxc" : "clang"))
        fail("lint",
             checked ? "checking this project requires CXC" : "select Clang for clang-tidy");
    if (opt.safe_fixes && !opt.label.empty())
        fail("fix", "--safe uses a fixed list of reviewed edits");
    // Lint severity is independent of compiler Werror. Keep warnings collectable.
    build.strict = opt.safe_fixes;
    auto args = forward(build, "check");
    auto check = run_process(this_exe(), args, fs::current_path());
    if (check.status) {
        if (opt.json)
            cout << Json{{"status", check.status}, {"stage", "check"}, {"stderr", check.err}}.dump()
                 << "\n";
        else
            cerr << check.err;
        return 1;
    }
    auto db = project.root / ".cx";
    Temp temp;
    Json events = Json::array();
    std::map<Path, Patch> patches;
    std::set<Path> scanned;
    std::map<Path, string> originals;
    auto database = Json::parse(read(db / "compile_commands.json"));
    if (checked) {
        auto clang = tool("clang++");
        for (auto &entry : database) {
            auto command = entry.at("arguments").get<Strings>();
            if (command.empty())
                fail("lint", "empty compiler invocation");
            command.front() = u8(clang);
            std::erase_if(command, [](const string &a) {
                return a.starts_with("-fcx-") || a.starts_with("-fmodule-mapper=") ||
                       a.starts_with("-fcontract") || a.starts_with("-freflection") ||
                       a == "-fpattern-matching" || a == "-fmodules" ||
                       a == "-fdiagnostics-plain-output" || a == "-fmodules-ts" || a == "-Werror" ||
                       a.starts_with("-Werror=") || a.starts_with("-Wdangling-pointer") ||
                       a.starts_with("-Wuse-after-free");
            });
            command.emplace_back("-Wno-unknown-attributes");
            entry["arguments"] = command;
        }
        db = temp.dir;
        write(db / "compile_commands.json", database.dump());
    }
    auto compiler = tool("clang-tidy");
    string rules =
        opt.label.empty()
            ? "-*,bugprone-use-after-move,bugprone-dangling-handle,bugprone-infinite-loop,"
              "bugprone-integer-division,bugprone-sizeof-expression,bugprone-unchecked-optional-"
              "access,"
              "bugprone-unused-return-value,performance-unnecessary-value-param,performance-for-"
              "range-copy,"
              "performance-move-const-arg,modernize-use-nullptr,modernize-use-override,"
              "clang-analyzer-core.*,clang-analyzer-cplusplus.NewDelete*,clang-analyzer-unix.Malloc"
            : opt.label;
    if (opt.safe_fixes)
        rules = "-*,modernize-use-nullptr,modernize-use-override";
    for (const auto &cmd : database) {
        auto file = path(cmd.at("file"));
        if (!inside(project.root, file) || inside(project.root / ".cx", file) ||
            fs::is_symlink(file))
            continue;
        originals[file] = read(file);
    }
    for (const auto &[file, _] : originals) {
        if (!scanned.insert(file).second)
            continue;
        auto diagnostics_file = temp.dir / (std::to_string(scanned.size()) + ".yaml");
        auto result =
            run_process(compiler,
                        {"--config={}", "--quiet", "--checks=" + rules,
                         "--export-fixes=" + u8(diagnostics_file), "-p", u8(db), u8(file)},
                        project.root);
        if (!opt.json && (!result.out.empty() || !result.err.empty()))
            cerr << result.out << result.err;
        if (result.status)
            fail("lint", result.out + result.err);
        auto rows = diagnostics(diagnostics_file);
        for (const auto &row : rows) {
            const auto &msg = row.at("DiagnosticMessage");
            auto target = path(msg.value("FilePath", ""));
            auto location = msg.value("FileOffset", "0");
            Json event = {{"rule", row.at("DiagnosticName")},
                          {"message", msg.at("Message")},
                          {"path", u8(target)},
                          {"byteOffset", std::stoull(location)},
                          {"fixes", Json::array()}};
            if (originals.contains(target)) {
                auto &text = originals.at(target);
                auto length = std::min<size_t>(text.size(), std::stoull(location));
                event["line"] = 1 + std::count(text.begin(),
                                               text.begin() + static_cast<ptrdiff_t>(length), '\n');
                auto last = text.rfind('\n', length);
                event["column"] = last == string::npos ? length + 1 : length - last;
            }
            if (msg.contains("Replacements"))
                for (const auto &fix : msg.at("Replacements")) {
                    auto to = path(fix.at("FilePath"));
                    if (!originals.contains(to) || fs::is_symlink(to) || !inside(project.root, to))
                        continue;
                    if (opt.safe_fixes) {
                        const auto replacement = fix.at("ReplacementText").get<string>();
                        if (replacement != "nullptr" && trim(replacement) != "override" &&
                            !replacement.empty())
                            continue;
                        if (to.filename() == "cx.toml" || to.filename() == "cx.lock" ||
                            originals.at(to).contains("cx::unsafe"))
                            continue;
                    }
                    auto &p = patches[to];
                    p.before = originals.at(to);
                    auto start = std::stoull(fix.at("Offset").get<string>());
                    auto size = std::stoull(fix.at("Length").get<string>());
                    p.edits.emplace(start, size, fix.at("ReplacementText").get<string>());
                    event["fixes"].push_back(fix);
                }
            events.push_back(event);
        }
    }
    string diff;
    if (opt.command == "fix") {
        for (auto &[file, p] : patches) {
            p.apply();
            auto after = temp.dir / "candidate";
            write(after, p.after);
            auto rel = u8(file.lexically_relative(project.root));
            auto d = run_process(
                tool("diff"),
                {"-u", "--label", "a/" + rel, "--label", "b/" + rel, u8(file), u8(after)},
                project.root);
            if (d.status > 1)
                fail("fix", d.err);
            diff += d.out;
        }
        if (!opt.json)
            cout << diff;
        if (opt.apply && !patches.empty()) {
            for (const auto &[file, p] : patches)
                if (read(file) != p.before)
                    fail("fix", "source changed during analysis: " + u8(file));
            try {
                for (const auto &[file, p] : patches)
                    write(file, p.after);
                auto verify = run_process(this_exe(), args, fs::current_path());
                if (verify.status)
                    fail("fix", "rebuild failed. Restoring sources.\n" + verify.err);
            } catch (...) {
                for (const auto &[file, p] : patches)
                    if (read(file) == p.after)
                        write(file, p.before);
                throw;
            }
        }
    }
    int status = (opt.strict && !events.empty()) ? 1 : 0;
    if (opt.json)
        cout << Json{{"schema", 1},
                     {"engine", "clang-tidy"},
                     {"checked", scanned.size()},
                     {"status", status},
                     {"diagnostics", events},
                     {"patch", diff},
                     {"applied", opt.apply && !patches.empty()}}
                    .dump(2)
             << "\n";
    else
        cerr << "    Lint  " << events.size() << " finding(s), " << scanned.size() << " files\n";
    return status;
}
} // namespace cx
