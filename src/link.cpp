#include "build_state.hpp"
#include <iostream>
#include "cross.hpp"
#include "cuda.hpp"
#include "link.hpp"
#include "native_cxc_profile.hpp"
#include "native_link_profile.hpp"
#include "native_executable_link_gate.hpp"
#include "native_sdk_discovery.hpp"
#include "wasm.hpp"
#include "inputs.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <syncstream>

namespace cx {
namespace {
struct TemporaryFiles {
    Path stage, dependency;
    Path pending_dir{};
    Path facts{};
#ifdef _WIN32
    Path response{};
#endif
    ~TemporaryFiles() {
        std::error_code ec;
        fs::remove(stage, ec);
        fs::remove(dependency, ec);
        if (!facts.empty())
            fs::remove(facts, ec);
        if (!pending_dir.empty())
            fs::remove(pending_dir, ec);
#ifdef _WIN32
        if (!response.empty())
            fs::remove(response, ec);
#endif
    }
};

string dependency_file_argument(const Path &file) {
#ifdef _WIN32
    // GNU ld's depfile writer has a different path boundary from its BFD output
    // writer. Keep the logical path for receipts/readback; extend only this
    // native tool argument, including when its working directory is already long.
    auto native = fs::absolute(file).lexically_normal();
    native.make_preferred();
    auto spelling = native.native();
    if (!spelling.starts_with(L"\\\\?\\") && !spelling.starts_with(L"\\\\.\\"))
        spelling = spelling.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + spelling.substr(2)
                                               : L"\\\\?\\" + spelling;
    // generic_u8string would rewrite the API prefix separators to //?/.
    const auto encoded = Path(spelling).u8string();
    return "--dependency-file=" +
           string(reinterpret_cast<const char *>(encoded.data()), encoded.size());
#else
    return "--dependency-file=" + u8(file.filename());
#endif
}

Path binutil(const Compiler &compiler, const string &name) {
    if (windows_cross(compiler))
        return mingw_tool(compiler.target_root, name);
    if (!compiler.target_root.empty()) {
        auto file = compiler.target_root / "bin" / ("aarch64-linux-gnu-" + name);
        if (fs::is_regular_file(file))
            return file;
        file = compiler.target_root / "usr/aarch64-linux-gnu/bin" / name;
        if (fs::is_regular_file(file))
            return file;
    }
    if (compiler.family == "cxc") {
        auto adjacent = binary(compiler.exe.parent_path() / name);
        if (fs::is_regular_file(adjacent))
            return adjacent;
    }
    return tool(name);
}

// Preserve the input identity of restored, byte-for-byte identical CXC tools.
// In particular, a Windows file's ChangeTime can move without any write.
string tool_identity(const Compiler &compiler, const Path &tool) {
    // target_bundle verified the driver and llvm-ar bytes against this digest.
    if (compiler.wasm && !compiler.target_id.empty() &&
        (tool == compiler.exe || tool == binary(compiler.target_root / "bin/llvm-ar")))
        return compiler.target_id;
    if (compiler.family == "cxc" && !compiler.driver_digest.empty()) {
        if (tool == compiler.exe)
            return compiler.driver_digest;
#ifdef _WIN32
        if (tool.parent_path() == compiler.exe.parent_path() && fs::is_regular_file(tool))
            return file_hash(tool);
#endif
    }
    return file_identity(tool);
}

// wasm-ld and wasm-component-ld do not return a GNU ld dependency file.
// Check the selected sysroot and compiler resource libraries against the
// pinned manifest. A timestamp-only restore must not change the receipt.
// Conversely, checking just size and mtime could reuse a modified library.
string wasm_search_key(const Compiler &cc, const string &environment) {
    auto contents = read(cc.target_root / "toolchain.json");
    if (cc.target_id.empty() || hash(contents) != cc.target_id)
        fail("integrity", "WebAssembly target manifest changed before linking");
    auto manifest = Json::parse(contents);
    auto library = [](const string &name) {
        return name.ends_with(".a") || name.ends_with(".o") || name.ends_with(".so");
    };
    auto sysroot = "share/wasi-sysroot/lib/" + cc.wasm->triple + "/";
    std::map<string, string> pending;
    for (const auto &[name, item] : manifest.at("files").items())
        if ((name.starts_with(sysroot) || name.starts_with("lib/clang/")) && library(name))
            pending.emplace(name, item.at("sha256").get<string>());
    for (const auto &dir : {cc.target_root / "share/wasi-sysroot/lib" / path(cc.wasm->triple),
                            cc.target_root / "lib/clang"}) {
        if (!fs::is_directory(dir))
            continue;
        if (fs::weakly_canonical(dir) != dir)
            fail("integrity", "redirected WebAssembly library directory " + u8(dir));
        for (const auto &entry : fs::recursive_directory_iterator(dir)) {
            auto name = u8(entry.path().lexically_relative(cc.target_root));
            if (entry.is_symlink())
                fail("integrity", "redirected WebAssembly library input " + name);
            if (!library(name))
                continue;
            auto expected = pending.find(name);
            if (expected == pending.end() || !entry.is_regular_file() ||
                file_hash(entry.path()) != expected->second)
                fail("integrity", "unverified WebAssembly library input " + name);
            pending.erase(expected);
        }
    }
    if (!pending.empty())
        fail("integrity", "missing WebAssembly library input " + pending.begin()->first);
    return hash("wasm-link-search-v2\n" + cc.target_id + environment);
}

// Detect additions to the library search path (including previously absent directories).
// Persist only the driver's search list. Recompute all directory identities on every invocation.
string search_key(const Path &root, const Compiler &cc, const string &environment,
                  const Path &cwd) {
    if (cc.wasm)
        return wasm_search_key(cc, environment);
    auto linker = binutil(cc, "ld");
#ifdef _WIN32
    if (cc.clang || (cc.cuda && cc.cuda->clang))
        linker = binutil(cc, "ld.lld");
#endif
    auto seed =
        hash(Json::array({"link-search-v3", environment, u8(cc.exe), tool_identity(cc, cc.exe),
                          u8(linker), tool_identity(cc, linker), env("LD_RUN_PATH"),
                          env("LDEMULATION"), env("GNUTARGET"), env("LD_OPTIONS"), env("TMPDIR"),
                          file_identity("/usr/lib/gcc"), file_identity("/usr/lib/clang")})
                 .dump());
    auto record = artifact(root, "search/" + seed + ".libraries", "link search paths");
    string data;
    if (fs::is_regular_file(record) && !fs::is_symlink(record))
        data = read(record);
    if (data.empty()) {
        auto reply = run_process(cc.exe, {"-print-search-dirs"}, cwd);
        if (reply.status)
            return {};
        std::istringstream output(reply.out);
        string line;
        while (std::getline(output, line))
            if (line.starts_with("libraries: =")) {
                data = trim(line.substr(12));
                break;
            }
        if (data.empty())
            return {};
        write(record, data);
    }
#ifndef _WIN32
    data += ":/lib:/lib64:/usr/lib:/usr/lib64:/usr/local/lib:/usr/local/lib64";
#else
    data += ";" + u8(cc.exe.parent_path()) + ";" + u8(cc.exe.parent_path().parent_path() / "lib");
#endif
    auto libs = env("LIBRARY_PATH");
    if (!libs.empty()) {
        if (libs.starts_with(path_separator) || libs.ends_with(path_separator) ||
            libs.contains(string(2, path_separator)))
            return {};
        data += path_separator + libs;
    }
    std::set<string> dirs;
    std::istringstream stream(data);
    for (string dir; std::getline(stream, dir, path_separator);) {
        auto candidate = path(dir);
#ifdef _WIN32
        // MinGW emits drive-rooted search entries such as /mingw/lib.
        // Resolve against the actual child working drive, not CX's drive.
        if (candidate.has_root_directory() && !candidate.has_root_name() &&
            cwd.root_name().native().size() == 2)
            candidate = cwd.root_name() / candidate;
#endif
        if (dir.empty() || !candidate.is_absolute())
            return {};
        dirs.insert(u8(candidate));
    }
    string result = seed;
    for (auto &dir : dirs)
        result += "\n" + dir + "\t" + file_identity(dir);
    return hash(result);
}

// GNU ld emits one file per line without escaping internal spaces, followed by phony rules.
// Other depfile layouts and disappearing generated inputs disable reuse for that invocation.
bool read_link_inputs(const Path &file, const Path &cwd, const Strings &args, string &deps) {
    if (!fs::is_regular_file(file) || fs::is_symlink(file))
        return false;
    auto bytes = read(file);
#ifdef _WIN32
    bytes.erase(std::remove(bytes.begin(), bytes.end(), '\r'), bytes.end());
#endif
    std::istringstream list(bytes);
    string line;
    if (!std::getline(list, line) || !line.ends_with(": \\"))
        return false;
    std::set<string> objects, files;
    for (auto &arg : args)
        if (!arg.empty() && arg.front() != '-') {
            Path object = path(arg);
            if (!object.is_absolute())
                object = cwd / object;
            objects.insert(u8(object));
        }
    bool done = false;
    while (std::getline(list, line)) {
        if (!line.starts_with("  "))
            return false;
        line.erase(0, 2);
        bool more = line.ends_with(" \\");
        if (more)
            line.resize(line.size() - 2);
        if (line.empty() || line.contains('\r') || line.contains('\0'))
            return false;
        auto entry = path(line);
        if (!entry.is_absolute())
            entry = cwd / entry;
        if (!fs::is_regular_file(entry))
            return false;
        if (!objects.contains(u8(entry)))
            files.insert(u8(entry));
        if (!more) {
            done = true;
            break;
        }
    }
    if (!done)
        return false;
    for (auto &item : files)
        deps += item + "\n";
    return true;
}
#ifdef _WIN32
// CreateProcessW limits command lines to 32767 UTF-16 code units. Preserve
// the original ordered argument list in the link receipt and dependency scan.
Strings link_invocation(const Strings &args, const Path &cwd, TemporaryFiles &temp) {
    size_t estimate = 0;
    for (const auto &arg : args)
        estimate += arg.size() + 3;
    if (estimate < 24576)
        return args;
    string data;
    data.reserve(estimate);
    for (auto &arg : args) {
        if (arg.find_first_of("\r\n") != string::npos || arg.find('\0') != string::npos)
            fail("link", "control character in response file");
        data += '"';
        for (char c : arg) {
            if (c == '\\' || c == '"')
                data += '\\';
            data += c;
        }
        data += "\"\n";
    }
    temp.response = cwd / (".cx-" + nonce() + ".rsp");
    write(temp.response, data);
    return {"@" + u8(temp.response.filename())};
}
// MinGW LLD reports opened files as well as the members extracted from them.
// Only accept a member after observing its parent. Unknown formats disable reuse.
bool trace_coff(const Path &driver, const Strings &args, const Path &cwd, const string &name,
                string &deps, TemporaryFiles &temp) {
    auto r = run_process(driver, link_invocation(args, cwd, temp), cwd);
    std::istringstream stream(r.err);
    string message;
    bool complete = true;
    std::set<string> files, archives, explicit_files, imports;
    auto resolve = [&](const string &spelling) {
        auto file = path(spelling);
        return file.is_absolute() ? file : cwd / file;
    };
    bool whole = false;
    for (const auto &arg : args) {
        if (arg == "-Wl,--whole-archive")
            whole = true;
        if (arg == "-Wl,--no-whole-archive")
            whole = false;
        if (arg.empty() || arg.front() == '-')
            continue;
        auto file = resolve(arg);
        explicit_files.insert(u8(file));
        // LLD reports a whole archive as 'engine.a(member.o)' without a
        // separate line for its parent. Record that parent explicitly. Thin
        // archives can depend on additional paths and cannot use this rule.
        if (whole && file.extension() == ".a") {
            std::ifstream input(file, std::ios::binary);
            char magic[8];
            if (!input.read(magic, sizeof magic) ||
                std::string_view(magic, sizeof magic) != "!<arch>\n") {
                complete = false;
                continue;
            }
            files.insert(u8(file));
            archives.insert(u8(file.filename()));
        }
    }
    constexpr std::string_view prefix = "ld.lld: Reading ";
    for (string row; std::getline(stream, row);) {
        if (row.ends_with('\r'))
            row.pop_back();
        if (!row.starts_with(prefix)) {
            if (!row.starts_with("ld.lld: ") || row.starts_with("ld.lld: warning: ") || r.status)
                message += row + "\n";
            continue;
        }
        auto label = row.substr(prefix.size());
        auto member = label.rfind('(');
        if (label.ends_with(')') && member != string::npos) {
            auto owner = label.substr(0, member);
            if (archives.contains(owner))
                continue;
            // CXC adds winpthreads as a whole archive for static MinGW. Its
            // members appear without a parent line, outside the caller's argv.
            if (owner == "libwinpthread.a" && driver.filename() == binary("cxc")) {
                auto reply = run_process(driver, {"-print-file-name=" + owner}, cwd);
                auto p = path(trim(reply.out));
                if (!reply.status && p.is_absolute() && p.filename() == path(owner) &&
                    fs::is_regular_file(p)) {
                    std::ifstream input(p, std::ios::binary);
                    char magic[8];
                    if (input.read(magic, sizeof magic) &&
                        std::string_view(magic, sizeof magic) == "!<arch>\n") {
                        files.insert(u8(p));
                        archives.insert(owner);
                        continue;
                    }
                }
            }
        }
        auto file = resolve(label);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec) || ec) {
            // LLD first opens a DLL by its real path, then reports one synthetic
            // import object per symbol with only the DLL basename. The parent
            // must already be a tracked dependency. Unknown rows disable reuse.
            if (imports.contains(label) && (!ec || ec == std::errc::no_such_file_or_directory))
                continue;
            complete = false;
            continue;
        }
        auto leaf = u8(file.filename());
        if (file.extension() == ".dll") {
            imports.insert(leaf);
            files.insert(u8(file));
        } else {
            archives.insert(leaf);
            if (!explicit_files.contains(u8(file)))
                files.insert(u8(file));
        }
    }
    if (r.status)
        fail("compiler", "linking " + name + " failed (exit " + std::to_string(r.status) + ")\n" +
                             trim(message + "\n" + r.out));
    if (!message.empty())
        std::cerr << message;
    if (!complete || files.empty())
        return false;
    for (auto &item : files)
        deps += item + "\n";
    return true;
}
#endif
string resolved_key(const string &id, const string &dirs, const string &deps) {
    if (dirs.empty())
        return {};
    std::istringstream stream(deps);
    string inputs;
    for (string file; std::getline(stream, file);) {
        if (!path(file).is_absolute() || !fs::is_regular_file(path(file)))
            return {};
        auto mark = file_identity(path(file));
        if (mark == "-")
            return {};
        inputs += file + "\t" + mark + "\n";
    }
    return hash(id + dirs + inputs);
}
void set_executable(const Path &file) {
    auto mode = fs::status(file).permissions();
    auto add = fs::perms::owner_exec;
    if ((mode & fs::perms::group_read) != fs::perms::none)
        add |= fs::perms::group_exec;
    if ((mode & fs::perms::others_read) != fs::perms::none)
        add |= fs::perms::others_exec;
    if ((mode & add) != add)
        fs::permissions(file, add, fs::perm_options::add);
}
} // namespace

