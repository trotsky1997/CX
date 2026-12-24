// SPDX-License-Identifier: Apache-2.0
#include "cxdbg.hpp"
#include "cxdbg_output.hpp"
#ifdef __linux__
#include "cxdbg_linux_image.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <set>
#include <charconv>
#include <fstream>
#include <limits>
#include <string_view>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__x86_64__) && !defined(__ILP32__)
#include <elf.h>
#include <sys/user.h>
#endif

extern char **environ;
namespace cx::debug {
namespace {
std::string error_text(std::string_view action, int value = errno) {
    return std::string(action) + ": " + std::strerror(value);
}
struct Pipe {
    int read = -1, write = -1;
    ~Pipe() { if (read >= 0) ::close(read); if (write >= 0) ::close(write); }
    bool open(std::string& error) {
        int descriptors[2];
        if (pipe2(descriptors, O_CLOEXEC) < 0) { error = error_text("pipe2"); return false; }
        read = descriptors[0]; write = descriptors[1]; return true;
    }
    void close_write() { if (write >= 0) ::close(write); write = -1; }
    int take_read() { const auto value = read; read = -1; return value; }
};

#if defined(__x86_64__) && !defined(__ILP32__)
std::filesystem::path process_file(pid_t pid, std::string_view name) {
    return std::filesystem::path("/proc") / std::to_string(pid) / name;
}

struct ProcessMapping {
    std::uint64_t begin = 0, end = 0;
    bool readable_writable = false, executable = false;

    bool writable_stack_at(std::uint64_t sp) const {
        return readable_writable && sp >= begin && sp < end;
    }
};

std::optional<ProcessMapping> process_mapping(const std::string& row) {
    const auto dash = row.find('-');
    const auto space = row.find(' ');
    if (dash == std::string::npos || space == std::string::npos || dash >= space ||
        row.size() - space <= 4) return std::nullopt;
    ProcessMapping result;
    const auto first = std::from_chars(row.data(), row.data() + dash, result.begin, 16);
    const auto last = std::from_chars(row.data() + dash + 1, row.data() + space, result.end, 16);
    if (first.ec != std::errc{} || first.ptr != row.data() + dash ||
        last.ec != std::errc{} || last.ptr != row.data() + space || result.begin >= result.end)
        return std::nullopt;
    result.readable_writable = row[space + 1] == 'r' && row[space + 2] == 'w';
    result.executable = row[space + 3] == 'x';
    return result;
}

std::uint64_t stack_window_end(std::uint64_t sp, std::uint64_t limit) {
    return sp + std::min<std::uint64_t>(1024u * 1024u, limit - sp);
}

std::optional<std::uint64_t> stack_slot_address(std::uint64_t bp, std::int64_t offset) {
    if (offset < 0) {
        const auto magnitude = static_cast<std::uint64_t>(-(offset + 1)) + 1;
        if (magnitude > bp) return std::nullopt;
        return bp - magnitude;
    }
    if (static_cast<std::uint64_t>(offset) > std::numeric_limits<std::uint64_t>::max() - bp)
        return std::nullopt;
    return bp + static_cast<std::uint64_t>(offset);
}

std::optional<std::uint64_t> read_stack_word(pid_t process, std::uint64_t address) {
    errno = 0;
    const auto word = ptrace(PTRACE_PEEKDATA, process,
        reinterpret_cast<void*>(static_cast<std::uintptr_t>(address)), nullptr);
    if (word == -1 && errno) return std::nullopt;
    return static_cast<std::uint64_t>(word);
}

std::optional<linux_image::Image> main_image(pid_t pid, const std::filesystem::path& program,
                                           std::string_view mappings) {
    if (program.empty()) return std::nullopt;
    const auto executable = process_file(pid, "exe");
    std::error_code error;
    if (std::filesystem::read_symlink(executable, error) != program || error) return std::nullopt;
    std::ifstream input(executable, std::ios::binary);
    Elf64_Ehdr header{};
    if (!input.read(reinterpret_cast<char*>(&header), sizeof(header)) ||
        std::memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 || header.e_ident[EI_DATA] != ELFDATA2LSB ||
        header.e_machine != EM_X86_64 || (header.e_type != ET_EXEC && header.e_type != ET_DYN) ||
        header.e_phentsize != sizeof(Elf64_Phdr) || header.e_phnum == 0 || header.e_phnum > 1024 ||
        header.e_phoff > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()))
        return std::nullopt;
    if (!input.seekg(static_cast<std::streamoff>(header.e_phoff))) return std::nullopt;
    std::vector<linux_image::Segment> segments;
    for (std::size_t i = 0; i < header.e_phnum; ++i) {
        Elf64_Phdr segment{};
        if (!input.read(reinterpret_cast<char*>(&segment), sizeof(segment))) return std::nullopt;
        if (segment.p_type == PT_LOAD)
            segments.push_back({segment.p_offset, segment.p_vaddr, segment.p_filesz,
                                segment.p_memsz, (segment.p_flags & PF_X) != 0});
    }
    const auto page_size = ::sysconf(_SC_PAGESIZE);
    if (page_size <= 0) return std::nullopt;
    return linux_image::resolve(mappings, program.native(), segments, static_cast<std::uint64_t>(page_size)).image;
}
#endif

class LocalEngine final : public Engine {
    pid_t pid_ = -1;
    State state_ = State::idle;
    int output_ = -1, errors_ = -1, resume_signal_ = 0;
    bool instruction_pending_ = false;
    std::string program_name_, module_name_;
    std::filesystem::path launch_image_path_;
    std::optional<ExceptionStop> exception_;
    OutputText output_text_, error_text_;
    std::vector<Event> queued_;

#if defined(__x86_64__) && !defined(__ILP32__)
    static constexpr std::uint8_t trap_instruction = 0xcc;
    struct Breakpoint {
        std::uint8_t original;
        bool armed;
        std::uint64_t image_offset;
    };
    std::map<std::uint64_t, Breakpoint> breakpoints_;
    std::optional<std::uint64_t> suspended_breakpoint_;
    bool continuing_past_breakpoint_ = false;

