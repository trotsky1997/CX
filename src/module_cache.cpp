// SPDX-License-Identifier: Apache-2.0
#include "module_cache.hpp"
#include <iostream>
#include "inputs.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>
#include <syncstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cx {
namespace {
using Paths = std::vector<Path>;
constexpr auto format = "cx.module-cache/1";
constexpr auto private_dir = "cxc-modules-v1";

Path location(const Path &project) {
    auto value = env("CX_MODULE_CACHE");
    if (value == "off" || value == "0")
        return {};
#ifdef _WIN32
    if (value.empty() && !env("LOCALAPPDATA").empty())
        value = env("LOCALAPPDATA") + "/CX/cache";
#else
    if (value.empty() && !env("XDG_CACHE_HOME").empty())
        value = env("XDG_CACHE_HOME") + "/cx";
    if (value.empty() && !env("HOME").empty())
        value = env("HOME") + "/.cache/cx";
#endif
    if (value.empty() || !path(value).is_absolute())
        return {};
    auto dir = fs::weakly_canonical(path(value)) / private_dir;
    if (inside(project, dir) || inside(dir, project))
        return {};
    return dir;
}

bool link(const Path &path) {
#ifdef _WIN32
    auto flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return fs::is_symlink(path);
#endif
}
bool directory_safe(const Path &path, bool create) {
    if (link(path))
        return false;
    if (create && fs::create_directories(path)) {
#ifndef _WIN32
        fs::permissions(path, fs::perms::owner_all);
#endif
    }
    if (!fs::is_directory(path) || link(path))
        return false;
#ifndef _WIN32
    struct stat s{};
    if (::lstat(path.c_str(), &s) || !S_ISDIR(s.st_mode) || s.st_uid != geteuid() ||
        (s.st_mode & (S_IWGRP | S_IWOTH)))
        return false;
#endif
    return true;
}
bool valid_file(const Path &path) {
    return !link(path) && fs::is_regular_file(path) && fs::hard_link_count(path) == 1;
}
bool hex(const string &name, size_t count) {
    return name.size() == count && name.find_first_not_of("0123456789abcdef") == string::npos;
}

// Resolve the assembler exactly as the hosted toolchain does. Do not share
// across a project-supplied tool, a relative search path or a missing tool.
Path assembler(const Compiler &cc, const Path &root) {
    auto bin = cc.exe.parent_path();
    auto query = run_process(cc.exe, {"-print-prog-name=as"}, bin);
    if (query.status)
        return {};
    auto result = path(trim(query.out));
    if (!result.is_absolute()) {
        if (result != "as" && result != "as.exe")
            return {};
        auto packaged = binary(bin / "as");
        result = fs::is_regular_file(packaged) ? packaged : tool("as");
    }
    if (!result.is_absolute() || !fs::is_regular_file(result))
        return {};
    auto resolved = fs::canonical(result);
    if (inside(root, resolved))
        return {};
    return resolved;
}

// Dependencies have been discovered by the real preprocessor. Include the
// header bytes too: macros, attributes and conditional includes matter even
// when two preprocessed token streams happen to look alike.
string header_digest(const string &deps, const Path &prefix, const Path &root, Inputs *inputs) {
    std::istringstream in(deps);
    string name, identity;
    // Compare already resolved paths. Reopening every ancestor of each system
    // header is particularly expensive on Windows with a deep SDK prefix.
    auto project = root.empty() ? Path{} : fs::canonical(root);
    auto contains = [](const Path &base, const Path &file) {
        const auto relative = file.lexically_relative(base);
        return !relative.empty() && !relative.has_root_path() && *relative.begin() != "..";
    };
    while (std::getline(in, name)) {
        auto raw = path(name);
        if (!raw.is_absolute())
            return {};
        auto file = fs::canonical(raw);
        if (!project.empty() && contains(project, file))
            return {};
        if (!contains(prefix, file)
#ifndef _WIN32
            && !contains("/usr/include", file) && !contains("/usr/lib/gcc", file)
#endif
        )
            return {};
        auto digest = inputs ? inputs->digest(name) : file_hash(file);
        if (digest.empty())
            return {};
        identity += name + '\0' + u8(file) + '\0' + digest;
    }
    return identity.empty() ? string{} : hash(identity);
}

bool current(const Path &dir, const string &key, const string &name, const Paths &outputs) {
    auto file = dir / "receipt.json";
    if (!valid_file(file) || fs::file_size(file) > 4096)
        return false;
    auto entry = Json::parse(read(file), nullptr, false);
    if (!entry.is_object() || !entry.contains("schema") || entry["schema"] != format ||
        !entry.contains("key") || entry["key"] != key || !entry.contains("name") ||
        entry["name"] != name || !entry.contains("sha256") || !entry["sha256"].is_array() ||
        entry["sha256"].size() != outputs.size())
        return false;
    for (size_t i = 0; i < outputs.size(); ++i)
        if (!valid_file(outputs[i]) || entry["sha256"][i] != file_hash(outputs[i]))
            return false;
    return true;
}
struct Stage {
    Path dir;
    explicit Stage(const Path &base) : dir(base / ("stage-" + nonce())) {
        if (!fs::create_directory(dir))
            fail("module-cache", "cannot create staging area");
    }
    ~Stage() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};
} // namespace

