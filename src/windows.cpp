#ifdef _WIN32
#include "windows.hpp"
#include "cross.hpp"
#include "snapshot.hpp"
#include "inputs.hpp"
#include "parallel.hpp"
#include <aclapi.h>
#include <userenv.h>
#include <psapi.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <limits>
#include <cwctype>
#include <utility>
#include "child.hpp"
#include <io.h>
#include <thread>

namespace cx::fs {
namespace {
Path api_path(const Path &input) {
    if (input.empty())
        return input;
    auto full = std::filesystem::absolute(input).lexically_normal();
    full.make_preferred();
    auto text = full.native();
    if (text.starts_with(L"\\\\?\\") || text.starts_with(L"\\\\.\\"))
        return full;
    if (text.starts_with(L"\\\\"))
        return Path(L"\\\\?\\UNC\\" + text.substr(2));
    return Path(L"\\\\?\\" + text);
}
bool skip_denied(directory_options options, DWORD error) {
    return error == ERROR_ACCESS_DENIED &&
           (options & directory_options::skip_permission_denied) != directory_options::none;
}
} // namespace

// Resolve through a handle. A restricted worker can open its own directories
// without permission to inspect each ancestor of the private checkout.
Path canonical(const Path &p) {
    const auto native = api_path(p);
    HANDLE f = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw filesystem_error("cannot open path", p,
                               std::error_code(int(GetLastError()), std::system_category()));
    std::wstring value(32768, L'\0');
    auto n = GetFinalPathNameByHandleW(f, value.data(), DWORD(value.size()),
                                       FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    auto saved = GetLastError();
    CloseHandle(f);
    if (!n || n >= value.size())
        throw filesystem_error("cannot resolve path", p,
                               std::error_code(int(saved), std::system_category()));
    value.resize(n);
    if (value.starts_with(L"\\\\?\\UNC\\"))
        value = L"\\\\" + value.substr(8);
    else if (value.starts_with(L"\\\\?\\") && value.size() > 5 && value[5] == L':')
        value.erase(0, 4);
    return Path(value);
}
Path canonical(const Path &p, std::error_code &ec) {
    ec.clear();
    try {
        return cx::fs::canonical(p);
    } catch (const filesystem_error &error) {
        ec = error.code();
        return {};
    }
}
Path weakly_canonical(const Path &input) {
    auto value = std::filesystem::absolute(input).lexically_normal();
    auto base = value;
    while (GetFileAttributesW(api_path(base).c_str()) == INVALID_FILE_ATTRIBUTES) {
        auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND &&
            error != ERROR_DIRECTORY && error != ERROR_INVALID_NAME)
            throw filesystem_error("cannot inspect path", base,
                                   std::error_code(int(error), std::system_category()));
        auto parent = base.parent_path();
        if (parent == base)
            return value;
        base = std::move(parent);
    }
    auto normalized = cx::fs::canonical(base);
    if (value == base)
        return normalized;
    return normalized / value.lexically_relative(base);
}
bool is_symlink(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    if (p.empty())
        return false;
    try {
        DWORD flags = GetFileAttributesW(api_path(p).c_str());
        if (flags != INVALID_FILE_ATTRIBUTES)
            return (flags & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND &&
            error != ERROR_INVALID_NAME && error != ERROR_DIRECTORY)
            ec = std::error_code(int(error), std::system_category());
    } catch (const filesystem_error &error) {
        ec = error.code();
    } catch (const std::bad_alloc &) {
        ec = std::make_error_code(std::errc::not_enough_memory);
    } catch (...) {
        ec = std::make_error_code(std::errc::io_error);
    }
    return false;
}
bool is_symlink(const Path &p) {
    std::error_code ec;
    bool result = cx::fs::is_symlink(p, ec);
    if (ec)
        throw filesystem_error("cannot inspect link", p, ec);
    return result;
}
struct directory_iterator::State {
    Path root;
    directory_options options = directory_options::none;
    HANDLE find = INVALID_HANDLE_VALUE;
    directory_entry entry;
    bool ended = true;
    ~State() { close(); }
    void close() {
        if (find != INVALID_HANDLE_VALUE)
            FindClose(std::exchange(find, INVALID_HANDLE_VALUE));
        ended = true;
    }
    void select(const WIN32_FIND_DATAW &data, std::error_code &ec) {
        entry.assign(root / data.cFileName, ec);
        if (ec)
            close();
    }
    void next(std::error_code &ec) {
        WIN32_FIND_DATAW data{};
        while (FindNextFileW(find, &data)) {
            const std::wstring_view name(data.cFileName);
            if (name != L"." && name != L"..") {
                select(data, ec);
                return;
            }
        }
        const auto error = GetLastError();
        close();
        if (error != ERROR_NO_MORE_FILES && !skip_denied(options, error))
            ec = std::error_code(int(error), std::system_category());
    }
};
directory_iterator::directory_iterator(const Path &root)
    : directory_iterator(root, directory_options::none) {}
directory_iterator::directory_iterator(const Path &root, std::error_code &ec)
    : directory_iterator(root, directory_options::none, ec) {}
directory_iterator::directory_iterator(const Path &root, directory_options options) {
    std::error_code ec;
    *this = directory_iterator(root, options, ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory", root, ec);
}
directory_iterator::directory_iterator(const Path &root, directory_options options,
                                       std::error_code &ec) {
    ec.clear();
    if (root.empty()) {
        ec = std::make_error_code(std::errc::no_such_file_or_directory);
        return;
    }
    auto state = std::make_shared<State>();
    state->root = root;
    state->options = options;
    WIN32_FIND_DATAW data{};
    Path pattern;
    try {
        pattern = api_path(root / L"*");
    } catch (const filesystem_error &error) {
        ec = error.code();
        return;
    }
    state->find = FindFirstFileW(pattern.c_str(), &data);
    if (state->find == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (skip_denied(options, error))
            return;
        if (error == ERROR_FILE_NOT_FOUND) {
            const auto flags = GetFileAttributesW(api_path(root).c_str());
            if (flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY))
                return;
        }
        ec = std::error_code(int(error), std::system_category());
        return;
    }
    state->ended = false;
    const std::wstring_view name(data.cFileName);
    if (name == L"." || name == L"..")
        state->next(ec);
    else
        state->select(data, ec);
    impl = std::move(state);
}
directory_iterator::reference directory_iterator::operator*() const { return impl->entry; }
directory_iterator::pointer directory_iterator::operator->() const { return &impl->entry; }
directory_iterator &directory_iterator::increment(std::error_code &ec) {
    ec.clear();
    if (impl && !impl->ended)
        impl->next(ec);
    return *this;
}
directory_iterator &directory_iterator::operator++() {
    std::error_code ec;
    const auto root = impl->root;
    increment(ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory", root, ec);
    return *this;
}
bool directory_iterator::operator==(const directory_iterator &other) const {
    const bool ended = !impl || impl->ended;
    const bool other_ended = !other.impl || other.impl->ended;
    return ended || other_ended ? ended == other_ended : impl == other.impl;
}

struct recursive_directory_iterator::State {
    std::vector<directory_iterator> stack;
    directory_options options = directory_options::none;
    bool pending = true;
};
recursive_directory_iterator::recursive_directory_iterator(const Path &root) {
    std::error_code ec;
    *this = recursive_directory_iterator(root, directory_options::none, ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory tree", root, ec);
}
recursive_directory_iterator::recursive_directory_iterator(const Path &root,
                                                           directory_options options,
                                                           std::error_code &ec) {
    ec.clear();
    if (cx::fs::is_symlink(root, ec))
        ec = std::make_error_code(std::errc::too_many_symbolic_link_levels);
    if (ec)
        return;
    auto first = directory_iterator(root, options, ec);
    if (ec || first == directory_iterator())
        return;
    impl = std::make_shared<State>();
    impl->options = options;
    impl->stack.push_back(std::move(first));
}
const directory_entry &recursive_directory_iterator::operator*() const {
    return *impl->stack.back();
}
const directory_entry *recursive_directory_iterator::operator->() const { return &**this; }
recursive_directory_iterator &recursive_directory_iterator::increment(std::error_code &ec) {
    ec.clear();
    if (!impl || impl->stack.empty())
        return *this;
    const auto current = **this;
    const bool descend = std::exchange(impl->pending, true);
    const bool link = cx::fs::is_symlink(current.path(), ec);
    if (!ec && descend && !link && current.is_directory(ec)) {
        auto child = directory_iterator(current.path(), impl->options, ec);
        if (!ec && child != directory_iterator()) {
            impl->stack.push_back(std::move(child));
            return *this;
        }
    }
    while (!ec && !impl->stack.empty()) {
        impl->stack.back().increment(ec);
        if (!ec && impl->stack.back() != directory_iterator())
            return *this;
        impl->stack.pop_back();
    }
    if (ec)
        impl->stack.clear();
    return *this;
}
recursive_directory_iterator &recursive_directory_iterator::operator++() {
    const auto current = impl->stack.back()->path();
    std::error_code ec;
    increment(ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory tree", current, ec);
    return *this;
}
bool recursive_directory_iterator::operator==(const recursive_directory_iterator &other) const {
    const bool ended = !impl || impl->stack.empty();
    const bool other_ended = !other.impl || other.impl->stack.empty();
    return ended || other_ended ? ended == other_ended : impl == other.impl;
}
void recursive_directory_iterator::disable_recursion_pending() {
    impl->pending = false;
}
int recursive_directory_iterator::depth() const { return int(impl->stack.size()) - 1; }
uintmax_t remove_all(const Path &p) {
    if (p.empty())
        return 0;
    if (cx::fs::is_symlink(p)) {
        const auto native = api_path(p);
        auto flags = GetFileAttributesW(native.c_str());
        if (!((flags & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(native.c_str())
                                                 : DeleteFileW(native.c_str())))
            throw filesystem_error("cannot remove reparse point", p,
                                   std::error_code(int(GetLastError()), std::system_category()));
        return 1;
    }
    uintmax_t total = 0;
    if (std::filesystem::is_directory(p))
        for (auto &child : cx::fs::directory_iterator(p))
            total += cx::fs::remove_all(child.path());
    return total + std::filesystem::remove(api_path(p));
}
uintmax_t remove_all(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    try {
        return cx::fs::remove_all(p);
    } catch (const filesystem_error &e) {
        ec = e.code();
    } catch (...) {
        ec = std::make_error_code(std::errc::io_error);
    }
    return static_cast<uintmax_t>(-1);
}
void copy(const Path &source, const Path &dest, copy_options options) {
    if (cx::fs::is_symlink(dest))
        throw filesystem_error("refusing to overwrite a reparse point", dest,
                               std::make_error_code(std::errc::too_many_symbolic_link_levels));
    if (cx::fs::is_symlink(source)) {
        if ((options & copy_options::skip_symlinks) != copy_options::none)
            return;
        throw filesystem_error("cannot copy a reparse point", source,
                               std::make_error_code(std::errc::too_many_symbolic_link_levels));
    }
    if (!std::filesystem::is_directory(source) ||
        (options & copy_options::recursive) == copy_options::none) {
        std::filesystem::copy(source, dest, options);
        return;
    }
    std::filesystem::create_directory(dest);
    for (auto &item : cx::fs::directory_iterator(source))
        cx::fs::copy(item.path(), dest / item.path().filename(), options);
}
} // namespace cx::fs

namespace cx {
namespace {
[[noreturn]] void failure(const string &what, DWORD error = GetLastError()) {
    fail("windows", what + " (Windows error " + std::to_string(error) + ")");
}
struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    explicit Handle(HANDLE h) : value(h) {}
    Handle(const Handle &) = delete;
    HANDLE take() { return std::exchange(value, nullptr); }
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
struct Attributes {
    std::vector<std::byte> bytes;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    explicit Attributes(DWORD count) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        bytes.resize(size);
        auto value = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
        if (!InitializeProcThreadAttributeList(value, count, 0, &size))
            failure("cannot create process attributes");
        list = value;
    }
    void add(DWORD_PTR key, void *value, SIZE_T size) {
        if (!UpdateProcThreadAttribute(list, 0, key, value, size, nullptr, nullptr))
            failure("cannot configure process attributes");
    }
    ~Attributes() {
        if (list)
            DeleteProcThreadAttributeList(list);
    }
};
std::wstring quote(const std::wstring &s) {
    std::wstring result = L"\"";
    size_t count = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++count;
            continue;
        }
        if (c == L'"')
            result.append(2 * count + 1, L'\\');
        else
            result.append(count, L'\\');
        count = 0;
        result += c;
    }
    result.append(2 * count, L'\\');
    result += L'"';
    return result;
}
std::wstring control(const string &id, const string &action) {
    return L"Local\\cx.dev." + path(id + "." + action).wstring();
}
std::wstring environment_block(bool sealed, const Path &session, const Path &cwd,
                               const Path &worker, const child::Environment *extra = nullptr) {
    auto insensitive = [](const std::wstring &a, const std::wstring &b) {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    };
    std::map<std::wstring, std::wstring, decltype(insensitive)> entries;
    if (sealed) {
        auto system = path(env("SystemRoot"));
        entries[L"SYSTEMROOT"] = system.wstring();
        entries[L"WINDIR"] = system.wstring();
        entries[L"PATH"] = cwd.wstring() + L";" + (system / L"System32").wstring();
        entries[L"LANG"] = L"C";
        for (auto key : {"LOCALAPPDATA", "APPDATA", "USERPROFILE", "ProgramData", "SystemDrive",
                         "ALLUSERSPROFILE"}) {
            auto value = env(key);
            if (!value.empty())
                entries[path(key).wstring()] = path(value).wstring();
        }
        // CreateProcessW needs LOCALAPPDATA when constructing an AppContainer.
        // Keep minimal CI environments local to the sandbox's writable temp directory.
        if (!entries.contains(L"LOCALAPPDATA"))
            entries[L"LOCALAPPDATA"] = (cwd / (worker.empty() ? L"tmp" : L".cx/tmp")).wstring();
        entries[L"TMP"] = entries[L"TEMP"] = (cwd / L"tmp").wstring();
        if (!worker.empty()) {
            entries[L"PATH"] = (worker / "bin").wstring() + L";" + (system / L"System32").wstring();
            entries[L"TMP"] = entries[L"TEMP"] = (cwd / ".cx/tmp").wstring();
            entries[L"HOME"] = entries[L"TEMP"];
            entries[L"PYTHONDONTWRITEBYTECODE"] = L"1";
            entries[L"PYTHONUTF8"] = L"1";
            entries[L"CX_WORKER_ISOLATED"] = L"1";
            entries[L"CX_WORKER_ROOT"] = cwd.wstring();
        }
    } else {
        auto base = GetEnvironmentStringsW();
        if (!base)
            failure("cannot copy process environment");
        for (auto p = base; *p; p += wcslen(p) + 1) {
            std::wstring row(p);
            auto i = row.find(L'=', 1);
            if (i == std::wstring::npos)
                continue;
            auto name = row.substr(0, i);
            if (extra || _wcsicmp(name.c_str(), L"CX_DEV_DIR"))
                entries[name] = row.substr(i + 1);
        }
        FreeEnvironmentStringsW(base);
    }
    if (extra)
        for (const auto &[key, value] : *extra) {
            if (key.empty() || key.contains('='))
                fail("spawn", "invalid child environment key");
            entries[path(key).wstring()] = path(value).wstring();
        }
    if (!session.empty())
        entries[L"CX_DEV_DIR"] = session.wstring();
    std::wstring result;
    for (auto &[name, value] : entries) {
        result += name + L"=" + value;
        result.push_back(0);
    }
    result.push_back(0);
    return result;
}
} // namespace
std::wstring win_command_line(const Path &exe, const Strings &args) {
    auto result = quote(exe.wstring());
    for (const auto &arg : args) {
        result += L' ';
        result += quote(path(arg).wstring());
    }
    if (result.size() >= 32767)
        fail("arguments", "Windows process command line exceeds 32766 UTF-16 code units");
    return result;
}

void set_windows_env(const char *key, const string &value) {
    if (!SetEnvironmentVariableW(path(key).c_str(), path(value).c_str()))
        failure("cannot set environment variable " + string(key));
}

namespace {
void use_handle(Handle &dest, HANDLE raw, bool input) {
    if (raw && raw != INVALID_HANDLE_VALUE) {
        if (!DuplicateHandle(GetCurrentProcess(), raw, GetCurrentProcess(), &dest.value, 0, TRUE,
                             DUPLICATE_SAME_ACCESS))
            failure("cannot duplicate a standard handle");
        return;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    dest.value = CreateFileW(L"NUL", input ? GENERIC_READ : GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    if (dest.value == INVALID_HANDLE_VALUE)
        failure("cannot prepare standard streams");
}
struct OutputPipe {
    Handle reader;
    child::Capture sink;
    DWORD error = 0;
    void connect(Handle &writer) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        if (!CreatePipe(&reader.value, &writer.value, &sa, 65536) ||
            !SetHandleInformation(reader.value, HANDLE_FLAG_INHERIT, 0))
            failure("cannot create output pipe");
    }
    void drain() noexcept {
        std::array<char, 32768> buffer;
        for (;;) {
            DWORD count;
            if (!ReadFile(reader.value, buffer.data(), DWORD(buffer.size()), &count, nullptr)) {
                auto e = GetLastError();
                if (e != ERROR_BROKEN_PIPE && e != ERROR_HANDLE_EOF)
                    error = e;
                break;
            }
            if (!count)
                break;
            sink.consume(buffer.data(), count);
        }
        CloseHandle(reader.take());
    }
    void check(const string &program, const char *name) const {
        if (error)
            fail("capture",
                 program + ": reading " + name + " (Windows error " + std::to_string(error) + ")");
        sink.check(program, name);
    }
};
} // namespace
internal::ProcessResult child::run(const Path &exe, const Strings &args, const Path &cwd,
                                   bool capture, int input, const Environment *extra) {
    auto cmd = win_command_line(exe, args);
    auto block = extra ? environment_block(false, {}, cwd, {}, extra) : std::wstring{};
    OutputPipe out, err;
    Handle in, output, diagnostics;
    if (input > 0) {
        auto raw = _get_osfhandle(input);
        if (raw == -1)
            fail("spawn", "invalid input handle");
        use_handle(in, reinterpret_cast<HANDLE>(raw), true);
    } else
        use_handle(in, capture && input < 0 ? nullptr : GetStdHandle(STD_INPUT_HANDLE), true);
    if (capture) {
        out.connect(output);
        err.connect(diagnostics);
    } else {
        use_handle(output, GetStdHandle(STD_OUTPUT_HANDLE), false);
        use_handle(diagnostics, GetStdHandle(STD_ERROR_HANDLE), false);
    }
    HANDLE inherited[] = {in.value, output.value, diagnostics.value};
    Attributes attrs(1);
    attrs.add(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited));
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in.value;
    si.StartupInfo.hStdOutput = output.value;
    si.StartupInfo.hStdError = diagnostics.value;
    si.lpAttributeList = attrs.list;
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
    if (capture)
        flags |= CREATE_NO_WINDOW;
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, flags,
                        extra ? block.data() : nullptr, cwd.empty() ? nullptr : cwd.c_str(),
                        &si.StartupInfo, &pi)) {
        auto e = GetLastError();
        fail("spawn", u8(exe) + " (Windows error " + std::to_string(e) + ")");
    }
    Handle process(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(in.take());
    CloseHandle(output.take());
    CloseHandle(diagnostics.take());
    if (capture) {
        try {
            std::jthread other([&] { err.drain(); });
            out.drain();
        } catch (...) {
            TerminateProcess(process.value, 125);
            WaitForSingleObject(process.value, INFINITE);
            throw;
        }
    }
    DWORD status;
    if (WaitForSingleObject(process.value, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(process.value, &status))
        failure("cannot wait for child");
    if (capture) {
        auto name = u8(exe);
        out.check(name, "stdout");
        err.check(name, "stderr");
    }
    return {static_cast<int>(status), std::move(out.sink.bytes), std::move(err.sink.bytes)};
}

void prepend_windows_path(string &search, const Path &dir) {
    auto value = u8(dir);
    string tail;
    for (size_t i = 0; i < search.size();) {
        auto end = search.find(';', i);
        auto entry = search.substr(i, end - i);
        auto normalized = entry;
        if (entry.size() > 1 && entry.front() == '"' && entry.back() == '"')
            normalized = entry.substr(1, entry.size() - 2);
        std::replace(normalized.begin(), normalized.end(), '\\', '/');
        if (!normalized.empty() && _wcsicmp(path(normalized).c_str(), path(value).c_str()) != 0)
            tail += ";" + entry;
        if (end == string::npos)
            break;
        i = end + 1;
    }
    search = value + tail;
}

void windows_environment() {
    auto exe = this_exe();
    auto bin = exe.parent_path();
    auto home = bin.parent_path();
    auto search = env("PATH");
    if (fs::is_regular_file(home / "toolchain.json") &&
        (fs::is_regular_file(bin / "g++.exe") ||
         fs::is_regular_file(home / "lib/cxc/bin/cxc.exe"))) {
        set_windows_env("CX_ACTIVE_SDK", u8(home));
        // Keep CPython from writing __pycache__ into the locked SDK.
        set_windows_env("PYTHONDONTWRITEBYTECODE", "1");
        if (env("PYTHONUTF8").empty())
            set_windows_env("PYTHONUTF8", "1");
        if (fs::is_regular_file(bin / "git.exe")) {
            auto helpers = home / "libexec/git-core";
            if (fs::is_directory(helpers))
                set_windows_env("GIT_EXEC_PATH", u8(helpers));
        }
        auto trust = home / "etc/ssl/certs/ca-bundle.crt";
        if (fs::is_regular_file(trust)) {
            if (env("CURL_CA_BUNDLE").empty())
                set_windows_env("CURL_CA_BUNDLE", u8(trust));
            if (env("GIT_SSL_CAINFO").empty())
                set_windows_env("GIT_SSL_CAINFO", u8(trust));
        }
        auto utils = home / "msys/usr/bin";
        if (fs::is_regular_file(utils / "sh.exe"))
            prepend_windows_path(search, utils);
        prepend_windows_path(search, bin);
    }
    // Keep the search path nonempty even in a minimal CI environment.
    // The development binary may be running with only an external target pack.
    if (search.empty())
        search = u8(bin);
    set_windows_env("PATH", search);
    if (auto p = GetStdHandle(STD_OUTPUT_HANDLE); p && GetFileType(p) == FILE_TYPE_CHAR) {
        static const UINT initial = GetConsoleOutputCP();
        if (initial && initial != CP_UTF8 && SetConsoleOutputCP(CP_UTF8))
            std::atexit([] { SetConsoleOutputCP(initial); });
    }
}
void WindowsProcess::start(const Path &exe, const Strings &args, const Path &dir, bool redirect,
                           const Path &session, PSID sandbox, const Path &worker,
                           const Path &capture) {
    stop();
    code_ = 0;
    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (!job.value)
        failure("cannot allocate job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy{};
    policy.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &policy,
                                 sizeof(policy)))
        failure("cannot enable child cleanup");
    auto cmd = win_command_line(exe, args);
    auto block = environment_block(sandbox != nullptr, session, dir, worker);
    std::array<Handle, 3> handles;
    HANDLE inherited[3]{};
    for (int i = 0; i < 3; i++) {
        if (!capture.empty()) {
            SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
            auto file = i == 0 ? Path(L"NUL") : capture / (i == 1 ? "out" : "err");
            handles[i].value =
                CreateFileW(file.c_str(), i == 0 ? GENERIC_READ : GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                            i == 0 ? OPEN_EXISTING : CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handles[i].value == INVALID_HANDLE_VALUE)
                failure("cannot capture isolated worker");
            inherited[i] = handles[i].value;
            continue;
        }
        DWORD type = i == 0 ? STD_INPUT_HANDLE
                            : (i == 1 && !redirect ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
        auto source = GetStdHandle(type);
        if (!source || source == INVALID_HANDLE_VALUE ||
            !DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &handles[i].value, 0,
                             TRUE, DUPLICATE_SAME_ACCESS)) {
            SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
            handles[i].value =
                CreateFileW(L"NUL", i == 0 ? GENERIC_READ : GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
            if (handles[i].value == INVALID_HANDLE_VALUE)
                failure("cannot prepare standard streams");
        }
        inherited[i] = handles[i].value;
    }
    Attributes attributes(sandbox ? 2 : 1);
    attributes.add(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited));
    SECURITY_CAPABILITIES caps{};
    caps.AppContainerSid = sandbox;
    if (sandbox)
        attributes.add(PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof(caps));
    STARTUPINFOEXW info{};
    info.StartupInfo.cb = sizeof(info);
    info.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    info.StartupInfo.hStdInput = inherited[0];
    info.StartupInfo.hStdOutput = inherited[1];
    info.StartupInfo.hStdError = inherited[2];
    info.lpAttributeList = attributes.list;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT |
                            EXTENDED_STARTUPINFO_PRESENT,
                        block.data(), dir.c_str(), &info.StartupInfo, &pi)) {
        DWORD saved = GetLastError();
        failure("cannot start " + u8(exe), saved);
    }
    Handle process(pi.hProcess), thread(pi.hThread);
    if (!AssignProcessToJobObject(job.value, process.value) ||
        ResumeThread(thread.value) == DWORD(-1)) {
        auto error = GetLastError();
        TerminateProcess(process.value, 125);
        failure("cannot assign process to job", error);
    }
    job_ = job.take();
    process_ = process.take();
}
void WindowsProcess::measure(const Path &file) {
    uint64_t rss = 0;
    // A driver can delegate to cc1plus or as. Observe all descendants and
    // keep the largest process working set. A job also records peak commit.
    std::vector<ULONG_PTR> buffer(66);
    for (;;) {
        auto ids = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(buffer.data());
        if (QueryInformationJobObject(job_, JobObjectBasicProcessIdList, ids,
                                      DWORD(buffer.size() * sizeof(ULONG_PTR)), nullptr)) {
            for (DWORD i = 0; i < ids->NumberOfProcessIdsInList; ++i) {
                Handle child(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE,
                                         DWORD(ids->ProcessIdList[i])));
                PROCESS_MEMORY_COUNTERS c{};
                if (child.value && K32GetProcessMemoryInfo(child.value, &c, sizeof(c)))
                    rss = std::max(rss, uint64_t(c.PeakWorkingSetSize));
            }
        } else if (GetLastError() == ERROR_MORE_DATA && buffer.size() < 4096)
            buffer.resize(buffer.size() * 2);
        auto state = WaitForSingleObject(process_, 3);
        if (state == WAIT_OBJECT_0)
            break;
        if (state != WAIT_TIMEOUT)
            failure("cannot sample compiler process");
    }
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting{};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION memory{};
    if (!QueryInformationJobObject(job_, JobObjectBasicAccountingInformation, &accounting,
                                   sizeof(accounting), nullptr) ||
        !QueryInformationJobObject(job_, JobObjectExtendedLimitInformation, &memory, sizeof(memory),
                                   nullptr))
        failure("cannot collect compiler resource usage");
    write(file, std::to_string((rss + 1023) / 1024) + " " +
                    std::to_string(accounting.TotalPageFaultCount) + " " +
                    std::to_string(memory.PeakJobMemoryUsed) + "\n");
}
void WindowsProcess::swap(WindowsProcess &other) {
    std::swap(process_, other.process_);
    std::swap(job_, other.job_);
    std::swap(code_, other.code_);
}
bool WindowsProcess::wait_for(DWORD ms) {
    if (!process_)
        return true;
    DWORD state = WaitForSingleObject(process_, ms);
    if (state == WAIT_TIMEOUT)
        return false;
    DWORD exit = 1;
    if (state != WAIT_OBJECT_0 || !GetExitCodeProcess(process_, &exit))
        failure("cannot wait for child");
    code_ = static_cast<int>(exit);
    CloseHandle(process_);
    process_ = nullptr;
    CloseHandle(job_);
    job_ = nullptr;
    return true;
}
void WindowsProcess::stop() {
    if (job_)
        TerminateJobObject(job_, 125);
    if (process_) {
        WaitForSingleObject(process_, 3000);
        CloseHandle(process_);
        process_ = nullptr;
    }
    if (job_) {
        CloseHandle(job_);
        job_ = nullptr;
    }
}
WindowsControls::WindowsControls() {
    auto id = std::to_string(GetCurrentProcessId());
    pause_ = CreateEventW(nullptr, FALSE, FALSE, control(id, "pause").c_str());
    retry_ = CreateEventW(nullptr, FALSE, FALSE, control(id, "retry").c_str());
    stop_ = CreateEventW(nullptr, FALSE, FALSE, control(id, "stop").c_str());
    if (!pause_ || !retry_ || !stop_)
        failure("cannot open watch controls");
}
WindowsControls::~WindowsControls() {
    CloseHandle(pause_);
    CloseHandle(retry_);
    CloseHandle(stop_);
}
int windows_watch_signal(const string &id, const string &action) {
    if (id.empty() || id.size() > 10 || id.find_first_not_of("0123456789") != string::npos ||
        (action != "pause" && action != "retry" && action != "stop"))
        fail("watch", "expected PID and pause, retry or stop");
    Handle event(OpenEventW(EVENT_MODIFY_STATE, FALSE, control(id, action).c_str()));
    if (!event.value || !SetEvent(event.value))
        failure("cannot signal watch process");
    return 0;
}

