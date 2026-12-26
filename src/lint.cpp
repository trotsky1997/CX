#include "cx.hpp"
#include <iostream>
#include "safety.hpp"
#include "unified_diff.hpp"
#include <yaml.h>
#include <algorithm>
#include <charconv>
#include <optional>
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
Path from_directory(const Path &directory, const string &name) {
    if (name.empty() || name.contains('\0'))
        return {};
    auto file = path(name);
    return file.is_absolute() ? file : directory / file;
}
bool selected_path(const Path &root, const Path &file, bool directory = false) {
    auto relative = file.lexically_relative(root);
    auto final = file.lexically_normal().lexically_relative(root);
    if (file.empty() || relative.empty() || relative.has_root_path() || final.empty() ||
        (!directory && *final.begin() == ".cx"))
        return false;
    std::error_code error;
    auto current = root;
    if (fs::is_symlink(current, error) || error)
        return false;
    for (const auto &part : relative) {
        if (part == "..") {
            if (current == root)
                return false;
            current = current.parent_path();
        } else
            current /= part;
        if (fs::is_symlink(current, error) || error)
            return false;
    }
    return directory ? fs::is_directory(file, error) && !error
                     : fs::is_regular_file(file, error) && !error;
}
size_t byte_offset(const string &value) {
    size_t result = 0;
    auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size())
        fail("lint", "invalid clang-tidy byte offset");
    return result;
}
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

