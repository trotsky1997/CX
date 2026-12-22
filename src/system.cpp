#include "cx.hpp"
#include "child.hpp"
#include "codec.hpp"
#include <array>
#include <cstdlib>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace cx {
bool verbose = false;
string u8(const Path &p) {
    auto s = p.generic_u8string();
    return {reinterpret_cast<const char *>(s.data()), s.size()};
}
Path path(const string &s) {
    if (s.find('\0') != string::npos)
        fail("path", "NUL in path");
    return Path(std::u8string(s.begin(), s.end()));
}
string trim(string s) {
    auto i = s.find_first_not_of(" \t\n\r");
    if (i == string::npos)
        return {};
    return s.substr(i, s.find_last_not_of(" \t\n\r") - i + 1);
}
string join(const Strings &v, const string &sep) {
    string s;
    for (const auto &e : v) {
        if (!s.empty())
            s += sep;
        s += e;
    }
    return s;
}

string env(const char *name) {
#ifdef _WIN32
    auto key = path(name);
    DWORD size = GetEnvironmentVariableW(key.c_str(), nullptr, 0);
    if (!size)
        return {};
    std::wstring value(size, L'\0');
    auto n = GetEnvironmentVariableW(key.c_str(), value.data(), size);
    if (!n || n >= size)
        return {};
    value.resize(n);
    auto bytes = Path(value).u8string();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
#else
    auto value = std::getenv(name);
    return value ? value : "";
#endif
}
string read(const Path &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f)
        fail("read", "cannot open " + u8(p));
    std::ostringstream s;
    s << f.rdbuf();
    if (f.bad())
        fail("read", "cannot read " + u8(p));
    return s.str();
}

string nonce() {
    std::array<char, 12> bytes;
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(bytes.data()), ULONG(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        fail("system", "cannot create a temporary name");
#else
    size_t offset = 0;
    while (offset < bytes.size()) {
        auto count = getrandom(bytes.data() + offset, bytes.size() - offset, 0);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            fail("system", "cannot create a temporary name");
        offset += static_cast<size_t>(count);
    }
#endif
    return hex_bytes({bytes.data(), bytes.size()});
}
void write(const Path &p, const string &s) {
    fs::create_directories(p.parent_path());
    Path tmp = p;
    tmp += ".tmp-" + nonce();
    try {
        std::ofstream f(tmp, std::ios::binary);
        f.write(s.data(), static_cast<std::streamsize>(s.size()));
        f.close();
        if (!f)
            fail("write", "cannot write " + u8(p));
#ifdef _WIN32
        if (!MoveFileExW(tmp.c_str(), p.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            fail("write", "cannot replace " + u8(p) + " (Windows error " +
                              std::to_string(GetLastError()) + ")");
#else
        fs::rename(tmp, p);
#endif
    } catch (...) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        throw;
    }
}

Path this_exe() {
#ifdef _WIN32
    std::wstring image(32768, L'\0');
    auto n = GetModuleFileNameW(nullptr, image.data(), DWORD(image.size()));
    if (!n || n >= image.size())
        fail("system", "cannot find cx executable");
    image.resize(n);
    return Path(std::move(image));
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}
Path binary(const Path &p) {
#ifdef _WIN32
    Path q = p;
    if (p.extension() != ".exe")
        q += ".exe";
    return q;
#else
    return p;
#endif
}
Path tool(const string &which) {
    const char *var = which == "cxc"                           ? "CX_CXC"
                      : which == "curl"                        ? "CX_CURL"
                      : which == "clang-scan-deps"             ? "CX_SCANNER"
                      : (which == "clang++" || which == "g++") ? "CX_CXX"
                                                               : nullptr;
    auto specified = var ? env(var) : "";
    if (!specified.empty()) {
        Path p = path(specified);
        if (p.is_absolute() && fs::is_regular_file(p))
            return p.lexically_normal();
        fail("tool", string(var) + " must be the absolute path of an executable, got " + specified);
    }
    auto home = this_exe().parent_path();
    if (which == "cxc") {
        for (const auto &candidate : {home / "cxc", home.parent_path() / "lib/cxc/bin/cxc",
                                      home.parent_path() / "cxc/bin/cxc"}) {
            auto p = binary(candidate);
            if (fs::is_regular_file(p))
                return fs::canonical(p);
        }
    }
    for (const auto &dir : {home, home.parent_path()}) {
        if (which != "g++")
            continue;
        auto p = binary(dir / "sdk" / "mingw64" / "bin" / "g++");
        if (fs::is_regular_file(p))
            return fs::canonical(p);
    }
#ifdef _WIN32
    constexpr char sep = ';';
#else
    constexpr char sep = ':';
#endif
    std::istringstream paths(env("PATH"));
    string dir;
    while (std::getline(paths, dir, sep)) {
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"')
            dir = dir.substr(1, dir.size() - 2);
        auto p = binary(path(dir) / which);
        if (p.is_absolute() && fs::is_regular_file(p))
            return p.lexically_normal();
    }
    if (which == "curl")
        fail("tool", "catalog queries need curl or --index-dir with a local snapshot");
    fail("tool", "could not find " + which +
                     (var ? ". Set " + string(var) + " to its absolute path." : " on PATH."));
}
bool inside(const Path &parent, const Path &candidate) {
    auto base = fs::weakly_canonical(parent);
    auto full = fs::weakly_canonical(candidate);
    auto rel = full.lexically_relative(base);
    if (rel.empty() || rel.has_root_path() || *rel.begin() == "..")
        return false;
#ifdef _WIN32
    // weakly_canonical alone does not resolve all MinGW reparse points.
    auto cur = base;
    for (const auto &piece : rel) {
        if (piece == ".")
            continue;
        cur /= piece;
        if (fs::is_symlink(cur))
            return false;
    }
#endif
    return true;
}
Path local(const Path &base, const string &relative, const string &field) {
    auto p = path(relative);
    if (p.empty() || p.has_root_path() || relative.find(':') != string::npos ||
        relative.find('\\') != string::npos || relative.find('\n') != string::npos ||
        relative.find('\r') != string::npos)
        fail("path", field + " needs a relative path with forward slashes, got " + relative);
    for (const auto &part : p)
        if (part == ".." || part == "." || part.empty())
            fail("path", field + " contains an unsafe component: " + relative);
#ifdef _WIN32
    for (auto &part : p) {
        auto text = part.native();
        auto name = text.substr(0, text.find(L'.'));
        while (!name.empty() && name.back() == L' ')
            name.pop_back();
        for (auto &ch : name)
            if (ch >= L'a' && ch <= L'z')
                ch -= L'a' - L'A';
        if (text.ends_with(L'.') || text.ends_with(L' ') ||
            text.find_first_of(L"<>\"|?*") != std::wstring::npos || name == L"CON" ||
            name == L"AUX" || name == L"PRN" || name == L"NUL" || name == L"CONIN$" ||
            name == L"CONOUT$" ||
            (name.size() == 4 && (name.starts_with(L"COM") || name.starts_with(L"LPT")) &&
             std::wstring_view(L"0123456789\u00b9\u00b2\u00b3").find(name[3]) !=
                 std::wstring::npos))
            fail("path", field + " contains a reserved Windows name: " + relative);
    }
#endif
    if (!inside(base, base / p))
        fail("path", field + " escapes " + u8(base) + ": " + relative);
    return fs::weakly_canonical(base / p);
}
Temp::Temp() : dir(fs::temp_directory_path() / ("cx-" + nonce())) {
    if (!fs::create_directory(dir))
        fail("temp", "cannot create " + u8(dir));
#ifndef _WIN32
    fs::permissions(dir, fs::perms::owner_all);
#endif
}
Temp::~Temp() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
}
Lock::Lock(const Path &file) {
#ifdef _WIN32
    handle = reinterpret_cast<intptr_t>(CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                                                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                                    nullptr));
    if (handle != -1)
        return;
#else
    handle = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (handle >= 0) {
        if (!flock(static_cast<int>(handle), LOCK_EX | LOCK_NB))
            return;
        close(static_cast<int>(handle));
    }
#endif
    fail("busy",
         "cannot acquire " + u8(file) + ". Check permissions or wait for the other CX build.");
}
Lock::~Lock() {
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(handle));
#else
    close(static_cast<int>(handle));