void ModuleCache::plan(const Path &root, const Compiler &cc, Inputs &inputs, const Path &file,
                       const string &name, const Strings &flags, const string &preprocessed,
                       const string &deps) {
    status = "bypassed";
    try {
        if (cc.family != "cxc" || cc.clang || cc.wasm || cc.cuda || deps.empty() ||
            cc.frontend.empty() || cc.engine_version.empty())
            return;
        directory = location(root);
        if (directory.empty()) {
            status = "disabled";
            return;
        }
        if (link(directory))
            return;
        auto prefix = fs::canonical(cc.exe).parent_path().parent_path();
        auto include = prefix / "include/c++" / cc.engine_version;
        auto source = fs::canonical(file);
        if (inside(root, prefix) || !inside(prefix, cc.frontend) || !inside(prefix, source))
            return;
        if (name == "std") {
            if (source != include / "bits/std.cc" && source != include / "cx/std.cppm")
                return;
        } else if (!name.starts_with("cx.") ||
                   source != include / "cx" / (name.substr(3) + ".cppm")) {
            return;
        }
        // Project-controlled search paths and external compiler hooks are
        // not part of the portable SDK module environment.
        for (auto var :
             {"CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "GCC_EXEC_PREFIX", "COMPILER_PATH",
              "DEPENDENCIES_OUTPUT", "SUNPRO_DEPENDENCIES", "LD_PRELOAD", "LD_AUDIT",
              "GCC_COMPARE_DEBUG", "GCC_EXTRA_COMMANDS", "GCC_SPECS", "CXX_MODULE_MAPPER"})
            if (!env(var).empty())
                return;
        Json environment = Json::object();
        for (auto var : {"PATH", "SOURCE_DATE_EPOCH", "LANG", "LC_ALL", "LC_CTYPE", "TZ",
                         "LD_LIBRARY_PATH", "SDKROOT", "LIBRARY_PATH"})
            environment[var] = env(var);
        Strings args;
        for (auto &flag : flags)
            if (!flag.starts_with("-fdebug-prefix-map="))
                args.push_back(flag);
        auto as = assembler(cc, root);
        if (as.empty())
            return;
        auto driver = inputs.digest(u8(cc.exe)), frontend = inputs.digest(u8(cc.frontend));
        if (driver != cc.driver_digest || frontend != cc.frontend_digest)
            return;
        closure = header_digest(deps, prefix, root, &inputs);
        if (closure.empty())
            return;
        auto inventory = prefix / "share/cxc/sdk.json";
        if (!fs::is_regular_file(inventory) || link(inventory))
            return;
        key = hash(Json::array({format, cc.data(), u8(prefix), inputs.digest(u8(inventory)), u8(as),
                                inputs.digest(u8(as)), name, u8(source), args, environment,
                                preprocessed, closure})
                       .dump());
        status = "ready";
    } catch (const std::exception &e) {
        if (verbose)
            std::osyncstream(std::cerr) << "  Module cache  " << e.what() << "\n";
        key.clear();
    }
}

