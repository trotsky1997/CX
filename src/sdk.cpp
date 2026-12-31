#include "sdk.hpp"
#include <iostream>
#include "sdk_profile_materials.hpp"
#include "sdk_native_descriptor.hpp"
#include "sdk_file_record.hpp"
#include "cxlib_wait.hpp"
#include "cppfront.hpp"
#include "cross.hpp"
#include "wasm.hpp"
#include "parallel.hpp"
#include <algorithm>
#include <regex>
#ifdef _WIN32
#include "digest.hpp"
#include <windows.h>
#include <deque>
#else
#include <unistd.h>
#endif

namespace cx {
namespace {
bool valid_id(const string &id) {
    return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == string::npos;
}
Path store_dir() {
    auto setting = env("CX_SDK_STORE");
    if (!setting.empty()) {
        if (!path(setting).is_absolute())
            fail("sdk", "CX_SDK_STORE must be absolute");
        return fs::weakly_canonical(path(setting));
    }
    Path nearest = fs::current_path();
    for (Path p = nearest;; p = p.parent_path()) {
        if (fs::is_regular_file(p / "cx.toml") || fs::is_directory(p / ".cx/toolchains"))
            nearest = p;
        if (p == p.root_path() || fs::is_directory(p / ".cx/toolchains"))
            break;
    }
    return local(nearest, ".cx/toolchains", "SDK store");
}
Path targets() {
    // Executable cross tools are selected by the user, never by a file from
    // a freshly cloned workspace.
    auto setting = env("CX_TARGET_STORE");
    if (setting.empty() && !env("CX_SDK_STORE").empty())
        setting = env("CX_SDK_STORE") + "/targets";
#ifdef _WIN32
    if (setting.empty() && !env("LOCALAPPDATA").empty())
        setting = env("LOCALAPPDATA") + "/CX/targets";
#endif
    if (setting.empty() && !env("XDG_DATA_HOME").empty())
        setting = env("XDG_DATA_HOME") + "/cx/targets";
    if (setting.empty() && !env("HOME").empty())
        setting = env("HOME") + "/.local/share/cx/targets";
    if (setting.empty() || !path(setting).is_absolute())
        fail("target", "set CX_TARGET_STORE to an absolute directory");
    return fs::weakly_canonical(path(setting));
}
Path locate(const string &id) {
    if (id.empty()) {
        auto active = env("CX_ACTIVE_SDK");
        if (active.empty())
            fail("sdk", "provide the path or installed id of a CX SDK");
        return fs::canonical(path(active));
    }
    if (valid_id(id))
        return local(store_dir(), id, "SDK");
    return fs::canonical(path(id));
}

#ifdef _WIN32
// FindFirstFileExW returns the name, type and size together. Hold the
// directories without FILE_SHARE_DELETE to pin ancestors while workers
// open regular files. The final handle is opened without following links.
class WindowsTree {
    struct Folder {
        HANDLE handle;
        explicit Folder(const Path &p)
            : handle(CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                 nullptr)) {
            if (handle == INVALID_HANDLE_VALUE)
                fail("sdk", "cannot open directory " + u8(p));
        }
        Folder(const Folder &) = delete;
        ~Folder() { CloseHandle(handle); }
    };
    struct Search {
        HANDLE handle;
        ~Search() {
            if (handle != INVALID_HANDLE_VALUE)
                FindClose(handle);
        }
    };
    std::deque<Folder> guards;
    bool index = false;
    struct Item {
        Path path, destination;
        const Json *record;
        uint64_t size;
    };
    std::vector<Item> items;
    const Json &files;
    void pin(const Path &dir) {
        auto &guard = guards.emplace_back(dir);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(guard.handle, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
                FILE_ATTRIBUTE_DIRECTORY)
            fail("integrity", "invalid SDK directory " + u8(dir));
    }
    void scan(const Path &dir, const string &prefix, const Path &dest) {
        pin(dir);
        if (!dest.empty())
            pin(dest);
        WIN32_FIND_DATAW entry{};
        Search it{FindFirstFileExW((dir / L"*").c_str(), FindExInfoBasic, &entry,
                                   FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH)};
        if (it.handle == INVALID_HANDLE_VALUE)
            fail("sdk", "cannot scan directory " + u8(dir));
        do {
            std::wstring_view name = entry.cFileName;
            if (name == L"." || name == L"..")
                continue;
            auto component = Path(name);
            auto key = prefix + u8(component);
            if (entry.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
                fail("integrity", "unexpected reparse point or device in SDK: " + key);
            if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                Path next;
                if (!dest.empty()) {
                    next = dest / component;
                    if (!CreateDirectoryW(next.c_str(), nullptr))
                        fail("sdk", "cannot create SDK directory " + key);
                }
                scan(dir / component, key + "/", next);
                continue;
            }
            if (key == "toolchain.json") {
                index = true;
                continue;
            }
            auto record = files.find(key);
            if (record == files.end())
                fail("integrity", "untracked SDK file " + key);
            sdk_require_file_record_shape(*record, key);
            uint64_t size = (uint64_t(entry.nFileSizeHigh) << 32) | entry.nFileSizeLow;
            if (record->contains("link") || size != record->at("size").get<uint64_t>() ||
                (component.extension() == L".exe") != record->at("executable").get<bool>())
                fail("integrity", "SDK file changed or missing: " + key);
            items.push_back(
                {dir / component, dest.empty() ? Path{} : dest / component, &*record, size});
        } while (FindNextFileW(it.handle, &entry));
        if (GetLastError() != ERROR_NO_MORE_FILES)
            fail("sdk", "cannot finish scanning " + u8(dir));
    }

