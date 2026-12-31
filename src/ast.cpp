#include "cx.hpp"
#include <iostream>
#include "unified_diff.hpp"
#include <algorithm>
#include <optional>

namespace cx {
namespace {
bool code(const Path &file) {
    static const std::set<string> extensions = {".c",   ".h",   ".cc",   ".cpp", ".cxx",
                                                ".ixx", ".mpp", ".cppm", ".hh",  ".hpp",
                                                ".hxx", ".inl", ".tpp"};
    return extensions.contains(u8(file.extension()));
}
bool excluded(const Path &relative) {
    static const std::set<string> ignore = {
        ".git", ".cx", "third_party", "vendor", "build", "node_modules", ".cache", "out", "target"};
    for (auto &part : relative)
        if (ignore.contains(u8(part)))
            return true;
    return false;
}
struct Edits {
    string original, changed;
    std::map<size_t, std::pair<size_t, string>, std::greater<size_t>> replacements;
    void prepare() {
        changed = original;
        size_t last = original.size();
        for (auto &[begin, edit] : replacements) {
            if (edit.first > last || begin > edit.first)
                fail("ast", "overlapping or invalid replacements");
            changed.replace(begin, edit.first - begin, edit.second);
            last = begin;
        }
    }
};
bool code_under(const Path &directory) {
    if (!fs::is_directory(directory))
        return false;
    for (auto &item : fs::recursive_directory_iterator(directory))
        if (item.is_regular_file() && code(item.path()))
            return true;
    return false;
}
} // namespace
int ast_command(const Options &o) {
    if (o.apply && o.label.empty())
        fail("ast", "--apply needs --rewrite");
    bool scoped = o.apply || !o.query.empty() || o.workspace || !o.selector.empty();
    auto cwd = fs::canonical(fs::current_path());
    std::optional<Project> project;
    if (scoped)
        project.emplace(cwd);
    auto root = project ? project->root : cwd;
    auto target = o.source.empty() ? (o.workspace ? root : cwd) : fs::absolute(path(o.source));
    if (fs::is_symlink(target) || !inside(root, target))
        fail("ast", "choose a source file or subtree under " + u8(root));
    target = fs::canonical(target);
    std::vector<Path> files;
    auto collect = [&](const Path &file) {
        if (!fs::is_regular_file(file) || fs::is_symlink(file) || !code(file) ||
            excluded(file.lexically_relative(root)))
            return;
        if (!inside(root, file))
            fail("ast", "source escapes the selected root");
        files.push_back(file);
    };
    if (project && !o.selector.empty()) {
        if (!project->dirs.contains(o.selector))
            fail("member", "unknown package " + o.selector);
        auto member = project->dirs.at(o.selector);
        if (o.source.empty())
            target = member;
        else if (!inside(member, target))
            fail("ast", "requested path is not part of " + o.selector);
    }
    if (fs::is_directory(target)) {
        for (auto i = fs::recursive_directory_iterator(target);
             i != fs::recursive_directory_iterator(); ++i) {
            if (i->is_symlink() || excluded(i->path().lexically_relative(root))) {
                i.disable_recursion_pending();
                continue;
            }
            collect(i->path());
        }
    } else
        collect(target);
    std::sort(files.begin(), files.end());
    Json semantic;
    std::map<std::tuple<string, size_t, size_t>, string> calls;
    if (!o.query.empty()) {
        auto args = forward(o, "inspect");
        args.emplace_back("--json");
        semantic = Json::parse(invoke(this_exe(), args, cwd, "resolving C++ calls"));
        for (auto &call : semantic.at("calls")) {
            if (!call.value("direct", false) || call.value("macro", false) ||
                !call.contains("endOffset"))
                continue;
            if (call.at("qualified") != o.query && call.at("usr") != o.query)
                continue;
            calls[{call.at("source").get<string>(), call.at("offset").get<size_t>(),
                   call.at("endOffset").get<size_t>()}] = call.at("usr");
        }
    }
    auto engine = tool("ast-grep");
    Json matches = Json::array();
    std::map<Path, Edits> changes;
    for (size_t i = 0; i < files.size(); i += 80) {
        Strings args = {"run", "--lang", "cpp", "--pattern", o.arg, "--json=compact"};
        if (!o.label.empty())
            args.insert(args.end(), {"--rewrite", o.label});
        std::map<Path, string> originals;
        for (size_t j = i; j < std::min(files.size(), i + 80); j++) {
            auto &f = files[j];
            if (!o.query.empty() && !semantic.at("files").contains(u8(f)))
                continue;
            args.push_back(u8(f));
            originals[f] = read(f);
        }
        if (originals.empty())
            continue;
        auto result = run_process(engine, args, root);
        auto found = Json::parse(result.out, nullptr, false);
        if (!found.is_array() || (result.status && !(result.status == 1 && found.empty())))
            fail("ast", result.err.empty() ? "invalid ast-grep result" : result.err);
        for (auto &hit : found) {
            Path file = path(hit.at("file"));
            if (!originals.contains(file))
                fail("ast", "unexpected path from ast-grep");
            const auto &before = originals.at(file);
            auto &range = hit.at("range");
            size_t begin = range.at("byteOffset").at("start"),
                   end = range.at("byteOffset").at("end");
            if (begin > end || end > before.size() ||
                before.substr(begin, end - begin) != hit.at("text").get<string>())
                fail("stale", "AST offsets no longer match the source file");
            if (!o.query.empty()) {
                if (semantic.at("files").at(u8(file)) != hash(before))
                    fail("stale", "source changed after Clang analysis");
                auto callee = calls.find({u8(file), begin, end});
                if (callee == calls.end())
                    continue;
                hit["usr"] = callee->second;
            }
            hit["file"] = u8(file.lexically_relative(root));
            if (!o.label.empty()) {
                auto &e = changes[file];
                e.original = before;
                auto &offsets = hit.at("replacementOffsets");
                if (!e.replacements
                         .emplace(offsets.at("start").get<size_t>(),
                                  std::pair{offsets.at("end").get<size_t>(),
                                            hit.at("replacement").get<string>()})
                         .second)
                    fail("ast", "ambiguous edits at the same offset");
            }
            matches.push_back(hit);
        }
    }
    string diff;
    for (auto &[file, edits] : changes) {
        edits.prepare();
        auto label = u8(file.lexically_relative(root));
        try {
            diff += preview::unified(label, edits.original, edits.changed,
                                     preview::output_limit - diff.size());
        } catch (const preview::OutputLimit &) {
            fail("ast", "edit preview exceeds the 16 MiB output limit across files");
        } catch (const std::invalid_argument &e) {
            fail("ast", e.what());
        }
    }
    bool checked = false, tested = false;
    if (o.apply && !changes.empty()) {
        auto option = o;
        if (o.selector.empty() && project->multi)
            option.workspace = true;
        auto selected = plans(*project, option).at(0);
        bool has_tests = false;
        std::set<Path> roots;
        for (auto &id : selected.roots) {
            auto &n = selected.nodes.at(id);
            roots.insert(n.dir);
            has_tests |=
                code_under(n.dir / "tests") || n.cfg.contains("scenarios") ||
                (n.cfg.contains("native") && n.cfg.at("native").value("kind", "") == "test");
        }
        for (const auto &[f, p] : changes) {
            if (!std::any_of(roots.begin(), roots.end(),
                             [&](const Path &r) { return inside(r, f); }))
                fail("ast", "cannot verify edits outside the selected packages: " + u8(f));
            if (fs::is_symlink(f) || !inside(root, f) || read(f) != p.original)
                fail("stale", "source changed: " + u8(f));
        }
        std::vector<Path> written;
        try {
            for (auto &[f, p] : changes) {
                write(f, p.changed);
                written.push_back(f);
            }
            invoke(this_exe(), forward(option, "build"), cwd, "verifying AST edits");
            checked = true;
            if (has_tests) {
                invoke(this_exe(), forward(option, "test"), cwd, "testing AST edits");
                tested = true;
            }
        } catch (...) {
            for (auto &f : written) {
                auto &p = changes.at(f);
                if (!fs::is_symlink(f) && inside(root, f) && fs::is_regular_file(f) &&
                    read(f) == p.changed)
                    write(f, p.original);
                else
                    std::cerr << "  Preserved subsequent edit: " << u8(f) << "\n";
            }
            throw;
        }
    }
    if (o.json)
        std::cout << Json{{"schema", 1},     {"engine", "ast-grep"}, {"matches", matches},
                     {"patch", diff},   {"symbol", o.query},    {"applied", checked},
                     {"tested", tested}}
                    .dump(2)
             << "\n";
    else {
        if (!o.label.empty())
            std::cout << diff;
        else
            for (auto &hit : matches)
                std::cout << hit.at("file").get<string>() << ":"
                     << hit["range"]["start"]["line"].get<int>() + 1 << ":"
                     << hit["range"]["start"]["column"].get<int>() + 1 << "  "
                     << hit.at("text").get<string>() << "\n";
        std::cerr << "     AST  " << matches.size() << " match(es)"
             << (checked ? (tested ? ", built and tested" : ", built, no tests") : "") << "\n";
    }
    return 0;
}
} // namespace cx
