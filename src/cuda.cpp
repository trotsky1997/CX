// SPDX-License-Identifier: Apache-2.0
#include "cuda.hpp"
#include <iostream>
#include "output.hpp"
#include "safety.hpp"
#include "windows.hpp"

#include <algorithm>
#include <regex>
#include <sstream>

namespace cx {
namespace {
Path existing(const std::vector<Path> &choices, const string &description) {
    for (const auto &p : choices)
        if (p.is_absolute() && fs::is_regular_file(p))
            return p.lexically_normal();
    fail("cuda", "missing " + description);
}

bool valid_prefix(const Path &dir) {
    // A drive letter may contain a colon. Reject search-path and flag delimiters.
    return dir.is_absolute() && fs::is_directory(dir) &&
           u8(dir.relative_path()).find_first_of("\n\r:;,$") == string::npos;
}
Path prefix(const char *name) {
    auto value = env(name);
    if (value.empty())
        return {};
    const auto root = path(value);
    if (!valid_prefix(root) || !valid_prefix(fs::canonical(root)))
        fail("cuda", string(name) + " must name an absolute SDK directory without ':', ';', ',', "
                                    "'$' or newlines in its components");
    return fs::canonical(root);
}

Path driver() {
    if (!env("CX_NVCC").empty())
        return existing({path(env("CX_NVCC"))}, "CX_NVCC executable");
    for (auto env_name : {"CUDA_HOME", "CUDA_PATH"}) {
        auto p = prefix(env_name);
        if (!p.empty())
            return existing({binary(p / "bin/nvcc")}, "bin/nvcc under " + string(env_name));
    }
    try {
        return tool("nvcc");
    } catch (const internal::Failure &) {
    }
    return existing(
        {"/opt/cuda/bin/nvcc", "/usr/local/cuda/bin/nvcc", "/usr/lib/cx-host/local/cuda/bin/nvcc"},
        "CUDA Toolkit. Set CUDA_HOME or CX_NVCC.");
}

Strings architectures(Strings input) {
    if (input.empty())
        input = {"80"};
    Strings result;
    static const std::regex arch("^[0-9]{2,3}[af]?$");
    for (auto &a : input) {
        if (a.starts_with("sm_"))
            a.erase(0, 3);
        if (!std::regex_match(a, arch))
            fail("cuda", "invalid CUDA architecture " + a);
        if (std::find(result.begin(), result.end(), a) != result.end())
            fail("cuda", "duplicate CUDA architecture sm_" + a);
        result.push_back(a);
    }
    return result;
}

#ifdef _WIN32
Path cuda_clang() {
    auto custom = env("CX_CUDA_CLANG");
    if (!custom.empty())
        return existing({path(custom)}, "CX_CUDA_CLANG executable");
    const auto bundled = this_exe().parent_path() / "clang++.exe";
    if (fs::is_regular_file(bundled))
        return bundled;
    if (!env("CX_ACTIVE_SDK").empty())
        fail("cuda", "Windows CUDA requires the full SDK or an explicit CX_CUDA_CLANG");
    return tool("clang++");
}

Path cuda_dll(const string &name, const Path &base, const string &major) {
    // Component versions are independent of the toolkit version (cuRAND, FFT, etc.).
    // An ambiguous tree must never pick an arbitrary ABI by iteration order.
    const std::regex pattern(name + "64_" + (major.empty() ? "[0-9]+" : major) +
                                 (name == "nvrtc" ? "(_[0-9]+)?" : "") + R"(\.dll)",
                             std::regex::icase);
    std::vector<Path> matches;
    for (const auto &dir : {base / "bin/x64", base / "bin"}) {
        if (!fs::is_directory(dir))
            continue;
        for (auto &entry : fs::directory_iterator(dir))
            if (entry.is_regular_file() && std::regex_match(u8(entry.path().filename()), pattern))
                matches.push_back(entry.path());
    }
    if (matches.size() != 1)
        fail("cuda",
             "expected exactly one matching " + name + " x64 runtime DLL under " + u8(base));
    return matches.front();
}
#else
Path host_compiler(const Path &inc) {
    const auto configured = env("CX_CUDA_HOST");
    if (!configured.empty())
        return existing({path(configured)}, "CX_CUDA_HOST executable");
    // Match the toolkit's own GNU version limit before selecting a versioned compiler.
    int limit = 0;
    const auto policy = inc / "crt/host_config.h";
    if (fs::is_regular_file(policy)) {
        std::smatch m;
        auto code = read(policy);
        if (std::regex_search(code, m, std::regex(R"(__GNUC__\s*>\s*([1-9][0-9]?)\b)")))
            limit = std::stoi(m[1].str());
    }
    for (int i = limit; i >= 10; --i) {
        string name = "g++-" + std::to_string(i);
        try {
            return tool(name);
        } catch (const internal::Failure &) {
        }
        if (env("CX_CUDA_SDK") == "1" && !env("CX_ACTIVE_SDK").empty()) {
            auto mounted = Path("/usr/lib/cx-host/bin") / name;
            if (fs::is_regular_file(mounted))
                return mounted;
        }
    }
    if (env("CX_CUDA_SDK") == "1" && !env("CX_ACTIVE_SDK").empty() &&
        fs::is_regular_file("/usr/lib/cx-host/bin/g++"))
        return "/usr/lib/cx-host/bin/g++";
    return tool("g++");
}

#endif

struct Settings {
    Strings arch;
    std::set<string> libs;
    int standard = 20;
    bool fast_math = false, lines = false;
    Settings(const Json &cfg, const Options &opt) {
        arch = architectures(opt.cuda_arch.empty() ? cfg.value("architectures", Strings{})
                                                   : opt.cuda_arch);
        auto requested = cfg.value("libraries", Strings{});
        libs.insert(requested.begin(), requested.end());
        if (libs.size() != requested.size())
            fail("cuda", "duplicate CUDA libraries in cx.toml");
        if (opt.cudnn)
            libs.insert("cudnn");
        if (opt.cublas)
            libs.insert("cublas");
        standard = cfg.value("standard", 20);
        fast_math = cfg.value("fastMath", false);
        lines = cfg.value("lineInfo", false);
    }
};

std::shared_ptr<CudaBackend> inspect(const Settings &cfg, [[maybe_unused]] const Compiler *host) {
    auto gpu = std::make_shared<CudaBackend>();
    if (!env("CX_ACTIVE_SDK").empty() && env("CX_CUDA_SDK") != "1")
        fail("cuda", "the relocatable SDK needs CX_CUDA_SDK=1 to expose the installed NVIDIA "
                     "toolkit and GPU driver");
    for (const char *envvar : {"NVCC_PREPEND_FLAGS", "NVCC_APPEND_FLAGS", "NVCC_CCBIN"})
        if (!env(envvar).empty())
            fail("cuda", string("unset ") + envvar + " so build options match the lock.");
    const auto nvcc = fs::canonical(driver());
    const auto toolkit = nvcc.parent_path().parent_path();
    if (!valid_prefix(toolkit))
        fail("cuda", "unsupported character in CUDA toolkit path");
    auto inc = existing({toolkit / "include/cuda_runtime.h",
                         toolkit / "targets/x86_64-linux/include/cuda_runtime.h"},
                        "cuda_runtime.h under the selected toolkit")
                   .parent_path();
    auto version = trim(invoke(nvcc, {"--version"}, toolkit, "querying nvcc"));
    std::smatch match;
    if (!std::regex_search(version, match, std::regex(R"(V([0-9]+\.[0-9]+\.[0-9]+))")))
        fail("cuda", "unrecognized nvcc version");
    auto supported = invoke(nvcc, {"--list-gpu-code"}, toolkit, "querying CUDA targets");
    std::set<string> codes;
    std::istringstream list(supported);
    for (string code; list >> code;)
        codes.insert(code);
    auto &args = gpu->compile;
#ifdef _WIN32
    for (const char *key : {"CX_CUDA_HOST", "CCC_OVERRIDE_OPTIONS", "CL", "_CL_"})
        if (!env(key).empty())
            fail("cuda", string("unset ") + key + " for the Clang MinGW CUDA backend");
    const auto compiler = cuda_clang();
    const auto triple = trim(invoke(compiler, {"--no-default-config", "-dumpmachine"}, toolkit,
                                    "querying CUDA Clang target"));
    if (triple != "x86_64-w64-windows-gnu" && triple != "x86_64-w64-mingw32")
        fail("cuda", "CUDA needs an x86_64 MinGW Clang driver. Got " + triple);
    const auto report = run_process(
        compiler, {"--no-default-config", "--target=nvptx64-nvidia-cuda", "--print-supported-cpus"},
        toolkit);
    if (report.status)
        fail("cuda", "selected Clang cannot target NVPTX. " + trim(report.err));
    std::istringstream targets(report.out + "\n" + report.err);
    std::set<string> processors;
    for (string word; targets >> word;)
        if (word.starts_with("sm_"))
            processors.insert(word);
    for (const auto &arch : cfg.arch)
        if (!processors.contains("sm_" + arch))
            fail("cuda", "selected Clang does not support sm_" + arch);
    gpu->clang = true;
    gpu->driver = compiler;
    auto support = this_exe().parent_path().parent_path() / "support/cx/cuda/clang-mingw";
    args = {"--no-default-config",
            "-x",
            "cuda",
            "--cuda-path=" + u8(toolkit),
            "-std=c++" + std::to_string(cfg.standard),
            "-I" + u8(support)};
    if (fs::is_directory(inc / "cccl"))
        args.emplace_back("-I" + u8(inc / "cccl"));
    const auto hostversion = trim(invoke(compiler, {"--no-default-config", "-dumpversion"}, toolkit,
                                         "querying CUDA Clang version"));
#else
    auto compiler = host_compiler(inc);
    gpu->driver = nvcc;
    args = {"--compiler-bindir", u8(compiler), "--std=c++" + std::to_string(cfg.standard),
            "--cudart=shared"};
    const auto hostversion =
        trim(invoke(compiler, {"-dumpfullversion"}, toolkit, "querying nvcc host compiler"));
#endif
    for (const auto &arch : cfg.arch) {
        if (!codes.contains("sm_" + arch))
            fail("cuda", "nvcc does not support sm_" + arch + ". Available: " + trim(supported));
        args.push_back(gpu->clang ? "--cuda-gpu-arch=sm_" + arch
                                  : "--generate-code=arch=compute_" + arch + ",code=sm_" + arch);
    }
    if (cfg.fast_math)
        args.emplace_back(gpu->clang ? "-ffast-math" : "--use_fast_math");
    if (cfg.lines)
        args.emplace_back(gpu->clang ? "-gline-tables-only" : "--generate-line-info");
    auto &data = gpu->identity;
    data = {{"schema", "cx.cuda/1"},     {"nvcc", match[1].str()},    {"standard", cfg.standard},
            {"architectures", cfg.arch}, {"libraries", cfg.libs},     {"fastMath", cfg.fast_math},
            {"lineInfo", cfg.lines},     {"hostVersion", hostversion}};
    Json inputs = Json::object();
    auto pin = [&](const string &name, const Path &file) {
        if (!fs::is_regular_file(file))
            fail("cuda", "missing CUDA component " + name);
        inputs[name] = file_hash(file);
    };
    pin("nvcc", nvcc);
    pin("host", compiler);
#ifdef _WIN32
    data["deviceCompiler"] = "clang-mingw";
    data["target"] = triple;
    // Compile CUDA host code with the same C++ headers as the .cpp units.
    // The host installation's GCC version may differ from Clang's default.
    if (host && host->family == "cxc") {
        const auto include =
            host->exe.parent_path().parent_path() / "include/c++" / host->engine_version;
        pin("cxxconfig", include / host->triple / "bits/c++config.h");
        args.emplace_back("-nostdinc++");
        for (const auto &p : {include, include / host->triple, include / "backward"})
            args.insert(args.end(), {"-isystem", u8(p)});
        data["cxxHeaders"] = host->engine_version;
    }
    // The MinGW LLD frontend understands both GCC and Clang COMDAT records.
    // GNU ld's SAME_SIZE check otherwise compares alignment padding with the
    // unpadded length of a Clang typeinfo object.
    const auto lld = tool("ld.lld");
    pin("ld.lld", lld);
    gpu->link.emplace_back("-fuse-ld=lld");
    data["linker"] = "ld.lld";
    pin("math-bridge", support / "crt/math_functions.hpp");
    pin("ptxas", toolkit / "bin/ptxas.exe");
    pin("fatbinary", toolkit / "bin/fatbinary.exe");
    pin("libdevice", toolkit / "nvvm/libdevice/libdevice.10.bc");
    pin("curand_mtgp32_kernel.h", inc / "curand_mtgp32_kernel.h");
    auto resource = path(trim(invoke(compiler, {"--no-default-config", "-print-resource-dir"},
                                     toolkit, "locating Clang CUDA headers")));
    pin("clang-cuda", resource / "include/__clang_cuda_runtime_wrapper.h");
    for (auto &file : fs::directory_iterator(compiler.parent_path())) {
        auto name = u8(file.path().filename());
        if ((name.starts_with("libLLVM") || name == "libclang-cpp.dll") && name.ends_with(".dll"))
            pin(name, file.path());
    }
    Strings bins{u8(lld.parent_path()), u8(toolkit / "bin")};
    if (host)
        bins.insert(bins.begin(), u8(host->exe.parent_path()));
    auto runtime = [&](const string &name, const Path &base) {
        const string version = name == "cudart"  ? match[1].str()
                               : name == "cudnn" ? data.at("cudnn").get<string>()
                                                 : string{};
        const auto major = version.substr(0, version.find('.'));
        const auto dll = cuda_dll(name, base, major);
        pin(u8(dll.filename()), dll);
        // PE GNU ld reads exports directly. The MSVC import library for cudart
        // can pull in objects which depend on an incompatible CRT.
        gpu->link.push_back(u8(dll));
        const auto dir = u8(dll.parent_path());
        if (std::find(bins.begin(), bins.end(), dir) == bins.end())
            bins.push_back(dir);
    };
#else
    for (const string f : {"bin/ptxas", "bin/cudafe++", "bin/fatbinary", "bin/nvcc.profile",
                           "nvvm/bin/cicc", "nvvm/libdevice/libdevice.10.bc"})
        if (fs::is_regular_file(toolkit / f))
            pin(f, toolkit / f);
    if (u8(compiler.filename()).find("g++") != string::npos) {
        const auto frontend = trim(
            invoke(compiler, {"-print-prog-name=cc1plus"}, toolkit, "locating CUDA host frontend"));
        if (path(frontend).is_absolute())
            pin("cc1plus", path(frontend));
    }
    std::set<Path> library_paths;
    auto runtime = [&](const string &name, const Path &base) {
        auto file = "lib" + name + ".so";
        auto library = existing({base / "lib64" / file, base / "lib" / file,
                                 base / "targets/x86_64-linux/lib" / file,
                                 base / "lib/x86_64-linux-gnu" / file},
                                file + " under " + u8(base));
        auto d = library.parent_path();
        pin(file, library);
        if (library_paths.insert(d).second)
            gpu->link.insert(gpu->link.end(), {"-L" + u8(d), "-Wl,-rpath," + u8(d)});
        gpu->link.emplace_back("-l" + name);
    };
#endif
    pin("cuda_runtime.h", inc / "cuda_runtime.h");
    gpu->search = {"-isystem", u8(inc)};
    for (auto &lib : cfg.libs) {
        if (lib == "cudnn") {
            auto root = prefix("CUDNN_ROOT");
            if (root.empty()) {
                root = toolkit;
#ifndef _WIN32
                if (!fs::is_regular_file(inc / "cudnn.h") &&
                    fs::is_regular_file("/usr/include/cudnn.h"))
                    root = "/usr";
#endif
            }
            auto header =
                existing({root / "include/cudnn.h", root / "include/x86_64-linux-gnu/cudnn.h"},
                         "cudnn.h. Set CUDNN_ROOT to the matching cuDNN SDK.");
            auto folder = header.parent_path();
            if (folder != inc && folder != "/usr/include")
                gpu->search.insert(gpu->search.end(), {"-isystem", u8(folder)});
            pin("cudnn.h", header);
            const auto path = folder / "cudnn_version.h";
            pin("cudnn_version.h", path);
            auto macros = read(path);
            Strings parts;
            for (string k : {"MAJOR", "MINOR", "PATCHLEVEL"}) {
                std::smatch n;
                if (!std::regex_search(
                        macros, n,
                        std::regex("#[ \\t]*define[ \\t]+CUDNN_" + k + "[ \\t]+([0-9]+)")))
                    fail("cuda", "cannot read cuDNN version from " + u8(path));
                parts.push_back(n[1]);
            }
            data["cudnn"] = join(parts, ".");
            runtime(lib, root);
        } else {
            runtime(lib, toolkit);
        }
    }
    runtime("cudart", toolkit);
#ifdef _WIN32
    // Apply only to this CX process and its child processes. No registry writes.
    auto inherited = env("PATH");
    for (auto it = bins.rbegin(); it != bins.rend(); ++it)
        prepend_windows_path(inherited, path(*it));
    set_windows_env("PATH", inherited);
#endif
    data["components"] = inputs;
    data["sha256"] = hash(data.dump());
    return gpu;
}

const char *sample = R"CU(#include <cuda_runtime.h>
#include <cstdio>
__global__ void twice(int* out) { out[threadIdx.x] = 2 * threadIdx.x; }
int main() {
    int *data = nullptr, host[32]{};
    if (cudaMalloc(&data, sizeof(host)) != cudaSuccess) return 1;
    twice<<<1,32>>>(data);
    auto status = cudaMemcpy(host, data, sizeof(host), cudaMemcpyDeviceToHost);
    if (cudaFree(data) != cudaSuccess || status != cudaSuccess || host[21] != 42) return 2;
    std::printf("%d\n", host[21]);
    return 0;
}
)CU";
} // namespace