  public:
    WindowsTree(const Path &root, const Json &inventory, const Path &dest) : files(inventory) {
        items.reserve(files.size());
        scan(root, {}, dest);
        if (!index || items.size() != files.size())
            fail("integrity", "missing SDK file in " + u8(root));
    }
    void verify() const {
        parallel_for(items.size(), 8, [&](size_t i) {
            auto &item = items[i];
            if (checked_file_hash(item.path, item.size, item.destination) !=
                item.record->at("sha256").get_ref<const string &>())
                fail("integrity", "SDK file changed or missing: " + u8(item.path));
        });
    }
};
#endif

Json inspect(const Path &root, const string &expected, bool deep, const string &target = {},
             const Path &stage = {}) {
    if (!stage.empty() &&
        (!deep || fs::is_symlink(stage) || !fs::is_directory(stage) || !fs::is_empty(stage)))
        fail("sdk", "SDK staging directory must be empty");
    auto index = root / "toolchain.json";
    if (fs::is_symlink(index) || !fs::is_regular_file(index) ||
        fs::file_size(index) > 64 * 1024 * 1024)
        fail("sdk", "missing or invalid toolchain.json in " + u8(root));
    auto contents = read(index);
    auto id = hash(contents);
    if (!expected.empty() && id != expected)
        fail("integrity", "unexpected SDK manifest digest in " + u8(root));
    auto doc = Json::parse(contents);
    bool cross = !target.empty() && target != host().id;
    sdk_require_host_descriptor(doc, host().id);
    if (cross && wasm_target(target)) {
        sdk_require_wasm_target_descriptor(doc, target, wasm_pack(target),
                                           u8(binary("bin/clang++")), u8(binary("bin/wasmtime")));
    } else if (cross)
        sdk_require_native_cross_descriptor(doc, target, windows_cross(target));
    else
        sdk_require_native_descriptor(doc, host().id, u8(binary("bin/cx")));
    const auto &files = doc.at("files");
    auto verify_file = [&](const string &key, const Json &record, Path &checked_parent) {
        sdk_require_file_record_shape(record, key);
        auto file = root / path(key);
        if (key.empty() || path(key).is_absolute() || key.find_first_of("\\\r\n") != string::npos ||
            u8(file.lexically_relative(root)) != key || key.contains(':'))
            fail("sdk", "invalid manifest entry " + key);
        for (auto &part : path(key))
            if (part == ".." || part == "." || part.empty())
                fail("sdk", "unsafe path " + key);
        auto parent = file.parent_path();
        if (checked_parent != parent) {
            if (!inside(root, parent) || fs::weakly_canonical(parent) != parent)
                fail("sdk", "invalid parent directory " + key);
            checked_parent = std::move(parent);
        }
        if (record.contains("link")) {
            if (!fs::is_symlink(file) ||
                u8(fs::read_symlink(file)) != record.at("link").get<string>() ||
                fs::read_symlink(file).is_absolute() || !inside(root, file) || !fs::exists(file))
                fail("integrity", "changed SDK symlink " + key);
        } else {
            if (!fs::is_regular_file(file) || fs::is_symlink(file) ||
                fs::file_size(file) != record.at("size").get<uintmax_t>() ||
                file_hash(file) != record.at("sha256").get<string>() ||
#ifdef _WIN32
                ((file.extension() == ".exe") != record.at("executable").get<bool>()))
#else
                ((::access(file.c_str(), X_OK) == 0) != record.at("executable").get<bool>()))
#endif
                fail("integrity", "SDK file changed or missing: " + key);
        }
    };
    const auto profile = sdk_profile_name(doc, cross);
    const bool core = !cross && profile == "core";
    if (core && (!doc.contains("parentSha256") || !doc.at("parentSha256").is_string() ||
                 !valid_id(doc.at("parentSha256").get<string>())))
        fail("sdk", "a core SDK requires CXC and the full SDK identity");
#ifdef _WIN32
    Strings entrypoints{"bin/cx.exe",
                        "bin/cx-clang-worker.exe",
                        "bin/g++.exe",
                        "bin/x86_64-w64-mingw32-g++.exe",
                        "bin/x86_64-w64-mingw32-gcc.exe",
                        "bin/clang++.exe",
                        "bin/clang-scan-deps.exe",
                        "lib/libstdc++.modules.json"};
    if (core)
        entrypoints = {"bin/cx.exe", "lib/cxc/bin/as.exe", "lib/cxc/bin/ld.exe",
                       "lib/cxc/bin/ar.exe", "lib/cxc/lib/libstdc++.modules.json"};
#else
    Strings entrypoints =
        cross ? Strings{"bin/aarch64-linux-gnu-g++-16", "usr/bin/aarch64-linux-gnu-g++-16",
                        "bin/qemu-aarch64-static",
                        "usr/lib/gcc-cross/aarch64-linux-gnu/16/libstdc++.modules.json",
                        "usr/aarch64-linux-gnu/lib/ld-linux-aarch64.so.1"}
              : Strings{"bin/cx", "sdk/usr/bin/bwrap", "sdk/usr/lib/ld-linux-x86-64.so.2",
                        "sdk/usr/lib/cx/bin/cx"};
#endif
    if (cross && wasm_target(target)) {
        entrypoints = {"share/wasi-sysroot/share/libc++/v1/std.cppm"};
        for (auto name : {"clang++", "clang-scan-deps", "wasm-ld", "wasm-component-ld", "llvm-ar",
                          "wasmtime", "wasm-tools"})
            entrypoints.push_back(u8(binary(Path("bin") / name)));
        for (auto preview : {"wasm32-wasip1", "wasm32-wasip2", "wasm32-wasip3"})
            for (auto part : {"libc.a", "crt1-command.o", "eh/libc++.a", "noeh/libc++.a"})
                entrypoints.push_back(string("share/wasi-sysroot/lib/") + preview + "/" + part);
    }
    if (cross && windows_cross(target)) {
        entrypoints = {"bin/cxc",
                       "bin/g++",
                       "share/cxc/sdk.json",
                       "share/cxc/library.json",
                       "share/cxc/gcc-source.json",
                       "share/cxc/cross-driver.json",
                       "libexec/gcc/x86_64-w64-mingw32/17.0.0/cc1plus",
                       "libexec/gcc/x86_64-w64-mingw32/17.0.0/cc1",
                       "x86_64-w64-mingw32/include",
                       "x86_64-w64-mingw32/bin/as",
                       "x86_64-w64-mingw32/bin/ld",
                       "x86_64-w64-mingw32/bin/ar",
                       "x86_64-w64-mingw32/bin/objcopy",
                       "x86_64-w64-mingw32/bin/strip",
                       "x86_64-w64-mingw32/bin/libgcc_s_seh-1.dll",
                       "x86_64-w64-mingw32/bin/libstdc++-6.dll",
                       "x86_64-w64-mingw32/bin/libwinpthread-1.dll",
                       "x86_64-w64-mingw32/bin/libatomic-1.dll",
                       "x86_64-w64-mingw32/bin/libgomp-1.dll",
                       "x86_64-w64-mingw32/lib/libstdc++.modules.json",
                       "include/c++/17.0.0/bits/std.cc",
                       "include/c++/17.0.0/cx/runtime.cppm"};
        if (files.contains("include/c++/17.0.0/cx/std.cppm"))
            for (auto part : Compiler::cxlib_headers)
                entrypoints.emplace_back(string("include/c++/17.0.0/") + part);
        require_wait_headers(entrypoints, root, files, "include/c++/17.0.0/");
        for (auto name : Compiler::runtime_archives)
            entrypoints.emplace_back(string("lib/gcc/x86_64-w64-mingw32/17.0.0/") + name);
    }
    if (!cross && doc.contains("cxc")) {
#ifdef _WIN32
        const string cxc_driver = "lib/cxc/bin/cxc.exe";
        entrypoints.push_back(cxc_driver);
        entrypoints.push_back("lib/cxc/libexec/gcc/x86_64-w64-mingw32/17.0.0/cc1plus.exe");
#else
        const string cxc_driver = "sdk/usr/lib/cx/lib/cxc/bin/cxc";
        entrypoints.push_back("bin/cxc");
        entrypoints.push_back(cxc_driver);
        entrypoints.push_back(
            "sdk/usr/lib/cx/lib/cxc/libexec/gcc/x86_64-pc-linux-gnu/17.0.0/cc1plus");
#endif
        auto check_digest = [&](const string &name, const string &key) {
            if (!files.contains(name) || !doc.contains(key) || !doc.at(key).is_string() ||
                files.at(name).value("sha256", "") != doc.at(key).get<string>())
                fail("integrity", "CXC component and recorded identity differ for " + name);
        };
        check_digest(cxc_driver, "cxcDriverSha256");
        check_digest(entrypoints.back(), "cxcFrontendSha256");
        const auto cpp2 = Cppfront(root / cxc_driver).inspect(root, Json::object(), false);
        if (doc.at("cxc") != cpp2.at("cxcVersion") ||
            doc.value("cxcCpp2ManifestSha256", Json()) != cpp2.at("componentManifestSha256") ||
            doc.value("cxcCpp2Sha256", Json()) != cpp2.at("executableSha256") ||
            doc.value("cxcCpp2Language", Json()) != cpp2.at("language") ||
            doc.value("cxcCpp2Revision", Json()) != cpp2.at("revision"))
            fail("integrity", "the built-in Cpp2 frontend differs from the complete CX SDK");
        const auto cxc_base =
            cxc_driver.substr(0, cxc_driver.size() - u8(binary("bin/cxc")).size());
        entrypoints.push_back(cxc_base + "share/cxc/sdk.json");
        entrypoints.push_back(cxc_base + "share/cxc/cpp2.json");
        for (const auto &[name, digest] : cpp2.at("componentFiles").items()) {
            const auto entry = cxc_base + name;
            if (!files.contains(entry) || files.at(entry).value("sha256", Json()) != digest)
                fail("integrity", "missing built-in CXC Cpp2 input in CX inventory: " + entry);
            entrypoints.push_back(entry);
        }
        if (core) {
#ifdef _WIN32
            const string base = "lib/cxc/";
            const string triple = "x86_64-w64-mingw32";
#else
            const string base = "sdk/usr/lib/cx/lib/cxc/";
            const string triple = "x86_64-pc-linux-gnu";
            entrypoints.insert(entrypoints.end(),
                               {"sdk/usr/bin/as", "sdk/usr/bin/ld", "sdk/usr/bin/ar",
                                base + "lib64/libstdc++.modules.json"});
#endif
            for (auto part : Compiler::runtime_archives)
                entrypoints.push_back(base + "lib/gcc/" + triple + "/17.0.0/" + part);
            for (const auto &part : {"freestanding.hpp", "runtime.cppm"})
                entrypoints.push_back(base + "include/c++/17.0.0/cx/" + part);
            if (files.contains(base + "include/c++/17.0.0/cx/std.cppm"))
                for (auto part : Compiler::cxlib_headers)
                    entrypoints.push_back(base + "include/c++/17.0.0/" + part);
            require_wait_headers(entrypoints, root, files, base + "include/c++/17.0.0/");
        }
    }
    sdk_require_declared_materials(files, entrypoints);
    Path last_parent;
    for (auto &entry : entrypoints) {
        if (!deep)
            verify_file(entry, files.at(entry), last_parent);
    }
    if (deep) {
#ifdef _WIN32
        WindowsTree(root, files, stage).verify();
        if (!stage.empty())
            write(stage / "toolchain.json", contents);
#else
        // Process consecutive runs of the sorted manifest together. A directory
        // usually contains many files. Share only the parent resolution within
        // one block, and still verify the size, type and digest of every file.
        std::vector<Json::const_iterator> entries;
        entries.reserve(files.size());
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            entries.push_back(it);
        constexpr size_t block = 64;
        parallel_for((entries.size() + block - 1) / block, 6, [&](size_t n) {
            Path checked;
            for (size_t i = n * block; i < std::min(entries.size(), (n + 1) * block); ++i)
                verify_file(entries[i].key(), entries[i].value(), checked);
        });
        for (auto &e : fs::recursive_directory_iterator(root)) {
            if (!fs::is_symlink(e.path()) && e.is_directory())
                continue;
            auto key = u8(e.path().lexically_relative(root));
            if (key != "toolchain.json" && !files.contains(key))
                fail("integrity", "untracked SDK file " + key);
        }
        if (!stage.empty())
            fs::copy(root, stage, fs::copy_options::recursive | fs::copy_options::copy_symlinks);
#endif
    }
    if (cross)
        return {{"id", id},
                {"path", u8(root)},
                {"target", target},
                {"compiler", doc.at("compiler")},
                {"host", host().id},
                {"runner",
                 windows_cross(target) ? Json(target_runner(target)) : doc.at("runnerVersion")},
                {"files", files.size()},
                {"verification", deep ? "all files" : "entry points"}};
    return {{"id", id},
            {"path", u8(root)},
            {"target", doc.at("platform")},
            {"profile", profile},
            {"compiler", doc.at("compiler")},
            {"clang", doc.at("clang")},
            {"cxc", doc.value("cxc", "")},
            {"cxcFrontendSha256", doc.value("cxcFrontendSha256", "")},
            {"cxcDriverSha256", doc.value("cxcDriverSha256", "")},
            {"cx", doc.at("cx")},
            {"files", files.size()},
            {"verification", deep ? "all files" : "entry points"}};
}
Json install(const Options &o, const Path &store, const string &requested) {
    const bool cross = !requested.empty() && requested != host().id;
    if (o.source.empty() || !valid_id(o.expected))
        fail("sdk", "supply the unpacked SDK directory and the trusted toolchain.json SHA-256 via "
                    "--sha256");
    auto source = fs::canonical(path(o.source));
    if (inside(source, store))
        fail("sdk", "choose CX_SDK_STORE outside the unpacked SDK");
    if (o.command == "target" && o.target.empty())
        fail("target", "supply a target preset");
    Json result;
    auto destination = store / o.expected;
    fs::create_directories(store);
    Lock guard(store / ".install.lock");
    if (!fs::exists(destination)) {
        auto stage = store / ("new-" + nonce());
        if (!fs::create_directory(stage))
            fail("sdk", "cannot reserve install directory");
        try {
            result = inspect(source, o.expected, true, requested, stage);
            inspect(stage, o.expected, true, requested);
            fs::rename(stage, destination);
        } catch (...) {
            std::error_code ec;
            fs::remove_all(stage, ec);
            throw;
        }
    } else {
        result = inspect(source, o.expected, true, requested);
        inspect(destination, o.expected, true, requested);
    }
    if (cross)
        write(store / (wasm_pack(o.target) + ".active"), o.expected + "\n");
    result["path"] = u8(destination);
    return result;
}

