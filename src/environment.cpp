#include "manifest.hpp"
#include "cxlib_wait.hpp"
#include "programs.hpp"
#include "cross.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include "wasm.hpp"
#include "parallel.hpp"
#include <algorithm>

namespace cx {
int environment(const Options &opt) {
    if ((opt.command == "toolchain" && !opt.action.empty()) ||
        (opt.command == "target" && (opt.action == "add" || opt.action == "verify")))
        return manage_sdk(opt);
    if (opt.command == "target") {
        Json list = Json::array();
        for (auto id : {"linux-x64", "linux-arm64", "windows-x64-msvc", "windows-x64-gnu",
                        "macos-x64", "macos-arm64", "wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3",
                        "wasm32-unknown-unknown"}) {
            auto t = machine(id);
            bool here = t.id == host().id;
            auto info = t.data();
            info["id"] = id;
            info["native"] = here;
            auto installed = target_installed(id);
            info["installed"] = installed;
            info["execution"] = installed ? target_runner(id) : "planning";
            if (t.id == "windows-x64-gnu")
                info["aliases"] = Strings{"x86_64-windows", "x86_64-w64-mingw32"};
            if (t.id == "linux-arm64")
                info["aliases"] = Strings{"aarch64-linux"};
            if (t.id == "linux-x64")
                info["aliases"] = Strings{"x86_64-linux"};
            list.push_back(info);
            if (!opt.json)
                cout << (here ? "* " : "  ") << id
                     << (here                             ? "  native host"
                         : installed && wasm_target(id)   ? "  cross compile + Wasmtime"
                         : installed && windows_cross(id) ? "  cross compile, " + target_runner(id)
                         : installed                      ? "  cross compile + QEMU"
                                                          : "  planning only")
                     << "\n";
        }
        if (opt.json)
            cout << list.dump(2) << "\n";
        return 0;
    }
    auto name = opt.command == "pin" && !opt.arg.empty() ? opt.arg : opt.compiler;
    Compiler compiler(name, {},
                      opt.command == "pin" || opt.command == "toolchain" ? opt.target : "");
    if (opt.command == "toolchain") {
        auto info = compiler.data();
        info["driver"] = u8(compiler.exe);
        info["execution"] = target_runner(opt.target);
        info["scanner"] = compiler.clang ? u8(compiler.scanner) : u8(compiler.exe);
        info["std"] = u8(compiler.std_module);
        info["manifest"] = "TOML 1.0";
        info["parser"] = "toml++ 3.4.0";
        if (opt.json && compiler.family == "cxc") {
            auto headers = compiler.exe.parent_path().parent_path() / "include/c++" /
                           compiler.engine_version / "cx";
            Strings modes{"auto", "static", "shared"}, modules;
            if (fs::is_regular_file(headers / "runtime.cppm")) {
                modes.emplace_back("freestanding");
                modules.emplace_back("cx.runtime");
                auto available = [&](auto part) {
                    auto file = headers.parent_path() / part;
                    return fs::is_regular_file(file) && !fs::is_symlink(file);
                };
                if (std::ranges::all_of(Compiler::cxlib_headers, available)) {
                    info["freestandingStd"] = Compiler::cxlib_profile;
                    const bool waits = std::ranges::all_of(cxlib_wait_headers, available);
                    info["freestandingConditionVariable"] = waits;
                    info["freestandingLatchBarrier"] =
                        waits && std::ranges::all_of(cxlib_coordination_headers, available);
                }
            }
            for (const auto &name : bundled_modules())
                if (fs::is_regular_file(headers / path(name.substr(3) + ".cppm")))
                    modules.push_back(name);
            info["runtimeModes"] = modes;
            info["bundledModules"] = modules;
        }
        if (opt.json)
            cout << info.dump(2) << "\n";
        else
            for (const auto &[k, v] : info.items())
                cout << k << "  " << (v.is_string() ? v.get<string>() : v.dump()) << "\n";
        return 0;
    }
    if (opt.command == "pin") {
        Project p(fs::current_path());
        auto file = p.root / "cx.toolchain.toml";
        string prefix = "# Managed by cx pin. SHA-256 ";
        auto cache = local(p.root, ".cx", "cache");
        fs::create_directories(cache);
        Lock lock(cache / "build.lock");
        auto sdk = opt.lib ? active_sdk() : "";
        if (opt.lib && sdk.empty())
            fail("pin", "run cx +<installed-id> pin --sdk to pin a bundle");
        Json fields = {
            {"toolchain", {{"compiler", compiler.family}, {"version", compiler.version}}}};
        if (!sdk.empty())
            fields["toolchain"]["sdk"] = sdk;
        const string target = opt.target.empty() ? host().id : opt.target;
        if (!compiler.target_id.empty())
            fields["toolchain"]["target-sdk"] = compiler.target_id;
        if (fs::is_symlink(file))
            fail("pin", "refusing to follow a symlink");
        bool exists = fs::exists(file);
        string old = exists ? read(file) : "";
        string normalized;
        for (size_t i = 0; i < old.size(); ++i) {
            if (old[i] == '\r' && i + 1 < old.size() && old[i + 1] == '\n')
                continue;
            normalized += old[i];
        }
        if (exists &&
            (!normalized.starts_with(prefix) || normalized.size() < prefix.size() + 65 ||
             normalized[prefix.size() + 64] != '\n' ||
             normalized.substr(prefix.size(), 64) != hash(normalized.substr(prefix.size() + 65))))
            fail("pin", "refusing to replace authored configuration");
        Json previous = Json::object();
        if (exists) {
            auto doc = parse_toml(old, u8(file));
            previous = p.multi ? doc.at("policy") : doc;
            if (previous.contains("toolchain")) {
                previous["target"][host().id]["toolchain"] = previous.at("toolchain");
                previous.erase("toolchain");
            }
        }
        previous["target"][target] = fields;
        auto body = emit_toml(p.multi ? Json{{"policy", previous}} : previous);
        string content = prefix + hash(body) + "\n" + body;
        if (content != old)
            write(file, content);
        try {
            Project next(p.root);
            Options select;
            select.command = "lock";
            select.target = target;
            auto plan = plans(next, select).at(0);
            if (!plan.issues.empty())
                fail("pin", join(plan.issues, "\n"));
            auto effective = compiler_for(plan, select);
            // The resolved plan additionally identifies the selected runtime,
            // extension modules and optional device toolchain. Match every
            // requested driver field, then lock and report the complete plan.
            auto requested = compiler.data();
            // Wasm exports, stack and linear memory are project settings.
            // Only the compiler, triple and pinned pack select the driver.
            requested.erase("wasm");
            const auto resolved = effective.data();
            for (const auto &[key, value] : requested.items())
                if (!resolved.contains(key) || resolved.at(key) != value)
                    fail("pin", "resolved compiler differs from the request at " + key);
            enforce_features(plan, effective, select);
            update_lock(plan, effective, select);
            compiler = std::move(effective);
        } catch (...) {
            if (exists)
                write(file, old);
            else
                fs::remove(file);
            throw;
        }
        if (opt.json)
            cout << json_text({{"format", "cx-pin/1"},
                               {"schema", 1},
                               {"target", target},
                               {"compiler", compiler.data()},
                               {"changed", content != old},
                               {"selection", fields.at("toolchain")},
                               {"manifest", u8(file.filename())},
                               {"lockSha256", file_hash(p.root / "cx.lock")}});
        else
            cout << "Pinned " << target << " " << compiler.family << " " << compiler.version
                 << " in " << u8(file) << "\n";
        return 0;
    }
    fail("environment", "unsupported toolchain command");
}

int format_project(const Project &project, const Options &opt) {
    Strings selection;
    if (opt.workspace)
        for (const auto &[id, _] : project.meta.at("workspace").at("members").items())
            selection.push_back(id);
    else
        selection.push_back(opt.selector.empty() ? project.current : opt.selector);
    std::set<Path> files;
    auto manifests = [&](const Path &dir) {
        for (auto &f : fs::directory_iterator(dir)) {
            string n = u8(f.path().filename());
            if (f.is_regular_file() && n.starts_with("cx.") && n.ends_with(".toml"))
                files.insert(f.path());
        }
    };
    if (project.multi && opt.workspace)
        manifests(project.root);
    for (const auto &alias : selection) {
        if (!project.dirs.contains(alias))
            fail("member", "unknown package " + alias);
        auto dir = project.dirs.at(alias);
        manifests(dir);
        // Imported and self-hosted packages keep the compilation units at workspace-relative paths.
        auto include_native = [&](const Json &declaration) {
            if (!declaration.contains("native"))
                return;
            const auto &native = declaration.at("native");
            for (auto &name : native.value("sources", Strings{})) {
                auto owned = local(project.root, name, "native source");
                if (!fs::is_regular_file(owned) || owned != project.root / path(name))
                    fail("format", "missing or symlinked native source " + name);
                if (owned.extension() != ".cpp2" && owned.extension() != ".h2")
                    files.insert(owned);
            }
        };
        auto declared = read_manifest(dir);
        include_native(declared);
        if (!declared.contains("native") &&
            (declared.contains("programs") || fs::is_directory(dir / "apps"))) {
            Programs entries(dir, declared, false);
            for (const auto &entry : entries.files)
                if (entry.extension() != ".cpp2" && entry.extension() != ".cu")
                    files.insert(entry);
        }
        for (auto key : {"target", "feature"})
            if (declared.contains(key))
                for (auto &[_, overlay] : declared.at(key).items())
                    include_native(overlay);
        for (auto folder : {"src", "tests", "benches", "fuzz", "examples"}) {
            if (!fs::exists(dir / folder))
                continue;
            for (auto const &entry : fs::recursive_directory_iterator(dir / folder)) {
                static const std::set<Path> exts = {".cpp", ".cc", ".cxx", ".cppm", ".ixx",
                                                    ".hpp", ".h",  ".hxx", ".mpp"};
                if (exts.contains(entry.path().extension()) && entry.is_regular_file())
                    files.insert(entry.path());
            }
        }
    }
    struct Edit {
        Path path;
        string before, after;
    };
    std::vector<Edit> edits;
    for (auto &f : files)
        edits.push_back({f, {}, {}});
    Temp tmp;
    parallel_for(edits.size(), opt.jobs, [&](size_t i) {
        auto &change = edits[i];
        auto &f = change.path;
        if (fs::is_symlink(f) || !inside(project.root, f))
            fail("path", "refusing to format " + u8(f));
        auto original = read(f);
        auto rendered = f.extension() == ".toml"
                            ? format_toml(original, u8(f))
                            : invoke(tool("clang-format"),
                                     {"--style={BasedOnStyle: LLVM, IndentWidth: 4, ColumnLimit: "
                                      "100, SortIncludes: Never}",
                                      u8(f)},
                                     tmp.dir, "clang-format");
        // Keep a uniformly CRLF document in that style. Mixed endings still
        // require formatting, just as an inconsistent indentation change does.
        if (original.contains("\r\n")) {
            auto crlf = [](const string &input) {
                string result;
                for (char c : input) {
                    if (c == '\n' && !result.ends_with('\r'))
                        result += '\r';
                    result += c;
                }
                return result;
            };
            if (crlf(original) == original)
                rendered = crlf(rendered);
        }
        if (rendered != original) {
            change.before = std::move(original);
            change.after = std::move(rendered);
        }
    });
    std::erase_if(edits, [](const Edit &change) { return change.before == change.after; });
    if (!opt.format_check) {
        size_t saved = 0;
        try {
            for (auto &change : edits) {
                if (fs::is_symlink(change.path) || !inside(project.root, change.path) ||
                    read(change.path) != change.before)
                    fail("stale", "file changed during formatting: " + u8(change.path));
                write(change.path, change.after);
                ++saved;
            }
        } catch (...) {
            while (saved) {
                auto &change = edits[--saved];
                if (!fs::is_symlink(change.path) && inside(project.root, change.path) &&
                    read(change.path) == change.after)
                    write(change.path, change.before);
            }
            throw;
        }
    }
    if (opt.json) {
        bool ok = !opt.format_check || edits.empty();
        Json rows = Json::array();
        for (auto &change : edits) {
            auto first = std::mismatch(change.before.begin(), change.before.end(),
                                       change.after.begin(), change.after.end())
                             .first;
            rows.push_back({{"file", u8(change.path.lexically_relative(project.root))},
                            {"kind", change.path.extension() == ".toml" ? "toml" : "cpp"},
                            {"firstLine", std::count(change.before.begin(), first, '\n') + 1},
                            {"beforeSha256", hash(change.before)},
                            {"afterSha256", hash(change.after)}});
        }
        cout << json_text({{"format", "cx-fmt/1"},
                           {"schema", 1},
                           {"ok", ok},
                           {"status", ok ? "passed" : "needs-format"},
                           {"exitCode", ok ? 0 : 1},
                           {"check", opt.format_check},
                           {"examined", files.size()},
                           {"changed", edits.size()},
                           {"written", opt.format_check ? size_t(0) : edits.size()},
                           {"files", std::move(rows)}});
    } else
        for (auto &change : edits)
            cout << (opt.format_check ? "Would format  " : "Formatted  ")
                 << u8(change.path.lexically_relative(project.root)) << "\n";
    return opt.format_check && !edits.empty() ? 1 : 0;
}
} // namespace cx