std::vector<Strings> CudaBackend::scans(const Strings &args) const {
    if (!clang) {
        auto flags = args;
        flags.emplace_back("-Xcompiler=-Wdate-time");
        return {std::move(flags)};
    }
    // Clang's default -M only reflects host preprocessing. Device-only headers,
    // even those included under just one __CUDA_ARCH__, belong to the cache key.
    Strings common, targets;
    for (auto &arg : args)
        (arg.starts_with("--cuda-gpu-arch=") ? targets : common).push_back(arg);
    if (targets.empty())
        fail("cuda", "no CUDA architecture for dependency scan");
    common.insert(common.end(), {"-Wdate-time", "-Wno-error=date-time"});
    std::vector<Strings> passes{common};
    passes.front().insert(passes.front().end(), {"--cuda-host-only", targets.front()});
    for (auto &t : targets) {
        auto &device = passes.emplace_back(common);
        device.insert(device.end(), {"--cuda-device-only", t});
    }
    return passes;
}

bool cuda_requested(const Options &opt) {
    return opt.cuda || opt.cudnn || opt.cublas || !opt.cuda_arch.empty();
}

void select_cuda(Compiler &cc, const Plan &plan, const Options &opt) {
    Json selected;
    for (auto &[id, node] : plan.nodes) {
        if (node.is_host || !node.cfg.contains("cuda"))
            continue;
        if (node.registry.is_object())
            fail("cuda", "registry sources cannot enable a CUDA toolkit implicitly");
        const auto &cfg = node.cfg.at("cuda");
        if (selected.is_null())
            selected = cfg;
        else {
            auto a = Settings(selected, opt);
            auto b = Settings(cfg, opt);
            if (a.arch != b.arch || a.standard != b.standard || a.fast_math != b.fast_math ||
                a.lines != b.lines)
                fail("cuda", id + " requires different CUDA device settings");
            a.libs.insert(b.libs.begin(), b.libs.end());
            selected["libraries"] = a.libs;
        }
    }
    if (selected.is_null() && !cuda_requested(opt))
        return;
    if (selected.is_null())
        selected = Json::object();
    if (cc.freestanding() || !cc.target_root.empty() || plan.target.id != host().id ||
        (plan.target.id != "linux-x64" && plan.target.id != "windows-x64-gnu"))
        fail("cuda", "CUDA requires a native hosted Linux or Windows x86-64 target");
    if (semantic_safety(plan, opt))
        fail("safety", "CXC Strict cannot verify CUDA device code. Build a separate audited legacy "
                       "component.");
    for (const auto &[id, n] : plan.nodes)
        if (!n.is_host && n.cfg.contains("native"))
            fail("cuda",
                 id + " uses an explicit native source set. Use a CUDA package under src/.");
    if (opt.asan || opt.ubsan || opt.tsan || opt.command == "coverage" || opt.command == "fuzz")
        fail("cuda",
             "host-only sanitizer and coverage arguments cannot instrument CUDA device units");
    cc.cuda = inspect(Settings(selected, opt), &cc);
}

