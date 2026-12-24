// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include "output.hpp"
#include "cxfmt_json.hpp"
#include "cxfmt_editorconfig_path.hpp"
#include "config_patterns.hpp"
#include "manifest.hpp"
#include "native_sources.hpp"
#include "parallel.hpp"
#include "programs.hpp"
#include <algorithm>

namespace cx {
namespace {
Path format_path(const Path& root, const string& name, const char* kind) {
    const auto declared = path(name);
    const auto lexical = (declared.is_absolute() ? declared : root / declared).lexically_normal();
    if (fs::is_symlink(lexical)) fail("path", "refusing a symlinked format input: " + name);
    const auto resolved = local(root, u8(lexical.lexically_relative(root)), kind);
    if (resolved != lexical) fail("path", "format input traverses a symlink: " + name);
    return resolved;
}
bool generated_path(const Path& relative) {
    for (const auto& component : relative) {
        const auto name = u8(component);
        if (name == ".cx" || name == "build" || name == "CMakeFiles" || name == "_deps" ||
            name == "vendor" || name == "third_party" || name == "cx-generated") return true;
    }
    return false;
}
}
int format_project(const Project& project, const Options& options) {
    if (options.format_backend != "cxfmt" && options.format_backend != "clang-format")
        fail("format-backend", "format backend must be cxfmt or the explicit clang-format compatibility backend");
    if (options.format_write && (options.format_check || options.diff || options.preview))
        fail("arguments", "--write cannot be combined with --check, --diff or --edits");
    if (options.format_start < 0 || options.format_end < options.format_start)
        fail("format-range", "format byte range must be ordered and nonnegative");
    const bool preview = options.format_check || options.diff || options.preview;
    const bool range_selected = options.format_start || options.format_end;
    if (range_selected && options.format_backend != "cxfmt")
        fail("format-range", "range edits are supplied by the CXFMT backend");
    fmt::Configuration configuration;
    Path configuration_file;
    if (!options.format_config.empty()) configuration_file = format_path(project.root, options.format_config, "formatter configuration");
    else if (fs::exists(project.root / ".cxfmt.toml")) configuration_file = project.root / ".cxfmt.toml";
    if (!configuration_file.empty()) {
        if (fs::is_symlink(configuration_file) || !inside(project.root, configuration_file)) fail("path", "formatter configuration must be a regular workspace file");
        configuration = fmt::parse_config(read(configuration_file));
        if (!configuration.ok) {
            if (options.json) cout << json_text({{"format", "cx-fmt/1"}, {"schema", 1}, {"backend", "cxfmt"}, {"ok", false},
                {"status", "error"}, {"exitCode", 2}, {"configuration", u8(configuration_file)},
                {"diagnostics", fmt::json_detail::diagnostics(configuration.diagnostics)}, {"written", 0}});
            else for (const auto& error : configuration.diagnostics) cerr << u8(configuration_file) << ':' << error.position.line << ':' << error.position.column << ": " << error.code << ": " << error.message << '\n';
            return 2;
        }
    }
    const bool generated = options.format_generated || configuration.include_generated;
    std::set<Path> files, generated_files;
    Json skipped = Json::array();
    auto add_file = [&](const Path& file, bool explicit_file = false) {
        if (!fmt::language_for_path(u8(file))) {
            if (explicit_file) fail("format-language", "CXFMT does not support this file extension: " + u8(file));
            return;
        }
        const auto relative = file.lexically_relative(project.root);
        const auto name = u8(relative);
        if (!inside(project.root, file) || fs::is_symlink(file)) fail("path", "refusing to format a symlink or file outside the workspace: " + u8(file));
        if (!generated && (generated_path(relative) || generated_files.contains(file))) {
            skipped.push_back({{"file", name}, {"reason", "generated-or-external-directory"}}); return;
        }
        for (const auto& exclude : configuration.exclude)
            if (fmt::matches_path(name, exclude)) { skipped.push_back({{"file", name}, {"reason", "configuration-exclude"}}); return; }
        if (!fs::is_regular_file(file)) {
            if (generated_files.contains(file)) { skipped.push_back({{"file", name}, {"reason", "declared-generated-file-not-created"}}); return; }
            fail("format", "missing format input: " + name);
        }
        files.insert(file);
    };
    auto manifests = [&](const Path& directory) {
        for (const auto& item : fs::directory_iterator(directory)) {
            const auto name = u8(item.path().filename());
            if (item.is_regular_file() && ((name.starts_with("cx.") && name.ends_with(".toml")) || name == ".cxfmt.toml")) add_file(item.path());
        }
    };
    if (!options.format_files.empty()) {
        for (const auto& name : options.format_files) add_file(format_path(project.root, name, "format input"), true);
    } else {
        Strings selection;
        if (options.workspace) for (const auto& [id, _] : project.dirs) selection.push_back(id);
        else selection.push_back(options.selector.empty() ? project.current : options.selector);
        if (project.multi && options.workspace) manifests(project.root);
        for (const auto& id : selection) {
            if (!project.dirs.contains(id)) fail("member", "unknown package " + id);
            const auto directory = project.dirs.at(id);
            manifests(directory);
            const auto declaration = read_manifest(directory);
            auto include_native = [&](const Json& cfg) {
                if (!cfg.contains("native")) return;
                auto native = cfg.at("native");
                for (const auto& [external, canonical] : {std::pair{"sources-release", "sourcesRelease"}, {"generators-dev", "generatorsDev"}, {"generators-release", "generatorsRelease"}})
                    if (native.contains(external) && !native.contains(canonical)) native[canonical] = native.at(external);
                for (bool release : {false, true})
                    for (const auto& output : native_generated_outputs(native, release))
                        generated_files.insert((project.root / path(output)).lexically_normal());
                expand_native_patterns(native, project.root);
                for (const char* key : {"sources", "sourcesRelease"}) if (native.contains(key))
                    for (const auto& source : native.at(key)) {
                        if (!source.is_string()) fail("format", "native format source must resolve to a path string");
                        const auto name = source.get<string>();
                        const auto future = (project.root / path(name)).lexically_normal();
                        if (generated_files.contains(future) && !fs::exists(future)) { skipped.push_back({{"file", name}, {"reason", "declared-generated-file-not-created"}}); continue; }
                        add_file(format_path(project.root, name, "native format source"));
                    }
            };
            include_native(declaration);
            for (const char* key : {"target", "feature"}) if (declaration.contains(key))
                for (const auto& [_, overlay] : declaration.at(key).items()) include_native(overlay);
            if (!declaration.contains("native") && (declaration.contains("programs") || fs::is_directory(directory / "apps"))) {
                Programs programs(directory, declaration, false);
                for (const auto& file : programs.files) add_file(file);
            }
            for (const char* folder : {"src", "include", "tests", "benches", "fuzz", "examples"}) {
                if (!fs::is_directory(directory / folder)) continue;
                for (auto it = fs::recursive_directory_iterator(directory / folder); it != fs::recursive_directory_iterator(); ++it) {
                    if (it->is_symlink()) { if (it->is_directory()) it.disable_recursion_pending(); continue; }
                    if (it->is_directory() && !generated && generated_path(it->path().lexically_relative(project.root))) { it.disable_recursion_pending(); continue; }
                    if (it->is_regular_file()) add_file(it->path());
                }
            }
        }
    }
    if (range_selected && files.size() != 1) fail("format-range", "a byte range requires exactly one selected file");
    struct Change { Path file; string before; fmt::Result result; };
    std::vector<Change> changes;
    for (const auto& file : files) changes.push_back({file, {}, {}});
    parallel_for(changes.size(), options.jobs, [&](std::size_t index) {
        auto& change = changes[index]; change.before = read(change.file);
        const auto language = *fmt::language_for_path(u8(change.file));
        auto selected_style = configuration.style;
        if (configuration_file.empty() && options.format_backend == "cxfmt") {
            auto local_style=fmt::editorconfig::style_for_file(project.root,change.file,selected_style);
            if (!local_style.ok()) {
                change.result.ok=false; change.result.text=change.before;
                for(const auto& diagnostic:local_style.diagnostics)
                    change.result.diagnostics.push_back({"CXFMT302", u8(diagnostic.path)+": "+diagnostic.message,{0,0},{diagnostic.line,1},true});
                return;
            }
            selected_style=std::move(local_style.style);
        }
        if (options.format_backend == "clang-format" && language != fmt::Language::toml && language != fmt::Language::json && language != fmt::Language::markdown) {
            if (language == fmt::Language::cpp2) {
                change.result.ok = false; change.result.text = change.before;
                change.result.diagnostics.push_back({"CXFMT301", "clang-format compatibility does not provide Cpp2 formatting", {0, 0}, {1, 1}, true}); return;
            }
            Temp temporary;
            const auto style = Json{{"BasedOnStyle", "LLVM"}, {"IndentWidth", configuration.style.indent_width},
                                    {"ColumnLimit", configuration.style.column_limit}, {"SortIncludes", "Never"}};
            change.result.text = invoke(tool("clang-format"), {"--style=" + style.dump(), u8(change.file)}, temporary.dir, "clang-format");
            if (change.result.text != change.before) change.result.edits.push_back({{0, change.before.size()}, change.result.text});
        } else change.result = fmt::format(change.before, language, selected_style,
            range_selected ? std::optional<fmt::ByteRange>(fmt::ByteRange{static_cast<std::size_t>(options.format_start), static_cast<std::size_t>(options.format_end)}) : std::nullopt);
    });
    const bool failed = std::any_of(changes.begin(), changes.end(), [](const auto& change) { return !change.result.ok; });
    const auto changed = static_cast<std::size_t>(std::count_if(changes.begin(), changes.end(), [](const auto& change) { return !change.result.edits.empty(); }));
    std::size_t written = 0;
    if (!failed && !preview) {
        std::vector<Change*> saved;
        try {
            for (auto& change : changes) if (!change.result.edits.empty()) {
                if (fs::is_symlink(change.file) || !inside(project.root, change.file) || read(change.file) != change.before)
                    fail("stale", "file changed during formatting: " + u8(change.file));
                write(change.file, change.result.text); saved.push_back(&change); ++written;
            }
        } catch (...) {
            for (auto it = saved.rbegin(); it != saved.rend(); ++it)
                if (!fs::is_symlink((*it)->file) && inside(project.root, (*it)->file) && read((*it)->file) == (*it)->result.text) write((*it)->file, (*it)->before);
            throw;
        }
    }
    const int status = failed ? 2 : options.format_check && changed ? 1 : 0;
    Json rows = Json::array();
    for (const auto& change : changes) {
        auto row = fmt::json_detail::result(change.result);
        const auto name = u8(change.file.lexically_relative(project.root));
        row["file"] = name; row["kind"] = fmt::language_name(*fmt::language_for_path(name));
        const auto language = *fmt::language_for_path(name);
        row["backend"] = language == fmt::Language::toml || language == fmt::Language::json || language == fmt::Language::markdown ? "cxfmt" : options.format_backend;
        if (options.diff) row["diff"] = fmt::unified_diff(change.before, change.result.text, name);
        rows.push_back(std::move(row));
        if (!options.json && !options.preview) {
            for (const auto& error : change.result.diagnostics) cerr << name << ':' << error.position.line << ':' << error.position.column << ": " << error.code << ": " << error.message << '\n';
            if (options.diff) cout << fmt::unified_diff(change.before, change.result.text, name);
            else if (!change.result.edits.empty()) cout << (preview ? "Would format  " : "Formatted  ") << name << '\n';
        }
    }
    if (options.json || options.preview) cout << json_text({{"format", "cx-fmt/1"}, {"schema", 1},
        {"backend", options.format_backend}, {"ok", status == 0}, {"status", failed ? "error" : options.format_check && changed ? "needs-format" : written ? "formatted" : "passed"},
        {"exitCode", status}, {"check", options.format_check}, {"preview", preview}, {"examined", files.size()},
        {"changed", changed}, {"written", written}, {"files", rows}, {"skipped", skipped},
        {"capabilities", fmt::json_detail::capabilities()}});
    return status;
}
} // namespace cx
