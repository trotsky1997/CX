// SPDX-License-Identifier: Apache-2.0
#include "wasm.hpp"
#include "cuda.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <regex>
#include <sstream>

namespace cx {
bool wasm_target(const string &id) {
    return id == "wasm32-wasi" || id == "wasm32-wasip1" || id == "wasm32-wasip2" ||
           id == "wasm32-wasip3" || id == "wasm32-unknown-unknown";
}
string wasm_pack(const string &id) { return wasm_target(id) ? "wasm32-wasi" : id; }

namespace {
bool component_target(const string &target) {
    return target == "wasm32-wasip2" || target == "wasm32-wasip3";
}
bool bare_target(const string &target) { return target == "wasm32-unknown-unknown"; }
void check_runtime(const Options &o, const string &id) {
    if (o.isolated && !o.wasi_dirs.empty())
        fail("permission", "--sandbox forbids writable WASI directory grants");
    if (bare_target(id) && (!o.wasi_dirs.empty() || !o.wasi_env.empty()))
        fail("wasm", "bare WebAssembly does not have a WASI environment");
    if (!o.wasm_invoke.empty() && component_target(id))
        fail("wasm",
             "--invoke selects a core export. Use a WASI command component without --invoke.");
    if (o.command == "pack" && !o.wasi_dirs.empty())
        fail("permission", "a package smoke test cannot open host directories");
}
bool guest_options(const Options &o) {
    return !o.wasm_invoke.empty() || !o.wasi_dirs.empty() || !o.wasi_env.empty() || o.wasm_fuel ||
           o.wasm_memory;
}
Path pack_tool(const Path &root, const string &name) {
    if (root.empty() || !root.is_absolute())
        fail("target", "expected an installed WebAssembly target pack");
    return binary(root / "bin" / path(name));
}

// Read the eight-byte framing before asking the validator to decode. In
// particular, never submit a native Wasmtime precompilation as portable Wasm.
bool component_file(const Path &file) {
    std::array<unsigned char, 8> data{};
    std::ifstream input(file, std::ios::binary);
    if (input.read(reinterpret_cast<char *>(data.data()), data.size())) {
        if (data == std::array<unsigned char, 8>{0, 97, 115, 109, 1, 0, 0, 0})
            return false;
        if (data == std::array<unsigned char, 8>{0, 97, 115, 109, 13, 0, 1, 0})
            return true;
    }
    fail("wasm", "expected a binary WebAssembly module or component: " + u8(file));
}

// The structural validator has already checked the instruction stream.
// Skip section bodies, retaining only the public names and their indices.
Json core_exports(const Path &file) {
    std::ifstream in(file, std::ios::binary);
    auto size = fs::file_size(file);
    std::uint64_t pos = 8, end = size;
    in.seekg(8);
    auto byte = [&]() -> std::uint32_t {
        auto c = in.get();
        if (pos++ >= end || c == std::char_traits<char>::eof())
            fail("wasm", "truncated section");
        return static_cast<unsigned char>(c);
    };
    auto leb32 = [&]() -> std::uint32_t {
        std::uint32_t value = 0;
        for (unsigned shift = 0; shift <= 28; shift += 7) {
            auto b = byte();
            if (shift == 28 && b > 15)
                fail("wasm", "oversized section integer");
            value |= (b & 127u) << shift;
            if (!(b & 128u))
                return value;
        }
        fail("wasm", "unterminated section integer");
    };
    Json exports = Json::array();
    while (pos < size) {
        auto section = byte();
        auto n = leb32();
        if (n > size - pos)
            fail("wasm", "truncated section payload");
        if (section != 7) {
            pos += n;
            in.seekg(static_cast<std::streamoff>(pos));
            continue;
        }
        end = pos + n;
        constexpr std::array kinds{"function", "table", "memory", "global", "tag"};
        for (auto remaining = leb32(); remaining; --remaining) {
            auto length = leb32();
            if (length > end - pos)
                fail("wasm", "truncated export name");
            string name(length, '\0');
            if (!in.read(name.data(), length))
                fail("wasm", "cannot read export name");
            pos += length;
            auto kind = byte();
            auto index = leb32();
            exports.push_back({{"name", name},
                               {"kind", kind < kinds.size() ? kinds[kind] : "unknown"},
                               {"index", index}});
        }
        if (pos != end)
            fail("wasm", "invalid export section size");
        break;
    }
    return exports;
}

void inspect_shape(const Path &file, const string &target) {
    if (component_file(file) != component_target(target))
        fail("wasm", u8(file) + " is not a " +
                         (component_target(target) ? "WASI component" : "core module"));
}
void resolve_backend(Compiler &cc, const string &target, const Json &config) {
    auto w = std::make_shared<WasmBackend>();
    w->target = machine(target).id;
    w->bare = bare_target(target);
    w->component = component_target(target);
    w->reactor = config.value("reactor", false);
    bool exceptions = config.value("exceptions", !w->bare);
    bool simd = config.value("simd", false);
    auto symbols = config.value("exports", Strings{});
    std::sort(symbols.begin(), symbols.end());
    symbols.erase(std::unique(symbols.begin(), symbols.end()), symbols.end());
    if (w->bare && (exceptions || w->reactor))
        fail("wasm", "the bare target has no WASI reactor or C++ exception runtime");
    if (w->component && (w->reactor || !symbols.empty()))
        fail("wasm", "custom core exports and reactors require Preview 1. Component targets expose "
                     "the WASI command interface.");
    w->triple = w->target == "wasm32-wasi" ? "wasm32-wasip1" : w->target;
    Strings common{"--no-default-config", "--target=" + w->triple};
    if (!w->bare)
        common.push_back("--sysroot=" + u8(cc.target_root / "share/wasi-sysroot"));
    w->compile = common;
    w->link = common;
    if (w->bare) {
        w->compile.insert(w->compile.end(), {"-ffreestanding", "-nostdinc++"});
        w->link.insert(w->link.end(), {"-nostdlib", "-Wl,--no-entry"});
    }
    // libc++'s std.cppm includes <csignal> and <csetjmp>. WASI libc
    // exposes the latter only with WebAssembly exception handling.
    if (!w->bare) {
        w->compile.emplace_back("-D_WASI_EMULATED_SIGNAL");
        w->link.emplace_back("-lwasi-emulated-signal");
    }
    if (exceptions) {
        w->compile.insert(w->compile.end(),
                          {"-fwasm-exceptions", "-mllvm", "-wasm-use-legacy-eh=false"});
        w->link.insert(w->link.end(), {"-fwasm-exceptions", "-lunwind"});
    } else {
        w->compile.emplace_back("-fno-exceptions");
        w->link.emplace_back("-fno-exceptions");
    }
    if (simd)
        w->compile.emplace_back("-msimd128");
    auto initial = config.value("initialMemory", std::uint64_t(0));
    auto maximum = config.value("maxMemory", std::uint64_t(0));
    auto stack = config.value("stackSize", std::uint64_t(0));
    if (initial % 65536 || maximum % 65536 || (maximum && maximum < initial))
        fail("wasm", "initial-memory and max-memory must be ordered multiples of 65536 bytes");
    if (stack % 16 || stack > 4294967295ull || (initial && stack >= initial))
        fail("wasm", "stack-size must be 16-byte aligned and smaller than initial-memory");
    if (initial)
        w->link.emplace_back("-Wl,--initial-memory=" + std::to_string(initial));
    if (maximum)
        w->link.emplace_back("-Wl,--max-memory=" + std::to_string(maximum));
    if (stack)
        w->link.emplace_back("-Wl,-z,stack-size=" + std::to_string(stack));
    static const std::regex symbol("^[A-Za-z_][A-Za-z_0-9]*$");
    for (auto &name : symbols)
        if (!std::regex_match(name, symbol))
            fail("wasm", "invalid export name " + name + ". Export an extern \"C\" symbol.");
    w->identity = {{"target", w->target},
                   {"backend", "wasi-sdk"},
                   {"kind", w->component ? "component" : "module"},
                   {"executionModel", w->bare      ? "bare"
                                      : w->reactor ? "reactor"
                                                   : "command"},
                   {"exceptions", exceptions},
                   {"simd128", simd},
                   {"exports", symbols},
                   {"initialMemory", initial},
                   {"maxMemory", maximum},
                   {"stackSize", stack}};
    cc.wasm = std::move(w);
}
} // namespace

void wasm_compiler(Compiler &cc, const string &target) {
    cc.family = "clang";
    cc.clang = true;
    cc.exe = pack_tool(cc.target_root, "clang++");
    cc.scanner = pack_tool(cc.target_root, "clang-scan-deps");
    if (!bare_target(target))
        cc.std_module = cc.target_root / "share/wasi-sysroot/share/libc++/v1/std.cppm";
    resolve_backend(cc, target, Json::object());
    auto banner = invoke(cc.exe, {"--no-default-config", "--version"}, fs::current_path(),
                         "identifying the WebAssembly compiler");
    std::smatch match;
    if (!std::regex_search(banner, match, std::regex(R"(clang version ([0-9.]+))")))
        fail("compiler", "unrecognized WASI SDK compiler");
    cc.version = match[1].str();
    const auto metadata = Json::parse(read(cc.target_root / "toolchain.json"));
    if (metadata.at("compiler") != "clang " + cc.version ||
        !invoke(cc.scanner, {"--version"}, fs::current_path(),
                "identifying the WebAssembly scanner")
             .contains("version " + cc.version))
        fail("compiler", "target manifest, driver and module scanner disagree");
    cc.triple =
        trim(invoke(cc.exe, {"--no-default-config", "--target=" + cc.wasm->triple, "-dumpmachine"},
                    fs::current_path(), "identifying the WebAssembly triple"));
    string expected =
        cc.wasm->bare ? cc.wasm->triple : "wasm32-unknown-" + cc.wasm->triple.substr(7);
    if (cc.triple != expected)
        fail("compiler", "expected " + expected + ", found " + cc.triple);
}

void configure_wasm(Compiler &cc, const Plan &plan, const Options &o) {
    if (!cc.wasm) {
        if (o.wasm_reactor || o.wasm_exceptions || o.wasm_simd || !o.wasm_exports.empty() ||
            guest_options(o))
            fail("target", "WebAssembly options require a Wasm --target");
        return;
    }
    check_runtime(o, plan.target.id);
    if (cuda_requested(o))
        fail("wasm", "CUDA device code requires a native target");
    if (o.asan || o.ubsan || o.tsan || o.split_debug || o.static_runtime ||
        o.command == "coverage" || o.command == "profile" || o.command == "boundary" ||
        o.command == "fuzz" || o.command == "call")
        fail("wasm", "this mode requires host runtime support unavailable in the WebAssembly pack");
    Json config = Json::object();
    for (auto &[id, n] : plan.nodes) {
        if (n.is_host)
            continue;
        if (n.cfg.contains("cuda"))
            fail("wasm", id + " selects CUDA for a WebAssembly target");
        if (n.cfg.contains("native") && n.cfg.at("native").at("kind") == "shared")
            fail("wasm",
                 id + " needs a shared library. Select a static library or object archive.");
        for (auto name : {"bounds", "lifetime", "undefinedBehavior"})
            if (n.cfg.value("safety", Json::object()).value(name, "") == "runtime")
                fail("safety",
                     id + " needs a sanitizer runtime unavailable in the WebAssembly pack");
        if (!n.cfg.contains("wasm"))
            continue;
        const bool root = std::find(plan.roots.begin(), plan.roots.end(), id) != plan.roots.end();
        for (auto &[key, value] : n.cfg.at("wasm").items()) {
            if (!root && key != "exceptions" && key != "simd")
                continue;
            if (config.contains(key) && config.at(key) != value)
                fail("wasm", "conflicting wasm." + key + " selections at " + id +
                                 ". Build the roots separately.");
            config[key] = value;
        }
    }
    for (auto [name, flag] : {std::pair{"reactor", o.wasm_reactor}, std::pair{"simd", o.wasm_simd},
                              std::pair{"exceptions", o.wasm_exceptions}})
        if (flag) {
            if (!config.value(name, true))
                fail("wasm", string("manifest disables wasm.") + name);
            config[name] = true;
        }
    for (auto &name : o.wasm_exports)
        config["exports"].push_back(name);
    resolve_backend(cc, plan.target.id, config);
    if ((cc.wasm->bare || cc.wasm->reactor) && o.wasm_invoke.empty() &&
        (o.command == "run" || (o.command == "pack" && o.smoke)))
        fail("wasm", "supply --invoke NAME for a bare module or reactor");
    if (o.command == "pack" && !o.smoke && guest_options(o))
        fail("arguments", "runtime options on cx pack require --smoke");
}

void wasm_compile(const Compiler &cc, Strings &args, bool cpp) {
    if (!cc.wasm)
        return;
    if (cpp) {
        for (auto &arg : args) {
            if (arg == "-std=c++29")
                arg = "-std=c++2d";
            if (arg == "-std=gnu++29")
                arg = "-std=gnu++2d";
        }
    }
    for (auto &arg : cc.wasm->compile) {
        if (!cpp && (arg == "-nostdinc++" || arg == "-fno-exceptions"))
            continue;
        args.push_back(arg);
    }
}
void wasm_link(const Compiler &cc, Strings &args, bool program) {
    if (!cc.wasm)
        return;
    args.insert(args.end(), cc.wasm->link.begin(), cc.wasm->link.end());
    if (program) {
        if (cc.wasm->reactor)
            args.emplace_back("-mexec-model=reactor");
        for (auto &name : cc.wasm->identity.at("exports"))
            args.push_back("-Wl,--export=" + name.get<string>());
    }
}

std::pair<Path, Strings> wasm_job(const Path &file, const Strings &args, const Options &o) {
    check_runtime(o, o.target);
    inspect_shape(file, o.target);
    string engine = "exceptions=y";
    if (o.target == "wasm32-wasip3")
        engine += ",component-model-async=y,component-model-threading=y";
    if (o.wasm_memory)
        engine += ",max-memory-size=" + std::to_string(o.wasm_memory);
    if (o.wasm_fuel)
        engine += ",fuel=" + std::to_string(o.wasm_fuel);
    if (o.timeout)
        engine += ",timeout=" + std::to_string(o.timeout) + "s";
    // Avoid consulting user cache configuration or sharing compiled guest
    // code with unrelated Wasmtime installations on this machine.
    Strings cmd{"run",
                "-C",
                "cache=n",
                "-W",
                engine,
                "-S",
                "inherit-network=n,allow-ip-name-lookup=n,tcp=n,udp=n"};
    std::set<string> env_names, mounts;
    for (auto &value : o.wasi_env) {
        auto pos = value.find('=');
        auto name = value.substr(0, pos);
        static const std::regex key("^[a-zA-Z_][a-zA-Z_0-9]*$");
        if (pos == string::npos || !std::regex_match(name, key) || !env_names.insert(name).second)
            fail("wasm", "provide each --wasi-env once as NAME=VALUE");
        cmd.insert(cmd.end(), {"--env", value});
    }
    for (auto &value : o.wasi_dirs) {
        auto pos = value.find("::");
        if (!pos || pos == string::npos)
            fail("wasm", "use --wasi-dir HOST::/guest");
        auto guest = value.substr(pos + 2);
        if (!guest.starts_with('/') || guest.contains('\\') || guest.contains(':') ||
            guest.contains("//") || (guest.size() > 1 && guest.ends_with('/')) ||
            !mounts.insert(guest).second)
            fail("wasm", "provide a unique absolute guest directory using forward slashes");
        std::istringstream parts(guest);
        for (string part; std::getline(parts, part, '/');)
            if (part == "." || part == "..")
                fail("wasm", "guest directory must be normalized");
        auto host_dir = path(value.substr(0, pos));
        if (!fs::is_directory(host_dir))
            fail("wasm", "host directory does not exist: " + u8(host_dir));
        auto actual = u8(fs::canonical(host_dir));
        if (actual.contains("::"))
            fail("wasm", "invalid preopened directory");
        cmd.insert(cmd.end(), {"--dir", actual + "::" + guest});
    }
    if (!o.wasm_invoke.empty())
        cmd.insert(cmd.end(), {"--invoke", o.wasm_invoke});
    cmd.push_back(u8(fs::absolute(file)));
    cmd.insert(cmd.end(), args.begin(), args.end());
    return {pack_tool(o.target_root, "wasmtime"), std::move(cmd)};
}
void validate_wasm(const Path &pack, const Path &file, const string &target) {
    inspect_shape(file, target);
    auto r =
        run_process(pack_tool(pack, "wasm-tools"),
                    {"validate", "--features", "all", u8(fs::absolute(file))}, fs::current_path());
    if (r.status)
        fail("wasm", "invalid WebAssembly binary: " + trim(r.err + r.out));
}

int wasm_command(const Options &input) {
    auto o = input;
    auto file = fs::absolute(path(o.arg));
    if (!fs::is_regular_file(file))
        fail("wasm", "expected a Wasm file");
    if (o.action != "run" && (o.timeout || o.isolated || guest_options(o)))
        fail("arguments", "guest options require cx wasm run");
    if (!o.compiler.empty())
        fail("arguments", "cx wasm reads an existing binary without selecting a compiler");
    const bool assemble = o.action == "assemble";
    const bool translate = assemble || o.action == "disassemble";
    if (translate == o.out.empty())
        fail("arguments",
             translate ? "provide --out FILE" : "--out is only for assemble and disassemble");
    if (!o.target.empty() && !wasm_target(o.target))
        fail("target", "select a wasm32 target");
    string digest;
    o.target_root = target_bundle("wasm32-wasi", digest, false);
    auto tools = pack_tool(o.target_root, "wasm-tools");
    std::unique_ptr<Temp> scratch;
    auto source = file;
    Path out, staged;
    if (translate) {
        out = fs::absolute(path(o.out));
        if (fs::is_symlink(out) || fs::exists(out))
            fail("exists", "refusing to replace " + u8(out));
        scratch = std::make_unique<Temp>();
        staged = scratch->dir / (assemble ? "module.wasm" : "module.wat");
        if (assemble) {
            invoke(tools, {"parse", u8(source), "-o", u8(staged)}, scratch->dir,
                   "assembling WebAssembly text");
            file = staged;
        }
    }
    bool component = component_file(file);
    o.target = input.target.empty() ? (component ? "wasm32-wasip2" : "wasm32-wasi")
                                    : machine(input.target).id;
    validate_wasm(o.target_root, file, o.target);
    string wit;
    if (component) {
        wit = invoke(tools, {"component", "wit", u8(file)}, fs::current_path(),
                     "reading component interfaces");
        const bool p3 = wit.contains("export wasi:cli/run@0.3.");
        const bool p2 = wit.contains("export wasi:cli/run@0.2.");
        if (p3 || p2) {
            string model = p3 ? "wasm32-wasip3" : "wasm32-wasip2";
            if (!input.target.empty() && model != o.target)
                fail("wasm", "component exports the " + model + " command interface");
            o.target = model;
        } else if (o.action == "run" || !input.target.empty())
            fail("wasm", "component does not export a supported WASI command");
    }
    if (translate) {
        if (!assemble) {
            invoke(tools, {"print", u8(file), "-o", u8(staged)}, scratch->dir,
                   "writing WebAssembly text");
            invoke(tools, {"validate", "--features", "all", u8(staged)}, scratch->dir,
                   "checking WebAssembly text");
        }
        fs::create_directories(out.parent_path());
        if (!fs::copy_file(staged, out))
            fail("write", "cannot create " + u8(out));
        if (assemble)
            file = out;
    }
    if (o.action == "run") {
        auto [exe, args] = wasm_job(file, o.passthrough, o);
        auto start = std::chrono::steady_clock::now();
        auto r = o.json ? run_capture(exe, args, fs::current_path())
                        : run_process(exe, args, fs::current_path(), false);
        if (o.json) {
            auto ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
            auto doc = process_event(o, r, ms);
            doc["executable"] = u8(file);
            doc["programSha256"] = file_hash(file);
            doc["targetPack"] = digest;
            cout << json_text(doc);
        }
        return r.status;
    }
    Json report = {{"format", "cx-wasm/1"},     {"schema", 1},
                   {"action", o.action},        {"valid", true},
                   {"file", u8(file)},          {"bytes", fs::file_size(file)},
                   {"sha256", file_hash(file)}, {"kind", component ? "component" : "module"},
                   {"targetPack", digest},      {"validator", "wasm-tools"},
                   {"features", "all"}};
    if (translate)
        report["translation"] = {{"source", u8(source)},
                                 {"output", u8(out)},
                                 {"outputSha256", file_hash(out)},
                                 {"bytes", fs::file_size(out)}};
    if (!input.target.empty() || (component && wit.contains("export wasi:cli/run@0.")))
        report["target"] = o.target;
    if (o.action == "inspect") {
        report["metadata"] = Json::parse(invoke(tools, {"metadata", "show", "--json", u8(file)},
                                                fs::current_path(), "reading Wasm metadata"));
        if (component)
            report["wit"] = wit;
        else
            report["exports"] = core_exports(file);
    }
    if (o.json)
        cout << json_text(report);
    else {
        cout << "Valid WebAssembly " << (component ? "component" : "module") << "   "
             << fs::file_size(file) << " bytes   " << u8(file) << "\n";
        if (o.action == "inspect") {
            cout << report.at("metadata").dump(2) << "\n";
            if (component)
                cout << wit << "\n";
            else
                for (auto &e : report.at("exports"))
                    cout << "  " << e.at("kind").get<string>() << "  " << e.at("name").dump()
                         << "\n";
        }
    }
    return 0;
}
} // namespace cx