bool ModuleCache::build(const Compiler &cc, const Strings &command, const Paths &outputs,
                        const string &name, string &diagnostics) {
    if (key.empty() || outputs.size() != 2)
        return false;
    status = "bypassed";
    try {
        if (!directory_safe(directory, true))
            return false;
        auto shard = directory / key.substr(0, 2);
        if (!directory_safe(shard, true))
            return false;
        auto dir = shard / key;
        if (!directory_safe(dir, true))
            return false;
        auto path = dir / "build.lock";
        if (link(path) || (fs::exists(path) && !valid_file(path)))
            return false;
        // Every entry is independent. Serialize only producers of the same
        // action, and let other projects use their normal local path on timeout.
        std::unique_ptr<Lock> owner;
        for (int attempt = 0; attempt < 600; ++attempt) {
            try {
                owner = std::make_unique<Lock>(path);
                break;
            } catch (const internal::Failure &e) {
                if (e.code != "busy")
                    throw;
                if (!fs::exists(path))
                    return false;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        if (!owner || link(path))
            return false;
        Paths artifacts{dir / "module.o", dir / "module.gcm"};
        if (current(dir, key, name, artifacts)) {
            for (size_t i = 0; i < outputs.size(); ++i)
                write(outputs[i], read(artifacts[i]));
            status = "restored";
            return true;
        }
        for (auto &f : {artifacts[0], artifacts[1], dir / "receipt.json"})
            if (link(f) || (fs::exists(f) && !valid_file(f)))
                return false;
        Stage stage(dir);
        Strings args;
        for (auto &flag : command)
            if (!flag.starts_with("-fdebug-prefix-map="))
                args.push_back(flag);
        args.emplace_back("-fdebug-prefix-map=" + u8(stage.dir) + "=.");
#ifdef _WIN32
        auto native = u8(stage.dir);
        std::replace(native.begin(), native.end(), '/', '\\');
        args.emplace_back("-fdebug-prefix-map=" + native + "=.");
#endif
        args.insert(args.end(), {"-MD", "-Mno-modules", "-MF", "inputs.d"});
        std::osyncstream(std::cerr) << " Compile  " << name << "  [" << name << "]\n";
        auto result = run_process(cc.exe, args, stage.dir);
        // An unusual path or flags can make the isolated action unavailable.
        // Retry locally, where diagnostics refer to the user's build.
        if (result.status) {
            if (verbose)
                std::osyncstream(std::cerr) << result.err;
            return false;
        }
        auto deps = dependencies(stage.dir / "inputs.d", stage.dir);
        auto prefix = fs::canonical(cc.exe).parent_path().parent_path();
        if (header_digest(deps, prefix, {}, nullptr) != closure)
            return false;
        if (!result.err.empty()) {
            diagnostics = result.err;
            std::osyncstream(std::cerr) << diagnostics;
        }
        Paths fresh{stage.dir / outputs[0].filename(),
                    stage.dir / "gcm.cache" / outputs[1].filename()};
        Json hashes = Json::array();
        for (size_t i = 0; i < fresh.size(); ++i) {
            if (!valid_file(fresh[i]))
                return false;
            auto content = read(fresh[i]);
            hashes.push_back(hash(content));
            write(artifacts[i], content);
            write(outputs[i], content);
        }
        // Publish the receipt last. A failed or interrupted build has no
        // valid entry unless every output still matches the previous receipt.
        write(dir / "receipt.json",
              Json{{"schema", format}, {"key", key}, {"name", name}, {"sha256", hashes}}.dump() +
                  "\n");
        status = "built";
        return true;
    } catch (const std::exception &e) {
        if (verbose)
            std::osyncstream(std::cerr) << "  Module cache  " << e.what() << "\n";
        return false;
    }
}

Json ModuleCache::report() const {
    Json result{{"status", status.empty() || status == "ready" ? "local" : status}};
    if (!key.empty())
        result["key"] = key;
    return result;
}

Json module_cache_stats(const Path &root) {
    auto cache = location(root);
    bool available =
        !cache.empty() && !link(cache) && (!fs::exists(cache) || directory_safe(cache, false));
    uint64_t entries = 0, bytes = 0, objects = 0;
    Json invalid = Json::array();
    if (available && fs::exists(cache)) {
        for (const auto &shard : fs::directory_iterator(cache)) {
            auto prefix = u8(shard.path().filename());
            if (!hex(prefix, 2) || !directory_safe(shard.path(), false))
                continue;
            for (const auto &entry : fs::directory_iterator(shard)) {
                auto dir = entry.path();
                auto id = u8(dir.filename());
                if (!hex(id, 64) || !id.starts_with(prefix) || !directory_safe(dir, false))
                    continue;
                auto receipt = dir / "receipt.json";
                if (!fs::exists(receipt))
                    continue;
                if (!valid_file(receipt) || !valid_file(dir / "module.o") ||
                    !valid_file(dir / "module.gcm")) {
                    invalid.push_back(id);
                    continue;
                }
                ++entries;
                objects += 2;
                bytes += fs::file_size(dir / "module.o") + fs::file_size(dir / "module.gcm");
            }
        }
    }
    return Json{{"scope", "sdk-modules"}, {"enabled", available},   {"directory", u8(cache)},
                {"actions", entries},     {"bytes", bytes},         {"objects", objects},
                {"invalid", invalid},     {"checkedContent", false}};
}
} // namespace cx