void print(const Json &data, bool json) {
    if (json) {
        std::cout << data.dump(2) << "\n";
        return;
    }
    for (auto &row : data) {
        std::cout << row.at("id").get<string>() << "  " << row.at("target").get<string>() << "  "
             << row.value("compiler", "") << "  " << row.value("path", "") << "  "
             << row.value("verification", "") << "\n";
    }
}
} // namespace
Json packaged_cxc_driver(const Path &selected) {
#ifdef _WIN32
    (void)selected;
    return nullptr;
#else
    if (selected.filename() != "cxc" || selected.parent_path().filename() != "bin")
        return nullptr;
    const auto root = selected.parent_path().parent_path();
    const auto inventory = root / "toolchain.json";
    if (!fs::exists(fs::symlink_status(inventory)))
        return nullptr;
    if (fs::canonical(selected) != selected ||
        !fs::equivalent(selected, local(root, "bin/cxc", "CX SDK CXC launcher")))
        fail("sdk", "unexpected CX SDK CXC launcher location");
    // This checks the ordinary SDK entry points (including the selected launcher),
    // actual inner driver, and complete Cpp2 component. Its recursive Cppfront
    // inspection names the inner driver directly.
    const auto sdk = inspect(root, "", false);
    if (sdk.value("cxc", "").empty())
        fail("sdk", "the selected CX SDK has no CXC component");
    const auto inner = local(root, "sdk/usr/lib/cx/lib/cxc/bin/cxc", "CX SDK CXC driver");
    return {{"driver", u8(inner)}, {"launcher", u8(selected)},
            {"launcherSha256", file_hash(selected)}, {"sdkManifest", u8(inventory)},
            {"sdkManifestSha256", sdk.at("id")}};
#endif
}
bool target_installed(const string &id) {
    if (id == host().id)
        return true;
    if (!windows_cross(id) && !wasm_target(id) && (id != "linux-arm64" || host().id != "linux-x64"))
        return false;
    try {
        auto file = targets() / (wasm_pack(id) + ".active");
        if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > 65)
            return false;
        auto ref = trim(read(file));
        return valid_id(ref) && fs::is_regular_file(targets() / ref / "toolchain.json");
    } catch (const std::exception &) {
        return false;
    }
}
Path target_bundle(const string &id, string &digest, bool deep) {
    if (id.empty() || id == host().id)
        return {};
    if (!target_installed(id))
        fail("target", "missing " + id + " target pack. Use cx target add " + id +
                           " --from DIR --sha256 DIGEST");
    digest = trim(read(targets() / (wasm_pack(id) + ".active")));
    if (!valid_id(digest))
        fail("target", "invalid target selection");
    auto root = local(targets(), digest, "installed target");
    if (fs::is_symlink(root))
        fail("target", "target root must be a directory");
    inspect(root, digest, deep, id);
    return root;
}
string active_sdk() {
    auto active = env("CX_ACTIVE_SDK");
    if (active.empty())
        return {};
    auto file = path(active) / "toolchain.json";
    if (!fs::is_regular_file(file))
        fail("sdk", "cannot locate active SDK metadata");
    return file_hash(file);
}
Json export_sdk_files(const Path &stage, const string &target) {
    auto root = locate("");
    auto id = active_sdk();
    if (!valid_id(id))
        fail("sdk", "export from the active CX SDK to include tools");
    auto save = [&](const Path &source, const string &digest, const string &role,
                    const string &machine) {
        if (inside(source, stage))
            fail("sdk", "choose an offline bundle outside its SDK");
        auto dest = stage / "tools" / role;
        if (!fs::create_directories(dest))
            fail("sdk", "cannot reserve SDK output");
        inspect(source, digest, true, machine, dest);
        inspect(dest, digest, true, machine);
    };
    Json tools = {{"host", host().id}, {"target", target}, {"sdk", id}};
    save(root, id, "sdk", "");
    if (target != host().id) {
        string digest;
        auto location = target_bundle(target, digest, false);
        save(location, digest, "target", target);
        tools["targetPack"] = digest;
    }
    return tools;
}
void install_sdk_files(const Path &dir, const Json &tools, const Json &request,
                       const string &target) {
    if (tools.at("host") != host().id || tools.at("target") != target)
        fail("bundle", "tool selection mismatch");
    string sdk = tools.at("sdk");
    if (!valid_id(sdk))
        fail("bundle", "invalid bundled SDK digest");
    for (auto &[name, member] : request.at("packages").items()) {
        auto selection = member.at("config").value("toolchain", Json::object());
        if (selection.contains("sdk") && selection.at("sdk") != sdk)
            fail("bundle", "bundled SDK differs from the pin for " + name);
    }
    auto host_path = local(dir, "tools/sdk", "bundled SDK");
    // Bind the compiler to the lock first. install() checks the entire host
    // again while staging it, before it can become visible to a consumer.
    auto host_data = inspect(host_path, sdk, false);
    Options native;
    native.command = "toolchain";
    native.action = "install";
    native.source = u8(host_path);
    native.expected = sdk;
    Options cross;
    if (target != host().id) {
        string pack = tools.at("targetPack");
        if (!valid_id(pack) || request.at("compiler").at("targetPack") != pack)
            fail("bundle", "the target SDK differs from the lock");
        auto path = local(dir, "tools/target", "bundled target");
        auto metadata = inspect(path, pack, true, target);
        auto &expected = request.at("compiler");
        if (metadata.at("compiler") !=
            expected.at("family").get<string>() + " " + expected.at("version").get<string>())
            fail("bundle", "target compiler version differs from the lock");
        for (auto &[name, member] : request.at("packages").items()) {
            if (member.at("role") != "target")
                continue;
            auto cfg = member.at("config").value("toolchain", Json::object());
            if (cfg.contains("targetSdk") && cfg.at("targetSdk") != pack)
                fail("bundle", "bundled target differs from the pin for " + name);
        }
        cross.command = "target";
        cross.action = "add";
        cross.source = u8(path);
        cross.expected = pack;
        cross.target = target;
    }
    if (target == host().id || request.contains("hostCompiler")) {
        auto compiler = request.at(target == host().id ? "compiler" : "hostCompiler");
        auto expected_version = compiler.at("version").get<string>();
        if (compiler.at("family") == "cxc" &&
            (host_data.value("cxc", "") != expected_version ||
             host_data.value("cxcDriverSha256", "") != compiler.value("driverSha256", "") ||
             host_data.value("cxcFrontendSha256", "") != compiler.value("frontendSha256", "")))
            fail("bundle", "CXC version, driver or frontend differs from the lock");
        if (compiler.at("family") == "gcc" && host_data.at("compiler") != expected_version)
            fail("bundle", "native GCC version differs from the lock");
        if (compiler.at("family") == "clang" &&
            !host_data.at("clang").get<string>().contains(expected_version))
            fail("bundle", "native Clang version differs from the lock");
    }
    install(native, store_dir(), {});
    if (target != host().id)
        install(cross, targets(), target);
    std::cerr << " Restored tools. Select cx +" << sdk << " build --locked --offline";
    if (target != host().id)
        std::cerr << " --target " << target;
    std::cerr << "\n";
}
void exec_sdk(const string &id, Strings args) {
    if (!valid_id(id))
        fail("sdk", "use a complete SDK id shown by cx toolchain list");
    auto sdk = locate(id);
    inspect(sdk, id, false);
#ifdef _WIN32
    auto result = run_process(binary(sdk / "bin/cx"), args, fs::current_path(), false);
    std::exit(result.status);
#else
    string program = u8(sdk / "bin/cx");
    std::vector<char *> raw{program.data()};
    for (auto &a : args)
        raw.push_back(a.data());
    raw.push_back(nullptr);
    ::execv(raw.at(0), raw.data());
    fail("sdk", "cannot start " + program);
#endif
}
int manage_sdk(const Options &o) {
    bool cross = o.command == "target" && !o.target.empty() && o.target != host().id;
    auto store = cross ? targets() : store_dir();
    auto requested = cross ? o.target : string{};
    if (cross && !windows_cross(o.target) && !wasm_target(o.target) &&
        (o.target != "linux-arm64" || host().id != "linux-x64"))
        fail("target", "no target pack provider for " + o.target + " on " + host().id);
    if (o.command == "target" && o.action == "verify") {
        if (!cross)
            fail("target", "use cx toolchain verify for a native SDK");
        if (!target_installed(o.target))
            fail("target", "no installed pack for " + o.target);
        auto id = trim(read(store / (wasm_pack(o.target) + ".active")));
        if (!valid_id(id) || (!o.expected.empty() && o.expected != id))
            fail("integrity", "unexpected target pack");
        print(Json::array({inspect(local(store, id, "target"), id, true, requested)}), o.json);
        return 0;
    }
    if (o.action == "list") {
        Json list = Json::array();
        if (fs::is_directory(store))
            for (auto &folder : fs::directory_iterator(store)) {
                auto id = u8(folder.path().filename());
                if (folder.is_directory() && !fs::is_symlink(folder.path()) && valid_id(id))
                    list.push_back(inspect(folder.path(), id, false));
            }
        for (auto family : {"cxc", "gcc", "clang"}) {
            try {
                Compiler c(family);
                list.push_back({{"id", string("system-") + family},
                                {"target", host().id},
                                {"compiler", c.version},
                                {"path", u8(c.exe)},
                                {"verification", "driver version and target"}});
            } catch (const internal::Failure &) {
            }
        }
        if (!env("CX_ACTIVE_SDK").empty()) {
            auto active = locate("");
            bool found = false;
            for (auto &entry : list) {
                if (entry.at("path") == u8(active)) {
                    entry["active"] = true;
                    found = true;
                }
            }
            if (!found) {
                auto entry = inspect(active, "", false);
                entry["active"] = true;
                list.push_back(std::move(entry));
            }
        }
        print(list, o.json);
        return 0;
    }
    if (o.action == "verify") {
        auto selected = locate(o.source);
        auto result = inspect(selected, valid_id(o.source) ? o.source : o.expected, true);
        print(Json::array({result}), o.json);
        return 0;
    }
    if (o.action != "install" && o.action != "add")
        fail("sdk", "unknown SDK action");
    auto result = install(o, store, requested);
    print(Json::array({result}), o.json);
    return 0;
}
} // namespace cx