LinkResult link_product(const Path &root, const Compiler &compiler, const Options &opt,
                        const string &environment, const Path &output, const Path &driver,
                        const Strings &command, const Strings &objects, const string &kind,
                        const Strings &strip) {
    auto started = std::chrono::steady_clock::now();
    const bool archive = kind == "static";
    const bool independent_native = native_cxc_sdk(compiler);
    if (independent_native && !native_executable_link_gate(kind,!strip.empty(),driver==compiler.exe))
        fail("link", "independent Native CXC requires an unstripped source-only application or test executable link");
    const bool executable = !archive && kind != "objects" && !compiler.wasm;
    const auto cwd = output.parent_path();
    auto name = u8(output.filename());
    TemporaryFiles temp{cwd / path(name + ".pending"), cwd / path(name + ".link-deps")};
    if (independent_native)
        temp.facts = cwd / path(name + ".native-link-facts.json");
    const bool pe = !compiler.wasm && (windows_cross(compiler) || host().os == "windows");
    // The PE export directory records the DLL basename. Never embed a staging
    // suffix in an import table consumed by a different linker.
    if (pe && output.extension() == ".dll") {
        auto parent = cwd / (".link-" + nonce());
        if (!fs::create_directory(parent))
            fail("link", "cannot prepare DLL output directory");
        temp.pending_dir = parent;
        temp.stage = parent / output.filename();
    }
    for (const auto &file : {temp.stage, temp.dependency, temp.facts}) {
        if (file.empty()) continue;
        if (fs::is_symlink(file) || (fs::exists(file) && !fs::is_regular_file(file)))
            fail("link", "invalid staging file");
        if (fs::exists(file))
            fs::remove(file);
    }
    auto strip_tool = strip.empty() ? Path{} : binutil(compiler, "strip");
    auto id = hash(Json::array({
#ifdef _WIN32
                                   "coff-link-v6",
#else
                                   "link-v4",
#endif
                                   u8(output), u8(driver), tool_identity(compiler, driver),
                                   compiler.data(), kind, command, objects, strip,
                                   strip.empty() ? "" : tool_identity(compiler, strip_tool)})
                       .dump());
    auto search =
        independent_native ? string{} :
        archive ? hash("archive-" + environment) : search_key(root, compiler, environment, cwd);
    std::optional<Json> native_link;
    auto report = [&](const string &state, const string &digest, const string &deps,
                      const string &key) {
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                           std::chrono::steady_clock::now() - started)
                           .count();
        auto result = LinkResult{state,
                          digest,
                          {{"status", state},
                           {"key", key},
                           {"outputSha256", digest},
                           {"microseconds", elapsed},
                           {"inputs", objects.size()},
                           {"externalInputs", std::count(deps.begin(), deps.end(), '\n')},
                           {"cacheable", !key.empty()},
                           {"cacheReason", independent_native ? "native-link-cache-receipt-unavailable" : ""}}};
        if (native_link) result.details["nativeLink"] = *native_link;
        return result;
    };
    if (!opt.force && !search.empty()) {
        auto prior = Receipt::shared(root, id, search);
        if (!prior.key.empty() && prior.key == resolved_key(id, search, prior.deps)) {
            if (fs::is_regular_file(output) && !fs::is_symlink(output) &&
                file_hash(output) == prior.output) {
                if (executable)
                    set_executable(output);
                return report("cached", prior.output, prior.deps, prior.key);
            }
            if (restore_action(root, prior.key, {temp.stage}) &&
                file_hash(temp.stage) == prior.output) {
                if (executable)
                    set_executable(temp.stage);
                fs::rename(temp.stage, output);
                if (verbose)
                    std::osyncstream(std::cerr) << " Restore  " << name << "\n";
                return report("restored", prior.output, prior.deps, prior.key);
            }
            if (fs::exists(temp.stage))
                fs::remove(temp.stage);
        }
    }
    std::osyncstream(std::cerr) << (archive ? " Archive  " : "    Link  ") << name << "\n";
    Strings args = command;
    if (independent_native) {
        if (std::count(args.begin(),args.end(),"--backend=native")!=1 ||
            std::count(args.begin(),args.end(),"--compile-device=cpu")!=1 ||
            std::count(args.begin(),args.end(),"--linker=cxclinker")!=1 ||
            std::count(args.begin(),args.end(),native_sdk_sysroot_argument(compiler.native_sdk_discovery))!=1)
            fail("link", "independent Native link requires explicit CPU cxclinker and selected SDK sysroot");
        args.insert(args.end(), {"--link-facts", u8(temp.facts)});
    }
    string deps, key;
    bool traced = false;
    if (!temp.pending_dir.empty()) {
        auto it = std::find(args.begin(), args.end(), "-o");
        if (it == args.end() || it + 1 == args.end())
            fail("link", "no DLL output in command");
        *(it + 1) = u8(temp.stage);
    }
    if (!archive && pe)
        args.push_back("-Wl,--no-insert-timestamp");