    std::optional<linux_image::Image> owned_image() const {
        if (pid_ <= 0 || launch_image_path_.empty()) return std::nullopt;
        std::ifstream input(process_file(pid_, "maps"));
        std::string row, mappings;
        for (unsigned count = 0; count < 16384 && std::getline(input, row); ++count) {
            if (row.ends_with(launch_image_path_.native())) {
                mappings += row;
                mappings += '\n';
            }
        }
        return main_image(pid_, launch_image_path_, mappings);
    }

    bool edit_instruction_byte(std::uint64_t address, std::uint8_t& previous,
                               std::optional<std::uint8_t> replacement, std::string& error) const {
        const auto offset = address % sizeof(unsigned long);
        const auto word_address = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address - offset));
        errno = 0;
        const auto value = ptrace(PTRACE_PEEKTEXT, pid_, word_address, nullptr);
        if (value == -1 && errno) { error = error_text("Read owned instruction byte"); return false; }
        const auto word = static_cast<unsigned long>(value);
        const auto shift = offset * 8;
        previous = static_cast<std::uint8_t>(word >> shift);
        if (!replacement || previous == *replacement) return true;
        const auto next = (word & ~(0xfful << shift)) | (static_cast<unsigned long>(*replacement) << shift);
        if (ptrace(PTRACE_POKETEXT, pid_, word_address, reinterpret_cast<void*>(next)) < 0) {
            error = error_text("Write owned instruction byte"); return false;
        }
        return true;
    }

    bool restore_after_step(bool trace_step, std::string& error) {
        if (!suspended_breakpoint_) return true;
        const auto address = *suspended_breakpoint_;
        if (!trace_step) {
            user_regs_struct registers{};
            if (ptrace(PTRACE_GETREGS, pid_, nullptr, &registers) < 0) {
                error = error_text("Read owned instruction pointer after interruption"); return false;
            }
            if (registers.rip == address) return true;
        }
        auto found = breakpoints_.find(address);
        if (found != breakpoints_.end()) {
            std::uint8_t ignored = 0;
            if (!edit_instruction_byte(address, ignored, trap_instruction, error)) return false;
            found->second.armed = true;
        }
        suspended_breakpoint_.reset();
        return true;
    }

    bool take_breakpoint(std::string& error) {
        if (breakpoints_.empty()) return false;
        user_regs_struct registers{};
        if (ptrace(PTRACE_GETREGS, pid_, nullptr, &registers) < 0) {
            error = error_text("Read owned breakpoint instruction pointer"); return false;
        }
        if (!registers.rip) return false;
        const auto address = static_cast<std::uint64_t>(registers.rip - 1);
        auto found = breakpoints_.find(address);
        if (found == breakpoints_.end() || !found->second.armed) return false;
        std::uint8_t ignored = 0;
        if (!edit_instruction_byte(address, ignored, found->second.original, error)) return false;
        registers.rip = address;
        if (ptrace(PTRACE_SETREGS, pid_, nullptr, &registers) < 0) {
            error = error_text("Restore owned breakpoint instruction pointer");
            std::string restore_error;
            if (!edit_instruction_byte(address, ignored, trap_instruction, restore_error)) {
                found->second.armed = false;
                error += ". " + restore_error;
            }
            return false;
        }
        found->second.armed = false;
        suspended_breakpoint_ = address;
        return true;
    }