int clang_tidy_project(const Options &opt) {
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
            std::cout << Json{{"status", check.status}, {"stage", "check"}, {"stderr", check.err}}.dump()
                 << "\n";
        else
            std::cerr << check.err;
        return 1;
    }
    auto db = project.root / ".cx";
    Temp temp;
    Json events = Json::array();
    std::map<Path, Patch> patches;
    std::set<Path> scanned;
    std::map<Path, string> originals;
    std::map<Path, std::set<Path>> directories;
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
        auto directory = from_directory(project.root, cmd.at("directory").get<string>());
        auto file = from_directory(directory, cmd.at("file").get<string>());
        if (!selected_path(project.root, file))
            continue;
        if (!selected_path(project.root, directory, true))
            fail("lint", "compiler command directory is outside the selected project or linked");
        file = file.lexically_normal();
        directory = directory.lexically_normal();
        originals.try_emplace(file, read(file));
        directories[file].insert(directory);
    }
    auto unchanged = [&](const Path &file, const string &text) {
        return selected_path(project.root, file) && read(file) == text;
    };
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
            std::cerr << result.out << result.err;
        if (result.status)
            fail("lint", result.out + result.err);
        auto rows = diagnostics(diagnostics_file);
        for (const auto &row : rows) {
            const auto &allowed = directories.at(file);
            std::optional<Path> directory;
            auto reported = row.value("BuildDirectory", "");
            if (!reported.empty()) {
                directory = from_directory(project.root, reported);
                if (!selected_path(project.root, *directory, true))
                    fail("lint", "clang-tidy reported an unsafe build directory");
                directory = directory->lexically_normal();
                if (!allowed.contains(*directory))
                    fail("lint", "clang-tidy reported an unexpected build directory");
            }
            auto resolve = [&](const string &name) -> Path {
                if (name.empty() || name.contains('\0'))
                    return {};
                auto target = path(name);
                if (!target.is_absolute() && !directory && allowed.size() != 1)
                    fail("lint", "relative clang-tidy path has an ambiguous build directory");
                target = from_directory(directory ? *directory : *allowed.begin(), name);
                // The reported directory selects an invocation, never new files.
                // Do not follow a symlink alias to enlarge this captured set.
                return originals.contains(target.lexically_normal()) &&
                               selected_path(project.root, target)
                           ? target.lexically_normal()
                           : Path{};
            };
            const auto &msg = row.at("DiagnosticMessage");
            const auto spelling = msg.value("FilePath", "");
            auto target = resolve(spelling);
            auto location = byte_offset(msg.value("FileOffset", "0"));
            Json event = {
                {"rule", row.at("DiagnosticName")},
                {"message", msg.at("Message")},
                {"path", target.empty() ? spelling : u8(target.lexically_relative(project.root))},
                {"byteOffset", location},
                {"fixes", Json::array()}};
            if (!target.empty()) {
                auto &text = originals.at(target);
                if (location > text.size())
                    fail("lint", "clang-tidy diagnostic offset exceeds the captured source");
                auto length = location;
                event["line"] = 1 + std::count(text.begin(),
                                               text.begin() + static_cast<ptrdiff_t>(length), '\n');
                auto last = length ? text.rfind('\n', length - 1) : string::npos;
                event["column"] = last == string::npos ? length + 1 : length - last;
            }
            if (msg.contains("Replacements"))
                for (const auto &fix : msg.at("Replacements")) {
                    auto to = resolve(fix.at("FilePath").get<string>());
                    if (to.empty())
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
                    auto start = byte_offset(fix.at("Offset").get<string>());
                    auto size = byte_offset(fix.at("Length").get<string>());
                    if (start > p.before.size() || size > p.before.size() - start)
                        fail("fix", "clang-tidy replacement exceeds the captured source");
                    p.edits.emplace(start, size, fix.at("ReplacementText").get<string>());
                    auto resolved = fix;
                    resolved["FilePath"] = u8(to.lexically_relative(project.root));
                    event["fixes"].push_back(std::move(resolved));
                }
            events.push_back(event);
        }
    }
    for (const auto &[file, text] : originals)
        if (!unchanged(file, text))
            fail(opt.command == "fix" ? "fix" : "lint",
                 "source changed during analysis: " + u8(file));
    string diff;
    if (opt.command == "fix") {
        for (auto &[file, p] : patches) {
            p.apply();
            auto rel = u8(file.lexically_relative(project.root));
            try {
                diff += preview::unified(rel, p.before, p.after,
                                         preview::output_limit - diff.size());
            } catch (const preview::OutputLimit &) {
                fail("fix", "edit preview exceeds the 16 MiB output limit across files");
            } catch (const std::invalid_argument &e) {
                fail("fix", e.what());
            }
        }
        if (!opt.json)
            std::cout << diff;
        if (opt.apply && !patches.empty()) {
            for (const auto &[file, p] : patches)
                if (!unchanged(file, p.before))
                    fail("fix", "source changed during analysis: " + u8(file));
            std::vector<Path> written;
            try {
                for (const auto &[file, p] : patches) {
                    if (!unchanged(file, p.before))
                        fail("fix", "source changed before writing: " + u8(file));
                    write(file, p.after);
                    written.push_back(file);
                }
                auto verify = run_process(this_exe(), args, fs::current_path());
                if (verify.status)
                    fail("fix", "rebuild failed. Restoring sources.\n" + verify.err);
                for (const auto &[file, text] : originals) {
                    const auto expected = patches.contains(file) ? patches.at(file).after : text;
                    if (!unchanged(file, expected))
                        fail("fix", "source changed during verification: " + u8(file));
                }
            } catch (...) {
                for (const auto &file : written) {
                    const auto &p = patches.at(file);
                    if (unchanged(file, p.after))
                        write(file, p.before);
                }
                throw;
            }
        }
    }
    int status = (opt.strict && !events.empty()) ? 1 : 0;
    if (opt.json)
        std::cout << Json{{"schema", 1},
                     {"engine", "clang-tidy"},
                     {"checked", scanned.size()},
                     {"status", status},
                     {"diagnostics", events},
                     {"patch", diff},
                     {"applied", opt.apply && !patches.empty()}}
                    .dump(2)
             << "\n";
    else
        std::cerr << "    Lint  " << events.size() << " finding(s), " << scanned.size() << " files\n";
    return status;
}
} // namespace cx