void cuda_project(std::map<Path, string> &files, const Options &opt, const string &mode) {
    if (mode != "legacy")
        fail("safety",
             "CUDA device code requires an explicit --safety legacy when creating a package");
    if (opt.lib || opt.workspace || opt.runtime == "freestanding")
        fail("cuda", "the CUDA starter requires a hosted application");
    Settings settings(Json::object(), opt);
    files["cx.toml"] += "\n[cuda]\narchitectures = " + Json(settings.arch).dump() +
                        "\nstandard = 20\nlibraries = " + Json(settings.libs).dump() + "\n";
    if (files.erase("src/main.cpp"))
        files["src/main.cu"] = sample;
}

int cuda_command(const Options &opt) {
    std::optional<Compiler> selected;
#ifdef _WIN32
    selected.emplace(opt.compiler);
#endif
    auto gpu = inspect(Settings(Json::object(), opt), selected ? &*selected : nullptr);
    auto result = gpu->identity;
    result["path"] = u8(gpu->driver);
    result["deviceCompiler"] = gpu->clang ? "clang-mingw" : "nvcc";
    result["command"] = "cuda";
    result["action"] = opt.action;
    result["ok"] = true;
    if (opt.action == "probe") {
        if (!selected)
            selected.emplace(opt.compiler);
        auto &cc = *selected;
        Temp dir;
        string code = sample;
        string before;
        string checks;
        if (opt.cudnn) {
            before += "#include <cudnn.h>\n";
            checks += "cudnnHandle_t h{}; if (cudnnGetVersion() != CUDNN_VERSION || "
                      "cudnnCreate(&h) != CUDNN_STATUS_SUCCESS) return 3; if (cudnnDestroy(h) != "
                      "CUDNN_STATUS_SUCCESS) return 4;\n";
        }
        if (opt.cublas) {
            before += "#include <cublas_v2.h>\n";
            checks += "cublasHandle_t b{}; if (cublasCreate(&b) != CUBLAS_STATUS_SUCCESS) return "
                      "5; if (cublasDestroy(b) != CUBLAS_STATUS_SUCCESS) return 6;\n";
        }
        code.insert(code.find("int *data"), checks);
        code.insert(code.find("std::printf"), R"GPU(int device{}, driver{}, runtime{};
    cudaDeviceProp p{};
    if (cudaGetDevice(&device) != cudaSuccess || cudaGetDeviceProperties(&p,device) != cudaSuccess ||
        cudaDriverGetVersion(&driver) != cudaSuccess || cudaRuntimeGetVersion(&runtime) != cudaSuccess) return 7;
    std::printf("%d %d %d %d %zu\n",p.major,p.minor,driver,runtime,p.totalGlobalMem);
    )GPU");
        write(dir.dir / "probe.cu", before + code);
        auto args = gpu->compile;
        args.insert(args.end(), gpu->search.begin(), gpu->search.end());
        args.insert(args.end(), {"-c", "probe.cu", "-o", "probe.o"});
        invoke(gpu->driver, args, dir.dir, "compiling the GPU probe");
        auto executable = binary(dir.dir / "probe");
        args = {"probe.o", "-o", u8(executable.filename())};
        args.insert(args.end(), gpu->link.begin(), gpu->link.end());
        invoke(cc.exe, args, dir.dir, "linking the GPU probe");
        auto test = run_process(executable, {}, dir.dir);
        int major{}, minor{}, driver{}, runtime{}, answer{};
        unsigned long long memory{};
        std::istringstream report(test.out);
        if (test.status || !(report >> major >> minor >> driver >> runtime >> memory >> answer) ||
            answer != 42)
            fail("cuda", "device probe failed (exit " + std::to_string(test.status) +
                             "). Check GPU architecture, driver and shared libraries. " +
                             trim(test.err));
        result["device"] = {{"major", major},      {"minor", minor},     {"memoryBytes", memory},
                            {"driverApi", driver}, {"runtime", runtime}, {"kernelResult", answer}};
        result["linkerDriver"] = cc.data();
    }
    if (opt.json)
        std::cout << json_text(result);
    else {
        std::cout << "CUDA " << result["nvcc"].get<string>() << "  " << u8(gpu->driver) << "\n";
        if (result.contains("cudnn"))
            std::cout << "cuDNN " << result["cudnn"].get<string>() << "\n";
        if (result.contains("device"))
            std::cout << "GPU probe passed  " << result["device"].dump() << "\n";
    }
    return 0;
}
} // namespace cx
