#include "native_api.hpp"
#include <iostream>
#include "cli_paths.hpp"
#include "manifest.hpp"
#include "runner.hpp"
#include "evidence_scope.hpp"
#include "diagnostic.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include "inputs.hpp"
#include <cerrno>
#include <charconv>
#include <memory>
#ifdef _WIN32
#include "windows.hpp"
#else
#include <poll.h>
#include <sys/inotify.h>
#endif
#include <algorithm>
#include <chrono>
#include <csignal>
#include <regex>
#include "safety.hpp"
#include <sstream>
#include <thread>
#ifndef _WIN32
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace cx {
Strings forward(const Options &o, const string &cmd) {
    Strings args=cli::canonical_path(cmd);
    auto param = [&](const string &key, const string &value) {
        if (!value.empty())
            args.insert(args.end(), {key, value});
    };
    param("-p", o.selector);
    if (o.workspace)
        args.push_back("--workspace");
    if (cmd == "fmt")
        return args;
    if (cmd == "build" || cmd == "check" || cmd == "run")
        param(o.examples ? "--example" : "--bin", o.entry);
    param("--compiler",o.compiler=="native-strict"?"cxc":o.compiler);
    param("--compile-device", o.compile_device);
    if (o.compile_facts && (cmd == "check" || cmd == "build" || cmd == "lint"))
        args.emplace_back("--compile-facts");
    if (o.analyzer_project && cmd == "check") args.emplace_back("--analyzer");
    param("--target", o.target);
    if (cmd == "check" || cmd == "build" || cmd == "run" || cmd == "test" || cmd == "graph" ||
        cmd == "pack" || cmd == "audit" || cmd == "ci" || cmd == "dev" || cmd == "diagnostics" ||
        cmd == "change" || cmd == "compare")
        param("--runtime", o.runtime);
    if (o.cuda)
        args.emplace_back("--cuda");
    if (o.cudnn)
        args.emplace_back("--cudnn");
    if (o.cublas)
        args.emplace_back("--cublas");
    if (!o.cuda_arch.empty())
        param("--cuda-arch", join(o.cuda_arch, ","));
    for (const auto &name : o.wasm_exports)
        param("--wasm-export", name);
    if (o.wasm_exceptions)
        args.emplace_back("--wasm-exceptions");
    if (o.wasm_simd)
        args.emplace_back("--wasm-simd");
    if (o.wasm_reactor)
        args.emplace_back("--wasm-reactor");
    if (cmd == "run" || cmd == "test" || cmd == "pack" || cmd == "bench") {
        param("--invoke", o.wasm_invoke);
        if (o.wasm_memory)
            param("--wasm-memory", std::to_string(o.wasm_memory));
        if (o.wasm_fuel)
            param("--wasm-fuel", std::to_string(o.wasm_fuel));
        for (const auto &directory : o.wasi_dirs)
            param("--wasi-dir", directory);
        for (const auto &value : o.wasi_env)
            param("--wasi-env", value);
    }
    param("--experiment", o.experiment);
    for (auto &value : o.features)
        param("--feature", value);
    if (o.cpp)
        param("--cpp", std::to_string(o.cpp));
    if (o.jobs)
        param("-j", std::to_string(o.jobs));
    if (o.timeout)
        param("--timeout", std::to_string(o.timeout));
    if (o.locked)
        args.push_back("--locked");
    if (o.offline)
        args.push_back("--offline");
    if (o.release)
        args.push_back("--release");
    if (o.allow_tools)
        args.push_back("--allow-tools");
    if (o.strict)
        args.push_back("--strict");
    if (cmd == "check" || cmd == "build" || cmd == "test" || cmd == "run" || cmd == "lint" ||
        cmd == "fix" || cmd == "verify" || cmd == "diagnostics" || cmd == "ci") {
        if (o.verified)
            args.push_back("--verified");
        if (o.portable)
            args.push_back("--portable");
        if (o.deny_warnings)
            args.emplace_back("--deny-warnings");
        param("--safety-baseline", o.safety_baseline);
        param("--safety-baseline-sha256", o.safety_digest);
    }
    if (o.isolated)
        args.push_back("--sandbox");
    if (o.asan)
        args.push_back("--asan");
    if (o.ubsan)
        args.push_back("--ubsan");
    if (o.tsan)
        args.push_back("--tsan");
    if (o.force)
        args.push_back("--rebuild");
    if (cmd == "test") {
        if (o.repeat) param("--repeat", std::to_string(o.repeat));
        param("--seed",o.test_seed);
        if(o.test_max_invocations) param("--max-invocations",std::to_string(o.test_max_invocations));
        param("--filter", o.filter);
        param("--tag", o.tag);
        if (o.affected)
            args.push_back("--affected");
        if (o.command == "test") {
            param("--case", o.label);
            for (const auto &name : o.modules)
                param("--module", name);
            param("--save", o.save);
            param("--since", o.baseline);
            if (o.record_baseline)
                args.push_back("--observe");
        }
    }
    if (cmd == "scenario") {
        args.insert(args.end(), {"replay", o.label});
        if (o.json)
            args.emplace_back("--json");
    }
    return args;
}
namespace {
Json parse_messages(const string &messages) {
    std::istringstream stream(messages);
    string line;
    Json rows = Json::array();
    static const std::regex diagnostic(
        R"(^(.+):([0-9]+):([0-9]+): (fatal error|error|warning|note): (.*)$)");
    // Native CXC emits ERROR: path:line:column: message rather than
    // a GNU-style location followed by the severity.
    static const std::regex native_error(R"(^ERROR: (.+):([0-9]+):([0-9]+): (.+)$)");
    static const std::regex code(R"(\[(-W[^\]]+)\]$)");
    while (std::getline(stream, line)) {
        if (line.ends_with('\r'))
            line.pop_back();
        std::smatch m, rule;
        // Keep the std::regex diagnostic path bounded for generated source lines.
        if (line.size() > 8192)
            line.resize(8192);
        if (std::regex_match(line, m, diagnostic)) {
            string text = m[5].str();
            string kind = std::regex_search(text, rule, code) ? rule[1].str() : "compiler";
            rows.push_back({{"source", m[1].str()},
                            {"line", std::stoi(m[2])},
                            {"column", std::stoi(m[3])},
                            {"severity", m[4].str()},
                            {"message", text},
                            {"code", kind}});
        } else if (std::regex_match(line, m, native_error)) {
            auto coordinate = [](const string& digits, int& value) {
                const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
                return parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size() && value > 0;
            };
            int row = 0, column = 0;
            if (coordinate(m[2].str(), row) && coordinate(m[3].str(), column))
                rows.push_back({{"source", m[1].str()}, {"line", row}, {"column", column},
                                {"severity", "error"}, {"message", m[4].str()}, {"code", "compiler"}});
        } else if (line.starts_with("fix-it:") && !rows.empty())
            rows.back()["fixits"].push_back(line.substr(7));
        else if (line.starts_with("cx[") && !line.starts_with("cx[compiler]"))
            rows.push_back({{"severity", "error"},
                            {"message", line},
                            {"code", line.substr(3, line.find(']') - 3)}});
    }
    return rows;
}
volatile std::sig_atomic_t stopping = 0, toggle_hold = 0, retry_requested = 0;
void signal_stop(int) { stopping = 1; }
#ifndef _WIN32
void signal_pause(int) { toggle_hold = 1; }
void signal_retry(int) { retry_requested = 1; }
#endif

bool skip_dir(const string &name) { return name == ".cx" || name == ".git"; }
string fingerprint(const Path &root) {
    string files;
    std::error_code ec;
    for (auto i = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied, ec);
         !ec && i != fs::recursive_directory_iterator(); i.increment(ec)) {
        string name = u8(i->path().filename());
        if (i->is_directory() && skip_dir(name)) {
            i.disable_recursion_pending();
            continue;
        }
        if (!i->is_regular_file() || name == "cx.lock" || name.ends_with(".swp"))
            continue;
        files += u8(i->path()) + '\n' + file_identity(i->path()) + '\n';
    }
    return hash(files);
}
#ifdef _WIN32
class WatchTree {
    HANDLE notification = INVALID_HANDLE_VALUE;
    Path root;
    string last;

  public:
    explicit WatchTree(const Path &dir) : root(dir) {
        notification = FindFirstChangeNotificationW(
            root.c_str(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE |
                FILE_NOTIFY_CHANGE_ATTRIBUTES);
        last = fingerprint(root);
        if (notification == INVALID_HANDLE_VALUE)
            std::cerr << "Watching  polling file identities (no directory notifications)\n";
    }
    ~WatchTree() {
        if (notification != INVALID_HANDLE_VALUE)
            FindCloseChangeNotification(notification);
    }
    WatchTree(const WatchTree &) = delete;
    bool changed(int wait_ms) {
        if (notification != INVALID_HANDLE_VALUE) {
            auto result = WaitForSingleObject(notification, static_cast<DWORD>(wait_ms));
            if (result == WAIT_TIMEOUT)
                return false;
            if (result != WAIT_OBJECT_0 || !FindNextChangeNotification(notification)) {
                FindCloseChangeNotification(notification);
                notification = INVALID_HANDLE_VALUE;
            }
        } else if (wait_ms > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
        auto current = fingerprint(root);
        if (current == last)
            return false;
        last = std::move(current);
        return true;
    }
};
class LiveApp {
    WindowsProcess child;
    std::unique_ptr<Temp> copy;

  public:
    bool running() const { return child.running(); }
    int status() const { return child.status(); }
    void poll() {
        if (child.running() && child.wait_for(0))
            std::cerr << "  Exited  " << child.status() << "\n";
    }
    void stop() {
        child.stop();
        copy.reset();
    }
    void adopt(LiveApp &candidate) {
        stop();
        child.swap(candidate.child);
        copy.swap(candidate.copy);
    }
    void start(const Path &binary, const Options &settings, const Path &session = {}) {
        stop();
        // The loader pins an open PE image. Give each live revision a private copy.
        copy = std::make_unique<Temp>();
        auto instance = copy->dir / binary.filename();
        fs::copy_file(binary, instance);
        windows_copy_libraries(binary, copy->dir);
        auto [program, args] =
            job_command(instance, settings.passthrough, fs::current_path(), settings, session);
        child.start(program, args, fs::current_path(), settings.json);
        // __winjob must first create the AppContainer and copy the executable
        // and its DLLs. The application's ready timeout starts after CreateProcess.
        if (!session.empty()) {
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            const auto started = session / "started";
            while (!stopping && !fs::is_regular_file(started)) {
                if (child.wait_for(15))
                    break;
                if (std::chrono::steady_clock::now() >= until)
                    fail("session", "timed out preparing the Windows execution environment");
            }
        }
    }
    int wait() {
        while (!stopping && !child.wait_for(15)) {
        }
        return status();
    }
    ~LiveApp() { stop(); }
};
#else
class WatchTree {
    int fd = -1;
    Path root;
    string last;
    bool attach(const Path &dir) {
        return inotify_add_watch(fd, dir.c_str(),
                                 IN_CREATE | IN_DELETE | IN_CLOSE_WRITE | IN_ATTRIB |
                                     IN_MOVED_FROM | IN_MOVED_TO | IN_MOVE_SELF | IN_DELETE_SELF |
                                     IN_ONLYDIR | IN_DONT_FOLLOW) >= 0;
    }
    void reset() {
        if (fd >= 0)
            ::close(fd);
        fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        bool ok = fd >= 0 && attach(root);
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(
                 root, fs::directory_options::skip_permission_denied, ec);
             ok && !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (fs::is_symlink(it->path()))
                continue;
            if (!it->is_directory())
                continue;
            if (skip_dir(u8(it->path().filename())))
                it.disable_recursion_pending();
            else
                ok = attach(it->path());
        }
        if (!ok || ec) {
            if (fd >= 0)
                ::close(fd);
            fd = -1;
            last = fingerprint(root);
            std::cerr
                << "Watching  directory event subscriptions unavailable, polling file identities\n";
        }
    }

  public:
    explicit WatchTree(const Path &path) : root(path) { reset(); }
    ~WatchTree() {
        if (fd >= 0)
            ::close(fd);
    }
    WatchTree(const WatchTree &) = delete;
    bool changed(int wait_ms) {
        if (fd < 0) {
            if (wait_ms > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
            auto value = fingerprint(root);
            if (value == last)
                return false;
            last = std::move(value);
            return true;
        }
        pollfd descriptor{fd, POLLIN, 0};
        auto result = ::poll(&descriptor, 1, wait_ms);
        if (result <= 0)
            return false;
        bool dirty = false, rebuild = false;
        alignas(inotify_event) char data[64 * 1024];
        for (;;) {
            auto size = ::read(fd, data, sizeof(data));
            if (size < 0 && errno == EINTR)
                continue;
            if (size <= 0)
                break;
            for (ssize_t pos = 0; pos < size;) {
                auto *event = reinterpret_cast<const inotify_event *>(data + pos);
                pos += sizeof(*event) + event->len;
                string name = event->len ? event->name : "";
                if (skip_dir(name) || name == "cx.lock" || name.starts_with("cx.lock.tmp-") ||
                    name.ends_with(".swp"))
                    continue;
                dirty = true;
                if (event->mask &
                    (IN_ISDIR | IN_Q_OVERFLOW | IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED))
                    rebuild = true;
            }
        }
        if (rebuild)
            reset();
        return dirty;
    }
};
class LiveApp {
    pid_t pid = -1;
    int code = 0;

  public:
    bool running() const { return pid > 0; }
    int status() const { return code; }
    void poll() {
        int status{};
        if (pid > 0 && waitpid(pid, &status, WNOHANG) == pid) {
            code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            std::cerr << "  Exited  " << code << "\n";
            pid = -1;
        }
    }
    void stop() {
        if (pid <= 0)
            return;
        kill(-pid, SIGTERM);
        for (int i = 0; i < 20 && pid > 0; ++i) {
            poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        if (pid > 0) {
            kill(-pid, SIGKILL);
            waitpid(pid, nullptr, 0);
            pid = -1;
        }
    }
    void adopt(LiveApp &candidate) {
        stop();
        std::swap(pid, candidate.pid);
        std::swap(code, candidate.code);
    }
    void start(const Path &binary, const Options &settings, const Path &session = {}) {
        auto [program, parameters] =
            job_command(binary, settings.passthrough, fs::current_path(), settings, session);
        Strings args{u8(program)};
        args.insert(args.end(), parameters.begin(), parameters.end());
        std::vector<char *> av;
        for (auto &a : args)
            av.push_back(a.data());
        av.push_back(nullptr);
        stop();
        code = 0;
        auto supervisor = getpid();
        pid = fork();
        if (pid < 0)
            fail("watch", "fork failed");
        if (pid == 0) {
            setpgid(0, 0);
            prctl(PR_SET_PDEATHSIG, SIGTERM);
            if (getppid() != supervisor)
                _exit(125);
            std::signal(SIGINT, SIG_DFL);
            std::signal(SIGTERM, SIG_DFL);
            std::signal(SIGUSR1, SIG_DFL);
            std::signal(SIGUSR2, SIG_DFL);
            // Reserve stdout for the parent's JSON Lines stream. The application
            // owns its stdin and can continue writing both channels to the console.
            if (settings.json && dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
                _exit(126);
            execv(program.c_str(), av.data());
            _exit(127);
        }
        setpgid(pid, pid);
    }
    int wait() {
        while (!stopping && running()) {
            poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        return code;
    }
    ~LiveApp() { stop(); }
};
#endif
Json session_state(const Path &file) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file) || fs::file_size(file) > 4 * 1024 * 1024)
        fail("session", "missing, redirected or oversized state");
    auto data = Json::parse(read(file), nullptr, false);
    if (!data.is_object() || data.value("schema", "") != "cx-state/1" ||
        !data.contains("version") || !data.at("version").is_number_integer() ||
        !data.contains("payload") || !data.at("payload").is_object() || !data.contains("format") ||
        !data.at("format").is_string())
        fail("session", "invalid application state");
    return data;
}
struct Session {
    Path root;
    Json observation;
    std::unique_ptr<Lock> guard;
    explicit Session(const Project &project, const Options &opt) {
        if (!std::regex_match(opt.session, std::regex("[A-Za-z0-9_][A-Za-z0-9_-]{0,62}")))
            fail("session", "choose a short session name with letters, digits, '_' or '-'");
        auto alias = opt.selector.empty() ? project.current : opt.selector;
        auto target = opt.target.empty() ? host().id : opt.target;
        machine(target);
        auto scope = alias + "/" + target + "/" + opt.session;
        root = local(project.root, ".cx/sessions/" + scope, "session directory");
        if (root != project.root / ".cx/sessions" / scope)
            fail("session", "redirected session directory");
        fs::create_directories(root);
        fs::permissions(root, fs::perms::owner_all);
        guard = std::make_unique<Lock>(root / "lock");
    }
    void replace(LiveApp &current, const Path &binary, const Options &opt, WatchTree *watch) {
        Project project(fs::current_path());
        auto cfg = project.package(opt.selector.empty() ? project.current : opt.selector,
                                   opt.target.empty() ? host() : machine(opt.target), opt.cpp,
                                   opt.experiment, opt.features);
        if (!cfg.contains("session"))
            fail("session", "declare [session] with format and version in cx.toml");
        const auto &contract = cfg.at("session");
        auto name = "gen-" + nonce();
        auto folder = root / name;
        if (!fs::create_directory(folder))
            fail("session", "cannot allocate a state directory");
        Path previous;
        try {
            Json before;
            auto active = root / "active";
            if (fs::is_symlink(active))
                fail("session", "invalid session pointer");
            if (fs::is_regular_file(active)) {
                auto last = trim(read(active));
                if (!std::regex_match(last, std::regex("gen-[0-9a-f]{16,64}")))
                    fail("session", "invalid generation name");
                previous = root / last;
                if (fs::is_symlink(previous))
                    fail("session", "invalid generation directory");
                before = session_state(previous / "state.json");
                if (before.at("format") != contract.at("format"))
                    fail("session", "incompatible format. Choose a new session name.");
                write(folder / "input.json", before.dump() + "\n");
            }
            LiveApp candidate;
            candidate.start(binary, opt, folder);
            auto end = std::chrono::steady_clock::now() +
                       std::chrono::milliseconds(contract.value("readyTimeoutMs", 5000));
            auto ready = folder / "state.json";
            while (!fs::is_regular_file(ready) && !stopping) {
                candidate.poll();
                if (!candidate.running() && !fs::is_regular_file(ready))
                    fail("session", "candidate exited without publishing state");
                if (std::chrono::steady_clock::now() >= end)
                    fail("session", "timed out waiting for the new process to publish state");
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            if (stopping || (watch && watch->changed(0))) {
                retry_requested = 1;
                fail("session", "candidate is stale");
            }
            auto state = session_state(ready);
            auto mode = state.value("restore", "");
            if (state.at("format") != contract.at("format") ||
                state.at("version") != contract.at("version"))
                fail("session", "application state does not match the declared format and version");
            if (before.is_null()
                    ? mode != "fresh"
                    : (mode != "reset" && mode != "migrated" &&
                       (mode != "restored" || before.at("version") != state.at("version"))))
                fail("session", "invalid restore decision");
            candidate.poll();
            if (!candidate.running() && candidate.status() != 0)
                fail("session", "candidate failed during startup");
            write(active, name + "\n");
            current.adopt(candidate);
            observation = {{"name", opt.session},
                           {"restore", mode},
                           {"version", state.at("version")},
                           {"format", state.at("format")},
                           {"omitted", state.value("omitted", Json::array())}};
            std::cerr << " Session  " << opt.session << "  " << mode << "  version "
                 << state.at("version").dump() << "  omitted "
                 << state.value("omitted", Json::array()).dump() << "\n";
            if (!previous.empty()) {
                std::error_code ec;
                for (auto file : {"input.json", "state.json", "started"})
                    fs::remove(previous / file, ec);
                fs::remove(previous, ec);
            }
        } catch (...) {
            std::error_code ignored;
            fs::remove_all(folder, ignored);
            throw;
        }
    }
};
} // namespace
Json compiler_messages(const string &output) {
    Json rows = parse_messages(output);
    annotate_safety(rows);
    return rows;
}
int diagnose(const Options &opt) {
    if (opt.command == "ci")
        return ci_run(opt);
    bool gate = opt.command == "verify";
    Project p(fs::current_path());
    string source_input_id;
    auto observed = gate ? Json(nullptr) : diagnostic_inputs(p.root);
    auto selected = plans(p, opt);
    bool semantic = std::any_of(selected.begin(), selected.end(),
                                [&](const Plan &plan) { return semantic_safety(plan, opt); });
    Strings steps = gate ? Strings{"fmt", "check", "lint", "test"} : Strings{"check"};
    Json report = {
        {"schema", 1}, {"diagnosticSchema", "cx.diagnostics.v1"}, {"steps", Json::array()}};
    int status = 0;
    for (const auto &cmd : steps) {
        Options request = opt;
        request.strict = (cmd == "lint" && (gate || opt.strict)) || (gate && opt.strict);
        request.deny_warnings = gate || opt.strict || opt.deny_warnings;
        if (cmd == "lint")
            request.compiler.clear();
        if (cmd == "check")
            request.force = true;
        if (gate && cmd == "test" && !request.tsan && !semantic)
            request.asan = request.ubsan = true;
        auto args = forward(request, cmd);
        if (cmd == "fmt")
            args.push_back("--check");
        if (cmd == "check" && std::find(args.begin(), args.end(), "--json") == args.end())
            args.push_back("--json");
        auto r = run_process(this_exe(), args, fs::current_path());
        if (r.status)
            status = 1;
        Json messages;
        bool structured = false;
        if (cmd == "check") {
            auto detail = Json::parse(r.out, nullptr, false);
            if (detail.is_object())
                source_input_id = detail.value("sourceInputId", "");
            if (detail.is_object() && detail.contains("diagnostics") &&
                detail.at("diagnostics").is_array()) {
                messages = std::move(detail["diagnostics"]);
                structured = detail.value("diagnosticSchema", "") == "cx.diagnostics.v1";
                r.out.clear();
            }
        }
        if (!messages.is_array())
            messages = compiler_messages(r.err + "\n" + r.out);
        // Keep the command's original human-readable stderr field for
        // consumers of v1 while retaining its machine-readable diagnostics.
        auto saved = r.err;
        if (structured && !messages.empty())
            saved += render_diagnostics(messages);
        report["steps"].push_back({{"command", cmd},
                                   {"arguments", args},
                                   {"status", r.status},
                                   {"diagnostics", messages},
                                   {"stdout", r.out},
                                   {"stderr", saved}});
        if (!opt.json) {
            std::cerr << "[" << cmd << "] " << (r.status ? "failed" : "ok") << "\n" << r.err;
            if (structured && !messages.empty())
                print_diagnostics(messages);
            std::cout << r.out;
        }
    }
    report["status"] = status;
    if (!gate)
        derived_evidence(p.root, "latest/diagnostics", report, source_input_id,
                         std::move(observed));
    else
        save_snapshot(p.root, "latest/" + opt.command, report);
    if (gate && !status) {
        auto state = load_snapshot(p.root, "build");
        if (state.is_object())
            save_snapshot(p.root, "graph/last-green", state);
    }
    if (opt.json)
        std::cout << report.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
    return status;
}
int monitor(const Options &opt) {
    auto mode = opt.command == "dev" ? (opt.arg.empty() ? "run" : opt.arg) : opt.command;
    bool launch = mode == "run" || mode == "all";
    if (launch && opt.workspace)
        fail("dev", "select one application with -p");
    if ((opt.command == "run" || opt.command == "check") && !opt.arg.empty())
        fail("watch", "use a manifest project for --watch");
    if (!opt.session.empty() && !launch)
        fail("session", "--session requires a running application");
    Project project(fs::current_path());
    LiveApp app;
    std::unique_ptr<Session> session;
    if (!opt.session.empty())
        session = std::make_unique<Session>(project, opt);
    stopping = 0;
    toggle_hold = 0;
    retry_requested = 0;
    std::signal(SIGINT, signal_stop);
    std::signal(SIGTERM, signal_stop);
#ifdef _WIN32
    WindowsControls controls;
#else
    std::signal(SIGUSR1, signal_pause);
    std::signal(SIGUSR2, signal_retry);
#endif
    std::unique_ptr<WatchTree> watch;
    if (!opt.once) {
        watch = std::make_unique<WatchTree>(project.root);
        std::cerr << "Watching  " << u8(project.root) << "  (" << mode << ")\n"
#ifdef _WIN32
             << "Control   cx dev --control " << GetCurrentProcessId() << " pause|retry|stop\n";
#else
             << "Control   PID " << getpid() << "  SIGUSR1 pause/resume  SIGUSR2 retry\n";
#endif
    }
    bool dirty = true, paused = false;
    Json events;
    uint64_t revision = 0;
    auto emit = [&](Json data) {
        if (!opt.json)
            return;
        data["format"] = "cx-watch/1";
        data["schema"] = 1;
        data["command"] = opt.command;
        data["mode"] = mode;
        data["revision"] = revision;
        std::cout << json_text(data, true) << std::flush;
    };
    auto dispatch_step = [&](const Options &settings, const string &command) {
        auto args = forward(settings, command);
        if (opt.json && command != "scenario")
            args.emplace_back("--json");
        if (settings.channel_preview)
            args.insert(args.begin(), "+preview");
        auto result = run_process(this_exe(), args, fs::current_path());
        if (watch && watch->changed(0)) {
            dirty = true;
            std::cerr << "   Stale  " << command << "  sources changed during execution\n";
            return internal::ProcessResult{125, "", ""};
        }
        std::cerr << result.err;
        if (opt.json) {
            auto payload = Json::parse(result.out, nullptr, false);
            if (payload.is_discarded())
                fail("watch", "invalid JSON response from cx " + command);
            events.push_back(
                {{"command", command}, {"exitCode", result.status}, {"result", payload}});
            if (command == "build" && !result.status) {
                const auto &products = payload.at("outputs");
                if (products.size() != 1) {
                    auto selected = opt.selector.empty() ? project.current : opt.selector;
                    if (!products.contains(selected))
                        fail("watch", "select one application with -p");
                    result.out = products.at(selected);
                } else
                    result.out = products.begin().value();
            }
        } else if (command != "build")
            std::cout << result.out << std::flush;
        return result;
    };
    auto iterate = [&]() -> int {
        if (mode == "all" || mode == "check") {
            auto r = dispatch_step(opt, "check");
            if (r.status)
                return r.status;
        }
        if (mode == "scenario")
            return dispatch_step(opt, mode).status;
        for (auto &id : opt.replays) {
            auto settings = opt;
            settings.label = id;
            settings.selector.clear();
            settings.workspace = false;
            auto r = dispatch_step(settings, "scenario");
            if (r.status)
                return r.status;
        }
        if (mode == "all" || mode == "test") {
            auto settings = opt;
            if (mode == "all" && settings.selector.empty())
                settings.workspace = true;
            auto r = dispatch_step(settings, "test");
            if (r.status)
                return r.status;
        }
        if (!launch || stopping)
            return 0;
        auto built = dispatch_step(opt, "build");
        if (built.status || stopping)
            return built.status;
        auto binary = path(trim(built.out));
        if (!fs::is_regular_file(binary) || fs::is_symlink(binary) ||
            !inside(project.root / ".cx", binary))
            fail("watch", "no runnable application");
        auto settings = opt;
        // The watch launcher starts the built product directly. Reuse the native
        // application argument contract for configured API service entry points.
        Project current_project(fs::current_path());
        const auto alias=opt.selector.empty()?current_project.current:opt.selector;
        if(current_project.dirs.contains(alias)) {
            const auto manifest=current_project.dirs.at(alias)/"cx.toml";
            const auto declared=check_manifest(read_manifest(current_project.dirs.at(alias)),manifest,false);
            const auto compiler=opt.compiler.empty()?declared.value("toolchain",Json::object()).value("compiler",string{}):opt.compiler;
            const auto target=opt.target.empty()?(compiler=="msvc"?machine("windows-x64-msvc"):host()):machine(opt.target);
            const auto configuration=current_project.package(alias,target,opt.cpp,opt.experiment,opt.features);
            if(configuration.contains("native"))
                settings.passthrough=native_app_arguments(configuration.at("native"),settings.passthrough);
        }
        string digest;
        settings.target_root = target_bundle(opt.target, digest);
        if (session)
            session->replace(app, binary, settings, watch.get());
        else {
            std::cerr << " Restart  " << u8(binary) << "\n";
            app.start(binary, settings);
        }
        return opt.once ? app.wait() : 0;
    };
    while (!stopping) {
#ifdef _WIN32
        if (controls.stop())
            break;
        if (controls.pause())
            toggle_hold = 1;
        if (controls.retry())
            retry_requested = 1;
#endif
        bool running = app.running();
        app.poll();
        if (opt.json && running && !app.running())
            emit({{"event", "exit"},
                  {"exitCode", app.status()},
                  {"status", app.status() ? "failed" : "exited"}});
        if (toggle_hold) {
            toggle_hold = 0;
            paused = !paused;
            if (opt.json)
                emit({{"event", "control"}, {"status", paused ? "paused" : "resumed"}});
            std::cerr << (paused ? "  Paused  updates retained\n"
                            : " Resumed  processing pending edits\n");
        }
        if (retry_requested) {
            retry_requested = 0;
            dirty = true;
            paused = false;
        }
        if (dirty && !paused) {
            dirty = false;
            int status = 0;
            ++revision;
            if (opt.json)
                events = Json::array();
            auto begin = std::chrono::steady_clock::now();
            Json error;
            try {
                status = iterate();
            } catch (const std::exception &e) {
                if (opt.once && !opt.json)
                    throw;
                if (opt.json) {
                    auto err = dynamic_cast<const internal::Failure *>(&e);
                    error = {{"code", err ? err->code : "watch"}, {"message", e.what()}};
                }
                std::cerr << "cx[dev] " << e.what() << "\n";
                status = 1;
            }
            if (opt.json) {
                bool stale = status == 125 && dirty;
                Json item = {{"event", "iteration"},
                             {"exitCode", status},
                             {"ok", !status && !stale},
                             {"status", stale                 ? "stale"
                                        : status              ? "failed"
                                        : launch && !opt.once ? "started"
                                                              : "passed"},
                             {"elapsedMs", std::chrono::duration<double, std::milli>(
                                               std::chrono::steady_clock::now() - begin)
                                               .count()},
                             {"previousProcessRetained", status != 0 && app.running()},
                             {"steps", std::move(events)}};
                if (launch)
                    item["applicationOutput"] = "stderr";
                if (session && !status)
                    item["session"] = session->observation;
                if (!error.is_null())
                    item["error"] = std::move(error);
                emit(std::move(item));
            }
            if (opt.once)
                return status;
            if (status && !dirty && !stopping) {
                std::cerr << (app.running() ? "Keeping the previous process\n"
                                       : "Waiting for a correction\n");
                if (opt.pause_on_error) {
                    paused = true;
                    dirty = true;
#ifdef _WIN32
                    std::cerr << "  Paused  use cx dev --control " << GetCurrentProcessId()
                         << " retry\n";
#else
                    std::cerr << "  Paused  SIGUSR1 resumes and SIGUSR2 retries\n";
#endif
                }
            }
        }
        if (stopping)
            break;
        if (watch && watch->changed(dirty && !paused ? 0 : 200)) {
            dirty = true;
            while (!stopping && !toggle_hold && !retry_requested && watch->changed(70)) {
            }
        }
    }
    return 0;
}
} // namespace cx