#endif

    Event event(EventKind kind, std::string reason = {}, std::string message = {}, int code = 0) const {
        const auto id = pid_ > 0 ? static_cast<std::uint64_t>(pid_) : 0;
        return {kind, id, id, code, std::move(reason), std::move(message)};
    }
    Module main_module() const {
        Module result{program_name_, module_name_, program_name_};
#if defined(__x86_64__) && !defined(__ILP32__)
        if (const auto image = owned_image()) result.image_base = image->bias;
#endif
        return result;
    }
    Event module_event(EventKind kind) const {
        auto result = event(kind); result.module = main_module(); return result;
    }
    void drain(int& descriptor, OutputText& decoder, const char* category,
               std::vector<Event>& events, bool final = false) {
        if (descriptor < 0) return;
        unsigned reads = 0;
        for (; reads < (final ? 1024u : 8u); ++reads) {
            char bytes[4096];
            const auto count = ::read(descriptor, bytes, sizeof(bytes));
            if (count > 0) {
                auto text = decoder.append(std::string_view(bytes, static_cast<std::size_t>(count)));
                if (!text.empty()) events.push_back(event(EventKind::output, category, std::move(text)));
                continue;
            }
            if (count < 0 && errno == EINTR) { --reads; continue; }
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            if (count < 0) events.push_back(event(EventKind::output, "stderr", error_text("child output")));
            final = true; break;
        }
        if (final) {
            if (reads == 1024) events.push_back(event(EventKind::output, "stderr", "Additional child output omitted after exit.\n"));
            auto tail = decoder.append({}, true);
            if (!tail.empty()) events.push_back(event(EventKind::output, category, std::move(tail)));
            ::close(descriptor); descriptor = -1;
        }
    }
    void drain_output(std::vector<Event>& events, bool final = false) {
        drain(output_, output_text_, "stdout", events, final);
        drain(errors_, error_text_, "stderr", events, final);
    }
    void exited(int status, std::vector<Event>& events) {
        drain_output(events, true);
        events.push_back(module_event(EventKind::module_unloaded));
        const auto code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        events.push_back(event(EventKind::thread_exited, "exited"));
        events.push_back(event(EventKind::exited, WIFEXITED(status) ? "exited" : "signal", {}, code));
        pid_ = -1; state_ = State::exited; resume_signal_ = 0; exception_.reset();
#if defined(__x86_64__) && !defined(__ILP32__)
        breakpoints_.clear();
        suspended_breakpoint_.reset();
        continuing_past_breakpoint_ = false;
#endif
    }
    bool owned_thread(std::uint64_t thread, std::string& error) const {
        if (pid_ <= 0 || thread != static_cast<std::uint64_t>(pid_)) {
            error = "Operation requires this engine's owned main thread"; return false;
        }
        return true;
    }
