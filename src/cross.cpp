#include "cross.hpp"
#include "inputs.hpp"
#include "wasm.hpp"
#include <fstream>
#include <algorithm>
#include <cctype>

namespace cx {
bool windows_cross(const string &id) { return id == "windows-x64-gnu" && host().id == "linux-x64"; }

bool windows_cross(const Compiler &cc) {
    return !cc.target_root.empty() && cc.triple == "x86_64-w64-mingw32";
}

namespace {
bool interop() {
#ifdef __linux__
    std::ifstream registration("/proc/sys/fs/binfmt_misc/WSLInterop");
    string status;
    return fs::is_regular_file("/init") && std::getline(registration, status) &&
           status == "enabled";
#else
    return false;
#endif
}
Path configured_runner() {
    auto requested = env("CX_WINDOWS_RUNNER");
    if (requested.empty() || requested == "none")
        return {};
    const auto file = path(requested);
    if (!file.is_absolute() || !fs::is_regular_file(file))
        fail("target", "CX_WINDOWS_RUNNER must name an absolute executable or 'none'");
    return fs::canonical(file);
}
} // namespace

string target_runner(const string &id) {
    if (id.empty() || id == host().id)
        return "native";
    if (windows_cross(id)) {
        if (env("CX_WINDOWS_RUNNER") == "none")
            return "unavailable";
        if (!configured_runner().empty())
            return "external-windows";
        return interop() ? "wsl-interop" : "unavailable";
    }
    if (wasm_target(id))
        return "wasmtime";
    return id == "linux-arm64" ? "qemu-aarch64" : "unavailable";
}

string windows_runner_key() {
    auto id = target_runner("windows-x64-gnu");
    auto exe = configured_runner();
    return exe.empty() ? id : id + u8(exe) + file_identity(exe);
}

Path mingw_tool(const Path &root, const string &name) {
    auto tool = root / "x86_64-w64-mingw32/bin" / name;
    if (!fs::is_regular_file(tool) || fs::is_symlink(tool) || !inside(root, fs::canonical(tool)))
        fail("target", "missing Windows target tool " + name);
    return tool;
}

std::pair<Path, Strings> windows_command(const Path &exe, const Strings &args, const Options &opt) {
    if (opt.isolated)
        fail("target",
             "Linux isolation cannot contain a Windows process. Run the sandbox on Windows.");
    const auto mode = target_runner("windows-x64-gnu");
    if (mode == "wsl-interop") {
        if (opt.timeout > 0)
            fail("target",
                 "WSL interop cannot enforce a Windows job timeout. Use the native Windows SDK.");
        return {exe, args};
    }
    if (mode == "external-windows") {
        auto forwarded = args;
        forwarded.insert(forwarded.begin(), u8(exe));
        return {configured_runner(), forwarded};
    }
    fail("target", "Windows execution needs WSL interop or CX_WINDOWS_RUNNER. Use cx build to "
                   "produce a PE without running it.");
}

// PE32+ offsets have the same little-endian representation on every host.
// Check each reference against the section's raw data before reading a name.
Strings windows_imports(const Path &image) {
    using offset = std::size_t;
    const auto data = read(image);
    auto bad = [&] { fail("pe", "invalid 64-bit PE image " + u8(image)); };
    auto range = [&](offset pos, offset count) {
        if (pos > data.size() || count > data.size() - pos)
            bad();
    };
    auto u16 = [&](offset pos) -> uint32_t {
        range(pos, 2);
        return static_cast<unsigned char>(data[pos]) |
               (uint32_t(static_cast<unsigned char>(data[pos + 1])) << 8);
    };
    auto u32 = [&](offset pos) -> uint32_t { return u16(pos) | (u16(pos + 2) << 16); };
    if (u16(0) != 0x5a4d)
        bad();
    offset nt = u32(0x3c), optional = nt + 24;
    auto count = u16(nt + 6), bytes = u16(nt + 20);
    if (u32(nt) != 0x4550 || u16(optional) != 0x20b || bytes < 112 || count == 0 || count > 1024)
        bad();
    const auto first = optional + bytes;
    range(first, count * 40);
    if (u32(optional + 108) <= 1)
        return {};
    if (bytes < 128)
        bad();
    auto import_rva = u32(optional + 120);
    if (!import_rva)
        return {};
    auto location = [&](uint32_t rva, offset length) -> offset {
        for (size_t i = 0; i < count; ++i) {
            offset header = first + i * 40;
            uint32_t va = u32(header + 12), size = u32(header + 16);
            if (rva < va || rva - va >= size)
                continue;
            if (length > size - (rva - va))
                bad();
            offset at = offset(u32(header + 20)) + (rva - va);
            range(at, length);
            return at;
        }
        bad();
        return 0;
    };
    Strings imports;
    for (unsigned i = 0; i < 4096; ++i) {
        if (import_rva > UINT32_MAX - i * 20)
            bad();
        auto ref = u32(location(import_rva + i * 20, 20) + 12);
        if (!ref)
            return imports;
        auto start = location(ref, 1);
        auto end = data.find('\0', start);
        if (end == string::npos || end == start || end - start > 255)
            bad();
        location(ref, end - start + 1);
        auto name = data.substr(start, end - start);
        if (name.find_first_of(":/\\") != string::npos || name == "." || name == "..")
            fail("pe", "unexpected DLL name");
        imports.push_back(name);
    }
    fail("pe", "too many imports");
}

std::vector<Path> windows_libraries(const Path &image, const std::vector<Path> &roots) {
    std::vector<Path> pending{image}, result;
    std::set<string> seen;
    for (size_t i = 0; i < pending.size(); ++i) {
        if (i > 1024)
            fail("pe", "DLL graph exceeds the traversal limit");
        for (auto name : windows_imports(pending[i])) {
            auto key = name;
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!seen.insert(key).second || key.starts_with("api-ms-win-") ||
                key.starts_with("ext-ms-"))
                continue;
            for (auto &root : roots) {
                auto item = root / path(name);
                if (!fs::is_regular_file(item) || fs::is_symlink(item) || !inside(root, item))
                    continue;
                result.push_back(item);
                pending.push_back(item);
                break;
            }
        }
    }
    return result;
}

void stage_pe_runtime(const Compiler &compiler, const Path &image) {
    if (!windows_cross(compiler))
        return;
    const auto bin = compiler.target_root / "x86_64-w64-mingw32/bin";
    for (auto &lib : windows_libraries(image, {bin, image.parent_path()})) {
        if (lib.parent_path() != bin)
            continue;
        const auto dest = image.parent_path() / lib.filename();
        if (fs::is_symlink(dest))
            fail("pe", "unexpected DLL symlink " + u8(dest));
        if (!fs::exists(dest) || file_hash(dest) != file_hash(lib))
            write(dest, read(lib));
    }
}
} // namespace cx
