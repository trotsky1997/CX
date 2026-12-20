#include "cx.hpp"
#include <uv.h>
#include <picosha2.h>
#include <openssl/evp.h>
#include <array>
#include <cstdlib>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/file.h>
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
    std::array<char, 32768> storage{};
    size_t n = storage.size();
    if (uv_os_getenv(name, storage.data(), &n) == 0)
        return {storage.data(), n};
    return {};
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
    std::array<unsigned char, 12> bytes{};
    if (uv_random(nullptr, nullptr, bytes.data(), bytes.size(), 0, nullptr))
        fail("system", "cannot create a temporary name");
    return picosha2::bytes_to_hex_string(bytes.begin(), bytes.end());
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
string hash(const string &input) {
    std::array<unsigned char, EVP_MAX_MD_SIZE> result{};
    unsigned len = 0;
    if (!EVP_Digest(input.data(), input.size(), result.data(), &len, EVP_sha256(), nullptr) ||
        len != 32)
        fail("hash", "SHA-256 digest failed");
    static constexpr char digits[] = "0123456789abcdef";
    string out(64, '0');
    for (size_t i = 0; i < 32; ++i) {
        out[i * 2] = digits[result[i] >> 4];
        out[i * 2 + 1] = digits[result[i] & 15];
    }
    return out;
}
string file_hash(const Path &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f)
        fail("read", "cannot hash " + u8(p));
    std::array<unsigned char, 65536> buffer{};
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!ctx || !EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr))
        fail("hash", "SHA-256 initialization failed");
    while (f) {
        f.read(reinterpret_cast<char *>(buffer.data()), buffer.size());
        if (!EVP_DigestUpdate(ctx.get(), buffer.data(), static_cast<size_t>(f.gcount())))
            fail("hash", "SHA-256 update failed");
    }
    if (!f.eof())
        fail("read", "cannot finish hashing " + u8(p));
    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned len = 0;
    if (!EVP_DigestFinal_ex(ctx.get(), digest.data(), &len) || len != 32)
        fail("hash", "SHA-256 digest failed");
    return picosha2::bytes_to_hex_string(digest.begin(), digest.begin() + len);
}
Path this_exe() {
    std::array<char, 32768> b{};
    size_t n = b.size();
    if (uv_exepath(b.data(), &n))
        fail("system", "cannot find cx executable");
    return path(string(b.data(), n));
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

namespace {
struct Stream {
    uv_pipe_t pipe{};
    string text;
    bool overflow = false;
    int error = 0;
    void start() {
        pipe.data = this;
        auto rc = uv_read_start(
            reinterpret_cast<uv_stream_t *>(&pipe),
            [](uv_handle_t *, size_t, uv_buf_t *b) { *b = uv_buf_init(new char[32768], 32768); },
            [](uv_stream_t *h, ssize_t n, const uv_buf_t *b) {
                auto &s = *static_cast<Stream *>(h->data);
                if (n < 0) {
                    if (n != UV_EOF)
                        s.error = static_cast<int>(n);
                    uv_close(reinterpret_cast<uv_handle_t *>(h), nullptr);
                } else if (n > 0) {
                    if (s.text.size() + static_cast<size_t>(n) > 16 * 1024 * 1024)
                        s.overflow = true;
                    else if (!s.overflow)
                        s.text.append(b->base, static_cast<size_t>(n));
                }
                delete[] b->base;
            });
        if (rc < 0) {
            error = rc;
            uv_close(reinterpret_cast<uv_handle_t *>(&pipe), nullptr);
        }
    }
};
std::vector<char *> pointers(Strings &data) {
    std::vector<char *> result;
    for (auto &s : data)
        result.push_back(s.data());
    result.push_back(nullptr);
    return result;
}
} // namespace
static Result spawn_child(const Path &program, const Strings &args, const Path &dir, bool capture,
                          int input, const std::map<string, string> *extra = nullptr) {
    string file = u8(program), cwd = u8(dir);
    if (verbose) {
        auto shown = args;
        for (size_t i = 1; i < shown.size(); ++i)
            if (shown[i - 1] == "--env" || shown[i - 1] == "--wasi-env")
                shown[i] = "<redacted>";
        cerr << "    > " << file << " " << join(shown, " ") << "\n";
    }
    Strings av{file};
    av.insert(av.end(), args.begin(), args.end());
    auto argv = pointers(av);
    uv_loop_t loop;
    if (uv_loop_init(&loop))
        fail("spawn", "cannot create process loop");
    uv_stdio_container_t io[3]{};
    Stream out, err;
    for (int i = 0; i < 3; ++i) {
        if (!capture) {
            io[i].flags = UV_INHERIT_FD;
            io[i].data.fd = i;
        } else if (i) {
            auto &s = i == 1 ? out : err;
            uv_pipe_init(&loop, &s.pipe, 0);
            io[i].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_WRITABLE_PIPE);
            io[i].data.stream = reinterpret_cast<uv_stream_t *>(&s.pipe);
        }
    }
    if (input >= 0) {
        io[0].flags = UV_INHERIT_FD;
        io[0].data.fd = input;
    }
    uv_process_t child{};
    uv_process_options_t opts{};
    int code = -1;
    child.data = &code;
    opts.file = file.c_str();
    opts.args = argv.data();
    opts.cwd = cwd.c_str();
    opts.env = nullptr;
    Strings environment;
    std::vector<char *> vars;
    if (extra) {
        uv_env_item_t *items = nullptr;
        int count = 0;
        if (uv_os_environ(&items, &count) < 0)
            fail("spawn", "cannot get process environment");
        for (int i = 0; i < count; ++i) {
            bool shadow = false;
            for (const auto &[name, _] : *extra) {
#ifdef _WIN32
                if (_stricmp(name.c_str(), items[i].name) == 0)
                    shadow = true;
#else
                if (name == items[i].name)
                    shadow = true;
#endif
            }
            if (!shadow)
                environment.push_back(string(items[i].name) + "=" + items[i].value);
        }
        uv_os_free_environ(items, count);
        for (auto &[key, value] : *extra)
            environment.push_back(key + "=" + value);
        vars = pointers(environment);
        opts.env = vars.data();
    }
#ifdef _WIN32
    if (capture)
        opts.flags |= UV_PROCESS_WINDOWS_HIDE;
#endif
    opts.stdio_count = 3;
    opts.stdio = io;
    opts.exit_cb = [](uv_process_t *p, int64_t status, int sig) {
        *static_cast<int *>(p->data) = sig ? 128 + sig : static_cast<int>(status);
        uv_close(reinterpret_cast<uv_handle_t *>(p), nullptr);
    };
    auto rc = uv_spawn(&loop, &child, &opts);
    if (rc < 0) {
        uv_walk(
            &loop,
            [](uv_handle_t *h, void *) {
                if (!uv_is_closing(h))
                    uv_close(h, nullptr);
            },
            nullptr);
    } else if (capture) {
        out.start();
        err.start();
    }
    uv_run(&loop, UV_RUN_DEFAULT);
    uv_loop_close(&loop);
    if (rc < 0)
        fail("spawn", file + ": " + uv_strerror(rc));
    if (out.error || err.error)
        fail("capture", file + (out.error ? ": reading stdout: " : ": reading stderr: ") +
                            uv_strerror(out.error ? out.error : err.error));
    if (out.overflow || err.overflow)
        fail("capture", file + (out.overflow ? ": stdout" : ": stderr") +
                            " exceeded the 16 MiB limit per stream");
    return {code, std::move(out.text), std::move(err.text)};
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
Result run_process(const Path &program, const Strings &args, const Path &dir, bool capture) {
    return spawn_child(program, args, dir, capture, -1);
}
Result run_capture(const Path &program, const Strings &args, const Path &dir) {
    // Capture only the output streams. Preserve pipeline input for cx run/eval.
    return spawn_child(program, args, dir, true, 0);
}
Result run_input(const Path &program, const Strings &args, const Path &dir, const string &data) {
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