public:
    ~LocalEngine() override {
        if (pid_ > 0) { std::string ignored; (void)terminate(ignored); }
        if (output_ >= 0) ::close(output_);
        if (errors_ >= 0) ::close(errors_);
    }
    bool launch(const LaunchOptions& options, std::string& error) override {
        if (state_ != State::idle) { error = "Engine may launch only one owned program"; return false; }
        const auto program = options.program.string();
        const auto directory = options.directory.string();
        if (program.empty() || program.find('\0') != std::string::npos || directory.find('\0') != std::string::npos ||
            program.starts_with("//") || directory.starts_with("//")) {
            error = "Program and working directory must be local paths without NUL"; return false;
        }
        std::vector<std::string> arguments{program};
        for (const auto& argument : options.arguments) {
            if (argument.find('\0') != std::string::npos) { error = "Program arguments cannot contain NUL"; return false; }
            arguments.push_back(argument);
        }
        std::vector<char*> argv;
        for (auto& argument : arguments) argv.push_back(argument.data());
        argv.push_back(nullptr);
        std::map<std::string, std::string> environment;
        for (char** item = environ; item && *item; ++item) {
            const std::string_view value(*item);
            const auto equal = value.find('=');
            if (equal != std::string_view::npos) environment.emplace(value.substr(0, equal), value.substr(equal + 1));
        }
        for (const auto& [name, value] : options.environment) {
            if (name.empty() || name.find('=') != std::string::npos ||
                name.find('\0') != std::string::npos || value.find('\0') != std::string::npos) {
                error = "Invalid program environment entry"; return false;
            }
            environment[name] = value;
        }
        std::vector<std::string> storage;
        for (const auto& [name, value] : environment) storage.push_back(name + "=" + value);
        std::vector<char*> envp;
        for (auto& value : storage) envp.push_back(value.data());
        envp.push_back(nullptr);
        Pipe setup, output, errors;
        if (!setup.open(error) || !output.open(error) || !errors.open(error)) return false;
        const int input = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (input < 0) { error = error_text("open child input"); return false; }
        const auto child = fork();
        if (child < 0) { error = error_text("fork"); ::close(input); return false; }
        if (child == 0) {
            ::close(setup.read); ::close(output.read); ::close(errors.read);
            auto failed = [&](int value) { (void)::write(setup.write, &value, sizeof(value)); _exit(127); };
            if (dup2(input, STDIN_FILENO) < 0 || dup2(output.write, STDOUT_FILENO) < 0 ||
                dup2(errors.write, STDERR_FILENO) < 0) failed(errno);
            if (input > STDERR_FILENO) ::close(input);
            if (output.write > STDERR_FILENO) ::close(output.write);
            if (errors.write > STDERR_FILENO) ::close(errors.write);
            // Terminal Ctrl+C belongs to the debugger command loop; that loop
            // requests a pause instead of also delivering SIGINT to the child.
            if (setpgid(0, 0) < 0) failed(errno);
            if (!directory.empty() && chdir(directory.c_str()) < 0) failed(errno);
            if (ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) < 0) failed(errno);
            execve(program.c_str(), argv.data(), envp.data());
            failed(errno);
        }
        ::close(input);
        setup.close_write(); output.close_write(); errors.close_write();
        pid_ = child;
        int status = 0; pid_t received;
        do { received = waitpid(child, &status, 0); } while (received < 0 && errno == EINTR);
        if (received != child) {
            error = error_text("waitpid during launch");
            kill(child, SIGKILL); while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
            pid_ = -1; return false;
        }
        int child_error = 0;
        const auto reported = ::read(setup.read, &child_error, sizeof(child_error));
        if (reported == sizeof(child_error) || !WIFSTOPPED(status)) {
            error = reported == sizeof(child_error) ? error_text("Child setup or exec failed", child_error)
                                                    : "Child did not reach its initial owned trace stop";
            if (WIFSTOPPED(status)) { kill(child, SIGKILL); while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {} }
            pid_ = -1; return false;
        }
        if (ptrace(PTRACE_SETOPTIONS, child, nullptr, reinterpret_cast<void*>(static_cast<std::uintptr_t>(PTRACE_O_EXITKILL | PTRACE_O_TRACEEXEC))) < 0) {
            error = error_text("PTRACE_SETOPTIONS");
            kill(child, SIGKILL); while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
            pid_ = -1; return false;
        }
        for (const auto descriptor : {output.read, errors.read}) {
            const auto flags = fcntl(descriptor, F_GETFL, 0);
            if (flags < 0 || fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) < 0) {
                error = error_text("nonblocking child output");
                kill(child, SIGKILL); while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
                pid_ = -1; return false;
            }
        }
        output_ = output.take_read(); errors_ = errors.take_read();
        program_name_ = program; module_name_ = options.program.filename().string();
#if defined(__x86_64__) && !defined(__ILP32__)
        std::error_code link_error;
        launch_image_path_ = std::filesystem::read_symlink(process_file(pid_, "exe"), link_error);