#endif
}

static internal::ProcessResult spawn_child(const Path &program, const Strings &args,
                                           const Path &dir, bool capture, int input,
                                           const std::map<string, string> *extra = nullptr) {
    for (auto &arg : args)
        if (arg.find('\0') != string::npos)
            fail("arguments", "NUL in process argument");
    if (verbose) {
        auto shown = args;
        for (size_t i = 1; i < shown.size(); ++i)
            if (shown[i - 1] == "--env" || shown[i - 1] == "--wasi-env")
                shown[i] = "<redacted>";
        cerr << "    > " << u8(program) << " " << join(shown, " ") << "\n";
    }
    return child::run(program, args, dir, capture, input, extra);
}
#ifdef _WIN32
string invoke_environment(const Path &program, Strings args, const Path &dir, const string &name,
                          const std::map<string, string> &environment) {
    auto r = spawn_child(program, args, dir, true, -1, &environment);
    if (r.status)
        fail("child", name + " failed: " + trim(r.err + "\n" + r.out));
    return r.out;
}
#endif
internal::ProcessResult run_process(const Path &program, const Strings &args, const Path &dir,
                                    bool capture) {
    return spawn_child(program, args, dir, capture, -1);
}
internal::ProcessResult run_capture(const Path &program, const Strings &args, const Path &dir) {
    // Capture only the output streams. Preserve pipeline input for cx run/eval.
    return spawn_child(program, args, dir, true, 0);
}
internal::ProcessResult run_input(const Path &program, const Strings &args, const Path &dir,
                                  const string &data) {
#ifdef _WIN32
    Temp spool;
    auto file = spool.dir / "stdin.bin";
    write(file, data);
    struct Input {
        int fd;
        ~Input() {
            if (fd >= 0)
                _close(fd);
        }
    } input{_wopen(file.c_str(), _O_RDONLY | _O_BINARY | _O_NOINHERIT)};
    if (input.fd < 0)
        fail("spawn", "cannot open binary input stream");
    return spawn_child(program, args, dir, true, input.fd);
#else
    struct Input {
        int fd;
        ~Input() {
            if (fd >= 0)
                ::close(fd);
        }
    } file{memfd_create("cx-stdin", MFD_CLOEXEC)};
    if (file.fd < 0)
        fail("spawn", "anonymous input buffer unavailable");
    size_t total = 0;
    while (total < data.size()) {
        auto n = ::write(file.fd, data.data() + total, data.size() - total);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            fail("spawn", "cannot prepare program input");
        total += static_cast<size_t>(n);
    }
    if (lseek(file.fd, 0, SEEK_SET) != 0)
        fail("spawn", "cannot rewind program input");
    return spawn_child(program, args, dir, true, file.fd);
#endif
}
string invoke(const Path &program, const Strings &args, const Path &dir, const string &action,
              string *diagnostics) {
    auto r = run_process(program, args, dir);
    if (r.status)
        fail("compiler", action + " failed (exit " + std::to_string(r.status) + ")\n" +
                             trim(r.err + "\n" + r.out));
    if (diagnostics)
        *diagnostics = r.err;
    if (!r.err.empty())
        cerr << r.err;
    return r.out;
}
} // namespace cx