void windows_copy_libraries(const Path &image, const Path &dest) {
    std::vector<Path> roots{image.parent_path(), this_exe().parent_path()};
    try {
        roots.push_back(tool("g++").parent_path());
    } catch (const internal::Failure &) {
    }
    for (auto &file : windows_libraries(image, roots)) {
        auto target = dest / file.filename();
        if (fs::exists(target)) {
            if (file_hash(file) != file_hash(target))
                fail("pe", "conflicting DLL in staging area");
        } else
            fs::copy_file(file, target);
    }
}
namespace {
class Box {
    std::wstring name_;
    void access(const Path &file, bool modify) {
        EXPLICIT_ACCESSW ea{};
        ea.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
        if (modify)
            ea.grfAccessPermissions |= GENERIC_WRITE | DELETE | FILE_DELETE_CHILD;
        ea.grfAccessMode = GRANT_ACCESS;
        ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType = TRUSTEE_IS_GROUP;
        ea.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);
        auto path = file.wstring();
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        PACL old = nullptr, acl = nullptr;
        DWORD status = GetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                             nullptr, nullptr, &old, nullptr, &descriptor);
        if (!status)
            status = SetEntriesInAclW(1, &ea, old, &acl);
        if (!status)
            status = SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                           nullptr, nullptr, acl, nullptr);
        if (acl)
            LocalFree(acl);
        if (descriptor)
            LocalFree(descriptor);
        if (status)
            failure("cannot grant AppContainer access to staging directory", status);
    }

  public:
    Temp storage;
    PSID sid = nullptr;
    Path root = storage.dir, scratch = root / L"tmp";
    explicit Box(const string &worker = {}) {
        name_ = worker.empty() ? L"CX.Job." + path(nonce()).wstring()
                               : L"CX.Worker." + path(worker).wstring();
        auto status = CreateAppContainerProfile(name_.c_str(), name_.c_str(),
                                                L"CX isolated command", nullptr, 0, &sid);
        if (FAILED(status))
            failure("cannot create AppContainer profile", status);
        try {
            access(root, false);
            fs::create_directory(scratch);
            access(scratch, true);
        } catch (...) {
            FreeSid(sid);
            DeleteAppContainerProfile(name_.c_str());
            throw;
        }
    }
    void prepare(const Path &dir, bool modify) {
        if (fs::is_symlink(dir))
            fail("worker", "unexpected reparse point");
        if (fs::create_directory(dir))
            access(dir, modify);
        else if (!fs::is_directory(dir))
            fail("worker", "expected private directory");
    }
    Box(const Box &) = delete;
    ~Box() {
        FreeSid(sid);
        DeleteAppContainerProfile(name_.c_str());
    }
    Path program(const Path &original) {
        auto dest = root / original.filename();
        fs::copy_file(original, dest);
        windows_copy_libraries(original, root);
        return dest;
    }
    bool safe_regular(const Path &p) {
        auto flags = GetFileAttributesW(p.c_str());
        return flags != INVALID_FILE_ATTRIBUTES &&
               !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
               inside(root, p) && fs::hard_link_count(p) == 1;
    }
};
} // namespace
namespace {
bool inside_worker() {
    if (env("CX_WORKER_ISOLATED") != "1")
        return false;
    Handle token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value))
        failure("cannot inspect worker token");
    DWORD bytes = 0, sealed = 0;
    if (!GetTokenInformation(token.value, TokenIsAppContainer, &sealed, sizeof(sealed), &bytes) ||
        !sealed)
        return false;
    TOKEN_GROUPS caps{};
    return GetTokenInformation(token.value, TokenCapabilities, &caps, sizeof(caps), &bytes) &&
           caps.GroupCount == 0;
}
// The compiler tree contains only materialized files, never links or aliases
// into the host SDK. This keeps ACL changes inside the private worker directory.
// Only pure, tool-free CXC requests can omit the secondary compilers. The
// lock controls pruning, never the location of an executable or a directory.
bool cxc_worker_only(const Tree &files, const Strings &args) {
    if (std::find(args.begin(), args.end(), "--allow-tools") != args.end())
        return false;
    auto lock = Json::parse(files.at("cx.lock"), nullptr, false);
    if (!lock.is_object() || !lock.contains("requests") || !lock.at("requests").is_object() ||
        lock.at("requests").empty())
        return false;
    for (const auto &entry : lock.at("requests")) {
        if (!entry.is_object() || !entry.contains("compiler") ||
            !entry.at("compiler").is_object() || entry.at("compiler").value("family", "") != "cxc")
            return false;
    }
    return true;
}
void provision_worker(const Path &dir, bool cxc_only) {
    auto exe = this_exe();
    auto source = exe.parent_path().parent_path();
    const auto cxc = source / "lib/cxc";
    bool bundled = fs::is_regular_file(cxc / "bin/cxc.exe");
    bool standalone = bundled && fs::is_regular_file(source / "toolchain.json") &&
                      !fs::is_regular_file(source / "bin/g++.exe");
    cxc_only = bundled && (cxc_only || standalone);
    auto tc = standalone ? source : tool("g++").parent_path().parent_path();
    string embedded = file_identity(cxc / "bin/cxc.exe");
    const auto engines = cxc / "libexec/gcc";
    if (fs::is_directory(engines) && !fs::is_symlink(engines))
        for (const auto &target : fs::directory_iterator(engines))
            if (target.is_directory() && !fs::is_symlink(target))
                for (const auto &version : fs::directory_iterator(target))
                    if (version.is_directory() && !fs::is_symlink(version))
                        embedded += file_identity(version.path() / "cc1plus.exe");
    auto identity =
        hash(Json::array({"cx-worker-win-6", cxc_only, u8(source), embedded,
                          file_identity(source / "support"), file_identity(tc / "bin/g++.exe"),
                          file_identity(tc / "bin/clang++.exe"), file_identity(tc / "bin"),
                          file_identity(tc / "include"), file_identity(tc / "lib"),
                          file_identity(tc / "toolchain.json")})
                 .dump());
    auto marker = dir / "receipt";
    auto image = dir / "tools";
    if (!fs::is_symlink(marker) && fs::is_regular_file(marker) && read(marker) == identity &&
        !fs::is_symlink(image) && fs::is_regular_file(image / "bin/cx.exe")) {
        if (file_hash(image / "bin/cx.exe") != file_hash(exe)) {
            auto host = local(image, "bin/cx.exe", "private worker executable");
            write(host, read(exe));
        }
        return;
    }
    if (fs::exists(image) || fs::is_symlink(image))
        fs::remove_all(image);
    if (!fs::create_directory(image))
        fail("worker", "cannot reserve the private SDK image");
    using Copy = std::pair<Path, Path>;
    std::vector<Copy> files;
    auto add = [&](const Path &from, const Path &to) {
        if (fs::is_symlink(from))
            fail("worker", "reparse point in compiler installation");
        if (fs::is_regular_file(from))
            files.emplace_back(from, to);
    };
    auto tree = [&](const Path &root, const Path &rel) {
        if (!fs::is_directory(root / rel))
            return;
        if (fs::is_symlink(root / rel))
            fail("worker", "reparse point at SDK directory");
        for (auto &e : fs::recursive_directory_iterator(root / rel)) {
            if (fs::is_symlink(e.path()))
                fail("worker", "reparse point in SDK files");
            if (e.is_regular_file())
                add(e.path(), e.path().lexically_relative(root));
        }
    };
    if (!cxc_only) {
        for (auto part : {"include", "lib/gcc", "lib/clang", "lib/ldscripts", "x86_64-w64-mingw32"})
            tree(tc, part);
        for (auto &entry : fs::directory_iterator(tc / "lib")) {
            auto p = entry.path();
            auto name = u8(p.filename());
            if (entry.is_directory() && name.starts_with("python3.")) {
                tree(tc, Path("lib") / p.filename());
                continue;
            }
            if ((p.extension() == ".a" || p.extension() == ".o" || p.extension() == ".json" ||
                 p.extension() == ".spec") &&
                !name.starts_with("libLLVM") && !name.starts_with("libclang"))
                add(p, Path("lib") / p.filename());
        }
        for (auto &entry : fs::directory_iterator(tc / "bin")) {
            auto p = entry.path();
            auto name = u8(p.filename());
            static const std::set<string> tools = {"g++.exe",
                                                   "gcc.exe",
                                                   "clang.exe",
                                                   "clang++.exe",
                                                   "clang-scan-deps.exe",
                                                   "ld.exe",
                                                   "ld.lld.exe",
                                                   "lld.exe",
                                                   "ar.exe",
                                                   "as.exe",
                                                   "objcopy.exe",
                                                   "strip.exe",
                                                   "nm.exe",
                                                   "ranlib.exe",
                                                   "python3.exe",
                                                   "python.exe",
                                                   "python3.14.exe",
                                                   "g++-mapper-server.exe",
                                                   "windres.exe"};
            if (tools.contains(name) || p.extension() == ".dll" || name.starts_with("clang-23.") ||
                name.starts_with("x86_64-w64-mingw32-"))
                add(p, Path("bin") / p.filename());
        }
    }
    for (auto part : {"support", "third_party/include", "cx-index", "schema", "lib/cxc"})
        tree(source, part);
    add(tc / "toolchain.json", "toolchain.json");
    add(exe, "bin/cx.exe");
    std::set<Path> dirs;
    for (auto &item : files)
        dirs.insert((image / item.second).parent_path());
    for (auto &d : dirs)
        fs::create_directories(d);
    parallel_for(files.size(), 6, [&](size_t i) {
        auto &[from, relative] = files[i];
        fs::copy_file(from, image / relative);
    });
    windows_copy_libraries(exe, image / "bin");
    write(marker, identity);
}
} // namespace
internal::ProcessResult windows_worker(const Path &state, const Tree &files, const Path &store,
                                       Path &workspace, const Strings &args, unsigned timeout) {
    auto token = local(state, "namespace", "worker namespace");
    if (!fs::exists(token))
        write(token, nonce());
    auto key = read(token);
    if (key.size() != 24 || key.find_first_not_of("0123456789abcdef") != string::npos)
        fail("worker", "invalid worker namespace");
    Box box(key);
    auto base = local(state, "w-" + key.substr(0, 12), "worker root");
    box.prepare(base, false);
    provision_worker(base, cxc_worker_only(files, args));
    workspace = local(base, "project", "worker project");
    box.prepare(workspace, false);
    auto cache = local(workspace, ".cx", "worker build directory");
    box.prepare(cache, true);
    fs::create_directories(local(cache, "tmp", "worker temp directory"));
    std::vector<Path> stale;
    for (auto &entry : fs::directory_iterator(workspace))
        if (entry.path().filename() != ".cx")
            stale.push_back(entry.path());
    for (auto &file : stale)
        fs::remove_all(file);
    stage(files, workspace);
    stage_packages(store, workspace);
    auto tools = base / "tools";
    Temp output;
    WindowsProcess process;
    process.start(tools / "bin/cx.exe", args, workspace, false, {}, box.sid, tools, output.dir);
    if (timeout > 4294967 || !process.wait_for(timeout ? 1000u * timeout : INFINITE)) {
        process.stop();
        return {124, {}, "worker timed out"};
    }
    for (auto &file : {"out", "err"})
        if (fs::file_size(output.dir / file) > 64 * 1024 * 1024)
            fail("worker", "worker report exceeds 64 MiB");
    return {process.status(), read(output.dir / "out"), read(output.dir / "err")};
}
int windows_job(const Strings &args) {
    if (args.size() < 6)
        fail("job", "incomplete job specification");
    unsigned seconds = 0;
    auto [end, error] = std::from_chars(args[2].data(), args[2].data() + args[2].size(), seconds);
    if (error != std::errc{} || end != args[2].data() + args[2].size() || seconds > 4294967)
        fail("timeout", "invalid timeout");
    auto mode = args.at(3);
    if (mode != "trace" && mode != "box" && mode != "host" && mode != "generate" &&
        mode != "inputs" && mode != "header" && mode != "smoke")
        fail("job", "unsupported job mode");
    auto session = args.at(4) == "-" ? Path{} : fs::canonical(path(args.at(4)));
    auto program = fs::canonical(path(args.at(5)));
    auto cwd = fs::current_path();
    auto exchange = session;
    Strings argv(args.begin() + 6, args.end());
    std::unique_ptr<Box> box;
    Path output, staged;
    Path resource;
    // The worker already runs with a capability-free AppContainer token.
    // Child processes inherit its network and filesystem restrictions.
    if ((mode == "box" || mode == "generate") && inside_worker())
        mode = "host";
    if (mode == "trace") {
        if (session.empty() || !fs::is_directory(session))
            fail("trace", "missing trace output directory");
        resource = session / "usage.txt";
        session.clear();
        exchange.clear();
    } else if (mode != "host") {
        box = std::make_unique<Box>();
        auto source = program;
        if (mode == "smoke") {
            // Copy only the verified distribution, with its relative layout. Never search the host
            // SDK.
            auto root = fs::canonical(cwd);
            if (!inside(root, source))
                fail("pack", "program outside archive");
            auto dst = box->root / "app";
            fs::create_directories(dst);
            for (auto &item : fs::recursive_directory_iterator(root)) {
                if (fs::is_symlink(item.path()))
                    fail("pack", "unexpected link");
                if (!item.is_regular_file())
                    continue;
                auto path = dst / item.path().lexically_relative(root);
                fs::create_directories(path.parent_path());
                fs::copy_file(item.path(), path);
            }
            program = dst / source.lexically_relative(root);
            cwd = dst;
        } else {
            program = box->program(source);
            cwd = box->root;
        }
        if (mode == "box" && argv.size() >= 2 && (argv[0] == "plugin" || argv[0] == "process") &&
            u8(source.filename()).starts_with("test-cx-boundary-probe")) {
            argv[1] = u8(box->program(fs::canonical(path(argv[1]))));
        }
        if (!session.empty()) {
            exchange = box->scratch / L"session";
            fs::create_directory(exchange);
            if (fs::is_regular_file(session / "input.json"))
                fs::copy_file(session / "input.json", exchange / L"input.json");
        }
        if (mode == "inputs") {
            if (argv.empty())
                fail("scenario", "missing input manifest");
            auto inputs = Json::parse(argv.front());
            argv.erase(argv.begin());
            for (auto &[name, digest] : inputs.items()) {
                auto file = local(fs::current_path(), name, "scenario input");
                auto dest = local(cwd, name, "staged input");
                if (fs::exists(dest) || fs::is_symlink(dest) || !fs::is_regular_file(file) ||
                    fs::is_symlink(file))
                    fail("scenario", "invalid input " + name);
                fs::create_directories(dest.parent_path());
                fs::copy_file(file, dest);
                if (file_hash(dest) != digest.get<string>())
                    fail("stale", "input changed during sandbox staging");
            }
        }
        if (mode == "generate") {
            if (argv.empty())
                fail("generator", "missing output");
            output = path(argv.back());
            staged = box->scratch / output.filename();
            argv.back() = u8(staged);
            for (size_t i = 0; i + 1 < argv.size(); ++i) {
                auto from = path(argv[i]);
                auto to = box->root / "input" / std::to_string(i) / from.filename();
                fs::create_directories(to.parent_path());
                fs::copy_file(from, to);
                argv[i] = u8(to);
            }
        }
        if (mode == "header") {
            if (argv.empty())
                fail("generator", "missing header generator description");
            auto spec = Json::parse(argv.front());
            argv.erase(argv.begin());
            auto project = path(spec.at("root"));
            cwd = box->root / "src";
            fs::create_directory(cwd);
            for (auto &item : spec.at("inputs")) {
                auto file = path(item);
                auto rel = u8(file.lexically_relative(project));
                auto target = local(cwd, rel, "generator input");
                fs::create_directories(target.parent_path());
                fs::copy_file(file, target);
            }
            auto script = local(cwd, spec.at("script"), "header generator");
            auto directory = spec.at("cwd").get<string>();
            if (directory != "." && !directory.empty())
                cwd = local(cwd, directory, "generator cwd");
            fs::create_directories(cwd);
            argv.insert(argv.begin(), u8(script));
            if (u8(source.stem()).starts_with("python")) {
                auto lib = source.parent_path().parent_path() / "lib";
                for (auto &entry : fs::directory_iterator(lib)) {
                    auto name = u8(entry.path().filename());
                    if (!entry.is_directory() || !name.starts_with("python3."))
                        continue;
                    auto dest = box->root / "lib" / name;
                    for (auto &file : fs::recursive_directory_iterator(entry.path())) {
                        auto rel = file.path().lexically_relative(entry.path());
                        if (!file.is_regular_file() || fs::is_symlink(file.path()) ||
                            *rel.begin() == "site-packages" || *rel.begin() == "test" ||
                            *rel.begin() == "idlelib" || u8(rel).contains("__pycache__"))
                            continue;
                        if (file.path().extension() != ".py" && file.path().extension() != ".pyd")
                            continue;
                        fs::create_directories((dest / rel).parent_path());
                        fs::copy_file(file.path(), dest / rel);
                    }
                }
                argv.insert(argv.begin(), {"-I", "-B", "-S"});
            }
        }
    }
    WindowsProcess process;
    process.start(program, argv, cwd, false, exchange, box ? box->sid : nullptr);
    if (!session.empty())
        write(session / "started", "1\n");
    if (!resource.empty())
        process.measure(resource);
    auto start = GetTickCount64();
    auto transfer = [&] {
        if (!box || session.empty())
            return;
        auto file = exchange / "state.json";
        if (!box->safe_regular(file))
            return;
        if (fs::file_size(file) > 4 * 1024 * 1024)
            fail("session", "state exceeds 4 MiB");
        auto data = read(file);
        auto next = session / "state.json";
        if (!fs::is_regular_file(next) || read(next) != data)
            write(next, data);
    };
    for (;;) {
        if (process.wait_for(box && !session.empty() ? 20 : seconds ? 100 : INFINITE))
            break;
        if (seconds && GetTickCount64() - start >= 1000ull * seconds) {
            process.stop();
            cerr << "cx[timeout] process exceeded " << seconds << " seconds\n";
            return 124;
        }
        transfer();
    }
    transfer();
    if (!output.empty() && !process.status()) {
        if (!box->safe_regular(staged))
            fail("generator", "missing or unsafe output");
        fs::copy_file(staged, output);
    }
    return process.status();
}
} // namespace cx
#endif