#endif
        state_ = State::stopped;
        queued_.push_back(event(EventKind::process, "launch", program));
        queued_.push_back(module_event(EventKind::module_loaded));
        queued_.push_back(event(EventKind::thread_started, "started", "main"));
        if (options.stop_on_entry) queued_.push_back(event(EventKind::stopped, "entry", "Initial exec stop; source entry has not been resolved"));
        else {
            if (!resume(static_cast<std::uint64_t>(child), error)) { std::string ignored; terminate(ignored); return false; }
            queued_.push_back(event(EventKind::continued, "continued"));
        }
        return true;
    }
    bool resume(std::uint64_t thread, std::string& error) override {
        if (!owned_thread(thread, error)) return false;
        if (state_ != State::stopped) { error = "Continue requires a stopped owned thread"; return false; }
        bool step_past_breakpoint = false;
#if defined(__x86_64__) && !defined(__ILP32__)
        step_past_breakpoint = suspended_breakpoint_.has_value();
#endif
        const auto request = step_past_breakpoint ? PTRACE_SINGLESTEP : PTRACE_CONT;
        if (ptrace(request, pid_, nullptr, reinterpret_cast<void*>(static_cast<std::intptr_t>(resume_signal_))) < 0) {
            error = error_text(step_past_breakpoint ? "PTRACE_SINGLESTEP" : "PTRACE_CONT"); return false;
        }
#if defined(__x86_64__) && !defined(__ILP32__)
        continuing_past_breakpoint_ = step_past_breakpoint;
#endif
        resume_signal_ = 0; instruction_pending_ = false; exception_.reset(); state_ = State::running; return true;
    }
    bool pause(std::string& error) override {
        if (pid_ <= 0 || state_ != State::running) { error = "Pause requires a running owned child"; return false; }
        if (kill(pid_, SIGSTOP) < 0) { error = error_text("SIGSTOP"); return false; }
        return true;
    }
    bool step(std::uint64_t thread, std::string& error) override {
        if (!owned_thread(thread, error)) return false;
        if (state_ != State::stopped) { error = "Instruction step requires a stopped owned thread"; return false; }
        if (ptrace(PTRACE_SINGLESTEP, pid_, nullptr, reinterpret_cast<void*>(static_cast<std::intptr_t>(resume_signal_))) < 0) { error = error_text("PTRACE_SINGLESTEP"); return false; }
        resume_signal_ = 0; instruction_pending_ = true; exception_.reset(); state_ = State::running; return true;
    }
    bool terminate(std::string& error) override {
        if (pid_ <= 0) { error = "No owned child to terminate"; return false; }
        if (kill(pid_, SIGKILL) < 0 && errno != ESRCH) { error = error_text("kill"); return false; }
        int status = 0; pid_t received;
        do {
            do { received = waitpid(pid_, &status, 0); } while (received < 0 && errno == EINTR);
        } while (received == pid_ && !WIFEXITED(status) && !WIFSIGNALED(status));
        if (received < 0) { error = error_text("waitpid after terminate"); return false; }
        exited(status, queued_);
        return true;
    }
    std::vector<Event> poll(std::chrono::milliseconds wait, std::string& error) override {
        auto events = std::move(queued_); queued_.clear();
        if (pid_ <= 0) return events;
        drain_output(events);
        const auto end = std::chrono::steady_clock::now() + std::max(wait, std::chrono::milliseconds::zero());
        for (;;) {
            int status = 0;
            const auto received = waitpid(pid_, &status, WNOHANG | WCONTINUED);
            if (received < 0 && errno == EINTR) continue;
            if (received < 0) { error = error_text("waitpid polling"); return events; }
            if (received == pid_) {
                if (WIFEXITED(status) || WIFSIGNALED(status)) { exited(status, events); return events; }
                if (WIFSTOPPED(status)) {
                    const auto signal = WSTOPSIG(status);
                    resume_signal_ = signal == SIGTRAP || signal == SIGSTOP ? 0 : signal;
                    state_ = State::stopped;
                    bool instruction = signal == SIGTRAP && instruction_pending_;
#if defined(__x86_64__) && !defined(__ILP32__)
                    const auto trace_event = static_cast<unsigned>(status) >> 16;
                    siginfo_t information{};
                    const bool has_trap = signal == SIGTRAP && !trace_event &&
                        ptrace(PTRACE_GETSIGINFO, pid_, nullptr, &information) == 0;
                    const bool trace_step = has_trap && information.si_code == TRAP_TRACE;
                    const bool software_trap = has_trap &&
                        (information.si_code == TRAP_BRKPT || information.si_code == SI_KERNEL);
                    instruction = trace_step && instruction_pending_;
                    const bool continue_after_step = std::exchange(continuing_past_breakpoint_, false) && trace_step;
                    if (trace_event == PTRACE_EVENT_EXEC) {
                        breakpoints_.clear();
                        suspended_breakpoint_.reset();
                    } else if (restore_after_step(trace_step, error)) {
                        if (software_trap && take_breakpoint(error)) {
                            instruction_pending_ = false;
                            exception_.reset();
                            auto stopped = event(EventKind::stopped, "breakpoint", "Owned main image instruction breakpoint");
                            stopped.breakpoint_offset = breakpoints_.at(*suspended_breakpoint_).image_offset;
                            events.push_back(std::move(stopped));
                            return events;
                        }
                        if (continue_after_step) {
                            if (ptrace(PTRACE_CONT, pid_, nullptr, nullptr) == 0) {
                                exception_.reset();
                                state_ = State::running;
                                continue;
                            }
                            error = error_text("PTRACE_CONT after owned breakpoint step");
                        }
                    }
#endif
                    if (!instruction && signal != SIGSTOP)
                        exception_ = ExceptionStop{static_cast<std::uint64_t>(pid_), "signal:" + std::to_string(signal),
                            std::string("Owned trace thread signal-delivery stop: ") + strsignal(signal), "always", "posix-signal", static_cast<std::uint64_t>(signal), std::nullopt};
                    else exception_.reset();
                    events.push_back(event(EventKind::stopped, instruction ? "step" : signal == SIGSTOP ? "pause" : "exception",
                        instruction ? "Instruction trace stop" : strsignal(signal), signal));
                    instruction_pending_ = false;
                    return events;
                }
            }
            if (!events.empty() || std::chrono::steady_clock::now() >= end) return events;
            usleep(1000);
            drain_output(events);
        }
    }
    State state() const noexcept override { return state_; }
    std::vector<Thread> threads() const override {
        return pid_ > 0 ? std::vector<Thread>{{static_cast<std::uint64_t>(pid_), "main (owned trace thread)"}} : std::vector<Thread>{};
    }
    std::uint64_t process_id() const noexcept override { return pid_ > 0 ? static_cast<std::uint64_t>(pid_) : 0; }
    bool supports_step() const noexcept override { return true; }