#ifdef _WIN32
    if (!archive && !compiler.wasm && kind != "objects" &&
        (compiler.clang || (compiler.cuda && compiler.cuda->clang))) {
        if (std::find(args.begin(), args.end(), "-fuse-ld=lld") == args.end())
            args.push_back("-fuse-ld=lld");
        args.push_back("-Wl,--Xlink=/verbose");
        traced = trace_coff(driver, args, cwd, name, deps, temp);
    } else
#endif
    {
        if (!independent_native && !archive && !compiler.wasm)
            args.insert(args.end(),
                        {"-Xlinker", dependency_file_argument(temp.dependency)});
#ifdef _WIN32
        invoke(driver, link_invocation(args, cwd, temp), cwd, "linking " + name);
#else
        invoke(driver, args, cwd, "linking " + name);
#endif
    }
    if (!strip.empty()) {
        Strings flags = strip;
        flags.insert(flags.begin(), u8(temp.stage));
        invoke(strip_tool, flags, cwd, "stripping " + name);
    }
    if (!fs::is_regular_file(temp.stage) || fs::is_symlink(temp.stage))
        fail("link", "linker created no regular product");
    if (independent_native) {
        // Fresh sidecar and product must both be present before publication.
        // No previous receipt or existing executable can substitute for either.
        if (fs::is_symlink(temp.facts) || !fs::is_regular_file(temp.facts) ||
            fs::file_size(temp.facts)>native_link_report_limit)
            fail("link", "CXCfronted did not produce a valid native link proof");
        native_link = native_link_report(read(temp.facts), fs::file_size(temp.stage), compiler.native_sdk_discovery);
        if (!native_link || (fs::status(temp.stage).permissions() & fs::perms::owner_exec)==fs::perms::none)
            fail("link", "CXCfronted native link proof or executable is invalid");
    }
    if (compiler.wasm && !archive && kind != "objects")
        validate_wasm(compiler.target_root, temp.stage, compiler.wasm->target);
    auto digest = file_hash(temp.stage);
    if (!independent_native && (archive || compiler.wasm || traced ||
        read_link_inputs(temp.dependency, cwd, command, deps))) {
        key = resolved_key(id, search, deps);
        if (!key.empty()) {
            store_action(root, key, {temp.stage});
            Receipt{id, search, key, digest, deps}.share(root);
        }
    }
    fs::rename(temp.stage, output);
    // Only the explicit bootstrap transaction owns the validated raw
    // sidecar after this function returns. Every failure keeps RAII cleanup.
    if(independent_native && opt.execution_mode=="ordinary-native" && opt.bootstrap_stage=="S40")
        temp.facts=Path{};
    return report("linked", digest, deps, key);
}
} // namespace cx