#if defined(__x86_64__) && !defined(__ILP32__)
    bool supports_instruction_breakpoints() const noexcept override { return true; }
    bool set_main_image_breakpoints(const std::vector<std::uint64_t>& offsets, std::string& error) override {
        if (state_ != State::stopped || pid_ <= 0) {
            error = "Instruction breakpoints require the stopped owned main image"; return false;
        }
        if (offsets.size() > 64) { error = "At most 64 owned instruction breakpoints are supported"; return false; }
        if (offsets.empty() && breakpoints_.empty()) return true;
        const auto image = owned_image();
        if (!image) { error = "The owned executable ELF image has no active address mapping"; return false; }
        std::map<std::uint64_t, std::uint64_t> addresses;
        for (const auto offset : offsets) {
            std::uint64_t address = 0;
            if (!linux_image::detail::add(offset, image->bias, address) ||
                std::none_of(image->executable_ranges.begin(), image->executable_ranges.end(),
                    [&](const auto& range) { return address >= range.begin && address < range.end; })) {
                error = "Instruction breakpoint is outside the owned executable ELF image"; return false;
            }
            addresses.emplace(address, offset);
        }
        struct Change { std::uint64_t address; std::uint8_t replacement; };
        std::vector<Change> changes;
        std::map<std::uint64_t, Breakpoint> next;
        for (const auto& [address, breakpoint] : breakpoints_) {
            if (addresses.contains(address)) next.emplace(address, breakpoint);
            else if (breakpoint.armed) changes.push_back({address, breakpoint.original});
        }
        for (const auto& [address, offset] : addresses) {
            if (next.contains(address)) continue;
            std::uint8_t original = 0;
            if (!edit_instruction_byte(address, original, std::nullopt, error)) return false;
            if (original == trap_instruction) { error = "An existing trap instruction cannot be replaced"; return false; }
            next.emplace(address, Breakpoint{original, true, offset});
            changes.push_back({address, trap_instruction});
        }
        std::vector<Change> applied;
        for (const auto& change : changes) {
            std::uint8_t previous = 0;
            if (!edit_instruction_byte(change.address, previous, change.replacement, error)) {
                for (auto rollback = applied.rbegin(); rollback != applied.rend(); ++rollback) {
                    std::string rollback_error;
                    if (!edit_instruction_byte(rollback->address, previous, rollback->replacement, rollback_error)) {
                        error += ". " + rollback_error;
                        std::string ignored;
                        (void)terminate(ignored);
                        break;
                    }
                }
                return false;
            }
            applied.push_back({change.address, previous});
        }
        breakpoints_ = std::move(next);
        if (suspended_breakpoint_ && !breakpoints_.contains(*suspended_breakpoint_)) suspended_breakpoint_.reset();
        return true;
    }
#endif
    bool supports_modules() const noexcept override { return true; }
    std::vector<Module> modules() const override {
        if (pid_ <= 0 || state_ == State::idle || state_ == State::exited || program_name_.empty()) return {};
        return {main_module()};
    }
    bool supports_exception_info() const noexcept override { return true; }
    std::optional<ExceptionStop> exception_info(std::uint64_t thread) const override {
        if (pid_ <= 0 || state_ != State::stopped || thread != static_cast<std::uint64_t>(pid_) || !exception_ || exception_->thread != thread) return std::nullopt;
        return exception_;
    }
    bool supports_stack() const noexcept override {
#if defined(__x86_64__) && !defined(__ILP32__)
        return true;
#else
        return false;
#endif
    }
    bool supports_stack_scalars() const noexcept override { return supports_stack(); }
    std::vector<std::optional<std::uint64_t>> read_stack_scalars(
        std::uint64_t thread, const StackFrame& frame, std::span<const StackScalarSlot> slots) override {
#if defined(__x86_64__) && !defined(__ILP32__)
        std::string error;
        if (!owned_thread(thread, error) || state_ != State::stopped || frame.return_address ||
            !frame.module_offset || frame.address_kind != "elf-link-time-virtual-address" ||
            slots.size() > 128) return {};

        user_regs_struct registers{};
        if (ptrace(PTRACE_GETREGS, pid_, nullptr, &registers) < 0 || registers.cs != 0x33 ||
            registers.rbp != frame.bp || registers.rsp != frame.sp ||
            registers.rip != frame.pc || frame.bp < frame.sp || (frame.bp & 7)) return {};

        std::ifstream mappings(process_file(pid_, "maps"));
        std::optional<ProcessMapping> stack;
        std::string row;
        for (unsigned count = 0; count < 16384 && std::getline(mappings, row); ++count) {
            const auto mapping = process_mapping(row);
            if (mapping && mapping->writable_stack_at(frame.sp)) {
                stack = mapping;
                break;
            }
        }
        if (!stack) return {};
        const auto low = frame.sp - std::min<std::uint64_t>(frame.sp - stack->begin, 128);
        const auto high = stack_window_end(frame.sp, stack->end);
        if (frame.bp >= high) return {};

        std::vector<std::optional<std::uint64_t>> values;
        values.reserve(slots.size());
        for (const auto& slot : slots) {
            const auto address = stack_slot_address(frame.bp, slot.frame_offset);
            const unsigned width = slot.width;
            if (!address || *address < low || *address >= high || width > high - *address ||
                (width != 1 && width != 2 && width != 4 && width != 8)) {
                values.emplace_back();
                continue;
            }
            const auto aligned = *address & ~std::uint64_t{7};
            const auto low_word = read_stack_word(pid_, aligned);
            if (!low_word) {
                values.emplace_back();
                continue;
            }
            const auto shift = static_cast<unsigned>(*address - aligned) * 8;
            auto value = *low_word >> shift;
            if (shift + width * 8 > 64) {
                const auto high_word = read_stack_word(pid_, aligned + 8);
                if (!high_word) {
                    values.emplace_back();
                    continue;
                }
                value |= *high_word << (64 - shift);
            }
            if (width < 8) value &= (std::uint64_t{1} << (width * 8)) - 1;
            values.emplace_back(value);
        }
        return values;
#else
        return {};
#endif
    }

    StackTrace stack_trace(std::uint64_t thread, std::size_t limit) override {
        StackTrace result;
        std::string error;
        if (!owned_thread(thread,error)) { result.reason=std::move(error); return result; }
        if (state_ != State::stopped) { result.reason="Stack frames require the stopped owned trace thread"; return result; }
        if (!limit || limit>256) { result.reason="Frame limit must be between 1 and 256"; return result; }
#if defined(__x86_64__) && !defined(__ILP32__)
        user_regs_struct registers{};
        if (ptrace(PTRACE_GETREGS,pid_,nullptr,&registers)<0) { result.reason=error_text("PTRACE_GETREGS for owned child"); return result; }
        // A 32-bit child has a different register/stack ABI, even under an x64
        // debugger. The native x64 code selector is required for this subset.
        if (registers.cs != 0x33) { result.reason="This stack reader supports the native Linux x64 child ABI only"; return result; }
        result.available=true;
        std::uint64_t low=0,high=0;
        std::vector<std::pair<std::uint64_t,std::uint64_t>> executable;
        std::ifstream mappings("/proc/"+std::to_string(pid_)+"/maps");
        std::string row, main_mappings;
        unsigned mapping_count=0;
        while (mapping_count++<16384 && std::getline(mappings,row)) {
            if (!launch_image_path_.empty() && row.ends_with(launch_image_path_.native())) {
                main_mappings += row;
                main_mappings += '\n';
            }
            const auto mapping = process_mapping(row);
            if (!mapping) continue;
            if (mapping->executable) executable.emplace_back(mapping->begin, mapping->end);
            if (mapping->writable_stack_at(registers.rsp)) {
                low = registers.rsp;
                high = stack_window_end(low, mapping->end);
            }
        }
        const auto image = main_image(pid_, launch_image_path_, main_mappings);
        const auto frame = [&](std::uint64_t pc, std::uint64_t sp, std::uint64_t bp, bool is_return) {
            StackFrame value{pc, sp, bp, is_return, {}, {}, {}};
            const auto code_address = is_return && pc > 0 ? pc - 1 : pc;
            if (image && std::any_of(image->executable_ranges.begin(), image->executable_ranges.end(),
                    [&](const auto& range) { return code_address >= range.begin && code_address < range.end; })) {
                value.module = program_name_;
                value.address_kind = "elf-link-time-virtual-address";
                value.module_offset = code_address - image->bias;
            }
            return value;
        };
        result.frames.push_back(frame(registers.rip, registers.rsp, registers.rbp, false));
        if(!high) { result.reason="Register frame captured; owned stack mapping is unavailable"; return result; }
        auto bp=static_cast<std::uint64_t>(registers.rbp);
        while(result.frames.size()<limit) {
            if(!bp) { result.reason="Frame-pointer chain ended; omitted or optimized frames are not reconstructed"; return result; }
            if((bp&7u) || bp<low || bp>high || high-bp<16) { result.reason="Frame pointer is outside the observed bounded stack window"; return result; }
            std::uint64_t words[2]{};
            for(unsigned index=0;index<2;++index) {
                const auto word = read_stack_word(pid_, bp + index * 8);
                if (!word) { result.reason=error_text("Read owned frame-pointer link"); return result; }
                words[index] = *word;
            }
            if(!words[1]) { result.reason="Frame-pointer return address is zero; unwind is partial"; return result; }
            if(std::none_of(executable.begin(),executable.end(),[&](const auto& range) { return words[1]>=range.first && words[1]<range.second; })) {
                result.reason="Saved return address is outside the observed executable mappings"; return result;
            }
            result.frames.push_back(frame(words[1],bp+16,words[0],true));
            if(words[0] && words[0]<=bp) { result.reason="Frame-pointer chain does not progress toward the stack base"; return result; }
            low=bp+16; bp=words[0];
        }
        result.reason="Frame limit reached; frame-pointer unwind is partial";
#else
        result.reason="Native stack frames currently require Linux x64";
#endif
        return result;
    }
};
}
std::unique_ptr<Engine> make_local_engine() { return std::make_unique<LocalEngine>(); }
}
#elif !defined(_WIN32)
namespace cx::debug {
namespace {
class UnsupportedEngine final : public Engine {
public:
    bool launch(const LaunchOptions&, std::string& error) override { error = "CXDBG launch is available on Linux and Windows"; return false; }
    bool resume(std::uint64_t, std::string& error) override { error = "Unsupported platform"; return false; }
    bool pause(std::string& error) override { error = "Unsupported platform"; return false; }
    bool step(std::uint64_t, std::string& error) override { error = "Unsupported platform"; return false; }
    bool terminate(std::string& error) override { error = "Unsupported platform"; return false; }
    std::vector<Event> poll(std::chrono::milliseconds, std::string&) override { return {}; }
    State state() const noexcept override { return State::idle; }
    std::vector<Thread> threads() const override { return {}; }
    std::uint64_t process_id() const noexcept override { return 0; }
    bool supports_step() const noexcept override { return false; }
};
}
std::unique_ptr<Engine> make_local_engine() { return std::make_unique<UnsupportedEngine>(); }
}
#endif

