// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_terminal.hpp"
#include <iostream>
#include "logging_config.hpp"
#include <algorithm>
#include <array>
#include <csignal>
#include <sstream>
#include <charconv>

namespace cx::debug {
namespace {
volatile std::sig_atomic_t interrupt_requested = 0;
void interrupted(int signal) { interrupt_requested = 1; std::signal(signal, interrupted); }
struct InterruptScope {
    using Handler = void (*)(int);
    Handler previous = std::signal(SIGINT, interrupted);
    ~InterruptScope() { if (previous != SIG_ERR) std::signal(SIGINT, previous); }
};
void write_breakpoint_address(std::ostream& output, std::uint64_t address) {
    const auto flags = output.flags();
    output << "0x" << std::hex << address;
    output.flags(flags);
}
void commands(std::ostream& output, const Engine& engine) {
    output << "Commands: continue (c), pause (p), threads (t), modules, exception, quit (q), help (h)";
    if (engine.supports_step()) output << ", stepi (si)";
    if (engine.supports_stack()) output << ", bt [MAX_FRAMES]";
    if (engine.supports_instruction_breakpoints()) output << ", break ADDRESS, delete ADDRESS, breakpoints";
    output << "\nThe session controls its launched program.\n";
    if (engine.supports_stack())
        output << "bt captures stopped x64 registers and a bounded partial frame-pointer chain.\n";
    if (engine.supports_instruction_breakpoints())
        output << "break and delete use ELF link-time addresses or PE relative virtual addresses.\n";
}
bool local_path(const Path& file) {
    const auto value = u8(file);
    return !value.starts_with("//") && !value.starts_with("\\\\") && value.find('\0') == string::npos;
}
}

int debug_terminal(Engine& engine, const LaunchOptions& options, DebugInput& input,
                   std::ostream& program_output, std::ostream& debugger_output) {
    string error;
    if (!engine.launch(options, error)) {
        logging_config::tool_event(logging::Level::error,"cxdbg.session","launch failed");
        debugger_output << "cxdbg: " << error << '\n'; return 1;
    }
    logging_config::tool_event(logging::Level::info,"cxdbg.session","owned local session started");
    commands(debugger_output, engine);
    bool entry_seen = false, prompted = false, input_closed = false, user_quit = false;
    std::uint64_t stopped_thread = 0;
    std::vector<std::uint64_t> breakpoints;
    string control;
    std::array<char, 4096> bytes;
    for (;;) {
        error.clear();
        const auto events = engine.poll(std::chrono::milliseconds(input_closed ? 20 : 0), error);
        if (!error.empty()) { debugger_output << "cxdbg: " << error << '\n'; return 1; }
        for (const auto& event : events) {
            switch (event.kind) {
            case EventKind::output:
                (event.reason == "stdout" ? program_output : debugger_output) << event.message;
                break;
            case EventKind::process:
                debugger_output << "[process " << event.process << "] " << event.message << '\n'; break;
            case EventKind::thread_started:
                debugger_output << "[thread " << event.thread << " started]\n"; break;
            case EventKind::thread_exited:
                debugger_output << "[thread " << event.thread << " exited]\n"; break;
            case EventKind::continued:
                prompted = false; debugger_output << "[continued thread " << event.thread << "]\n"; break;
            case EventKind::stopped:
                logging_config::tool_event(logging::Level::debug,"cxdbg.session","debuggee stopped");
                entry_seen = true; prompted = false; stopped_thread = event.thread;
                debugger_output << "[stopped: " << event.reason << ", thread " << event.thread << "] " << event.message << '\n';
                break;
            case EventKind::module_loaded:
            case EventKind::module_unloaded:
                if (event.module) debugger_output << "[module " << (event.kind == EventKind::module_loaded ? "loaded" : "unloaded") << "] " << event.module->path << '\n';
                break;
            case EventKind::exited:
                {
                    const std::array fields{logging::Field{"exitCode",static_cast<std::int64_t>(event.exit_code)}};
                    logging_config::tool_event(logging::Level::info,"cxdbg.session","debuggee exited",fields);
                }
                debugger_output << "[exited " << event.exit_code << "]\n";
                program_output.flush(); debugger_output.flush();
                return user_quit ? 0 : event.exit_code;
            }
        }
        program_output.flush(); debugger_output.flush();
        if (engine.state() == State::exited) { debugger_output << "cxdbg: owned program exited without an exit event\n"; return 1; }
        if (interrupt_requested) {
            interrupt_requested = 0;
            if (engine.state() == State::running && !engine.pause(error)) debugger_output << "cxdbg: " << error << '\n';
        }
        if (engine.state() == State::stopped && !prompted && !input_closed) {
            debugger_output << "cxdbg> " << std::flush; prompted = true;
        }
        if (!input_closed) {
            std::size_t count = 0;
            const auto received = input.read(bytes.data(), bytes.size(), count, std::chrono::milliseconds(20), error);
            if (received == InputState::failed) { debugger_output << "cxdbg input: " << error << '\n'; return 1; }
            if (received == InputState::closed) input_closed = true;
            if (received == InputState::data) {
                if (count > bytes.size() || control.size() + count > 8192) { debugger_output << "cxdbg: control command exceeds its input bound\n"; return 1; }
                control.append(bytes.data(), count);
            }
        } else {
            // With no command input, a running explicitly continued program may
            // finish normally. A stopped child cannot be left owned indefinitely.
            if (engine.state() == State::stopped && control.empty()) {
                debugger_output << "[control input closed; terminating owned program]\n";
                if (!engine.terminate(error)) { debugger_output << "cxdbg: " << error << '\n'; return 1; }
                user_quit = true; continue;
            }
        }
        if (!entry_seen) continue;
        for (;;) {
            const auto newline = control.find('\n');
            if (newline == string::npos && !(input_closed && !control.empty())) break;
            auto line = control.substr(0, newline);
            if (newline == string::npos) control.clear(); else control.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream parsed(line);
            string command; parsed >> command;
            if (command.empty()) continue;
            if (command == "help" || command == "h") { commands(debugger_output, engine); continue; }
            if (command == "threads" || command == "t") {
                for (const auto& thread : engine.threads()) debugger_output << thread.id << "  " << thread.name << '\n';
                continue;
            }
            if (command == "modules") {
                if (!engine.supports_modules()) { debugger_output << "cxdbg: module enumeration is unavailable on this backend\n"; continue; }
                for (const auto& module : engine.modules()) {
                    debugger_output << module.name << "  " << module.path;
                    if (module.image_base) {
                        const auto flags = debugger_output.flags(); debugger_output << "  image-base=0x" << std::hex << *module.image_base; debugger_output.flags(flags);
                    } else debugger_output << "  [runtime image base unavailable]";
                    debugger_output << '\n';
                }
                continue;
            }
            if (command == "exception") {
                if (!engine.supports_exception_info()) { debugger_output << "cxdbg: native exception information is unavailable on this backend\n"; continue; }
                const auto stopped = engine.exception_info(stopped_thread);
                if (!stopped) debugger_output << "cxdbg: no native exception is recorded for this owned stop\n";
                else debugger_output << stopped->id << "  " << stopped->break_mode << "  " << stopped->description << '\n';
                continue;
            }
            if (command == "breakpoints") {
                if (breakpoints.empty()) debugger_output << "No active instruction breakpoints\n";
                for (const auto address : breakpoints) {
                    write_breakpoint_address(debugger_output, address);
                    debugger_output << '\n';
                }
                continue;
            }
            if (command == "break" || command == "delete") {
                if (!engine.supports_instruction_breakpoints() || engine.state() != State::stopped) {
                    debugger_output << "cxdbg: instruction breakpoints require a supported stopped owned image\n";
                    continue;
                }
                string operand, extra;
                if (!(parsed >> operand) || parsed >> extra) {
                    debugger_output << "cxdbg: " << command << " takes one image address\n";
                    continue;
                }
                std::string_view input_address = operand;
                const bool hex = input_address.starts_with("0x") || input_address.starts_with("0X");
                if (hex) input_address.remove_prefix(2);
                std::uint64_t address = 0;
                const auto end = input_address.data() + input_address.size();
                const auto number = std::from_chars(input_address.data(), end, address, hex ? 16 : 10);
                if (number.ec != std::errc{} || number.ptr != end) {
                    debugger_output << "cxdbg: enter a decimal address or a hexadecimal address beginning with 0x\n";
                    continue;
                }
                auto next = breakpoints;
                if (command == "break") {
                    if (std::find(next.begin(), next.end(), address) == next.end()) next.push_back(address);
                } else if (std::erase(next, address) == 0) {
                    debugger_output << "cxdbg: select an installed breakpoint address\n";
                    continue;
                }
                error.clear();
                if (!engine.set_main_image_breakpoints(next, error)) {
                    debugger_output << "cxdbg: " << error << '\n';
                    continue;
                }
                breakpoints = std::move(next);
                debugger_output << (command == "break" ? "Breakpoint set at " : "Breakpoint removed at ");
                write_breakpoint_address(debugger_output, address);
                debugger_output << '\n';
                continue;
            }
            if (command == "bt" || command == "backtrace") {
                std::size_t limit=64;
                string value,extra;
                if(parsed>>value) {
                    const auto number=std::from_chars(value.data(),value.data()+value.size(),limit);
                    if(number.ec!=std::errc{} || number.ptr!=value.data()+value.size() || !limit || limit>256 || (parsed>>extra)) {
                        debugger_output << "cxdbg: bt accepts one frame limit from 1 to 256\n"; continue;
                    }
                }
                const auto trace=engine.stack_trace(stopped_thread,limit);
                if(!trace.available) { debugger_output << "cxdbg: " << trace.reason << '\n'; continue; }
                const auto flags=debugger_output.flags();
                for(std::size_t index=0;index<trace.frames.size();++index) {
                    const auto& frame=trace.frames[index];
                    debugger_output << std::dec << '#' << index << (frame.return_address ? " return" : " current") << std::hex
                        << " pc=0x" << frame.pc << " sp=0x" << frame.sp << " bp=0x" << frame.bp;
                    if(frame.module_offset) debugger_output << " " << frame.address_kind << "=0x" << *frame.module_offset;
                    debugger_output << '\n';
                }
                debugger_output.flags(flags);
                debugger_output << (trace.partial ? "[partial: " : "[stack: ") << trace.reason << "]\n";
                continue;
            }
            error.clear(); bool ok = false;
            if (command == "quit" || command == "q" || command == "exit") {
                ok = engine.terminate(error); if (ok) user_quit = true;
            } else if (command == "pause" || command == "p") {
                ok = engine.pause(error);
            } else if (command == "continue" || command == "c" || command == "stepi" || command == "si") {
                const auto threads = engine.threads();
                auto selected = stopped_thread;
                if (!selected && !threads.empty()) selected = threads.front().id;
                if (command == "stepi" || command == "si") {
                    if (!engine.supports_step()) error = "instruction stepping is unavailable";
                    else ok = engine.step(selected, error);
                } else ok = engine.resume(selected, error);
                if (ok) prompted = false;
            } else error = "unknown command; use help";
            if (!ok) debugger_output << "cxdbg: " << error << '\n';
        }
    }
}

int cxdbg_cli(const Path& program, const Strings& arguments, const Path& cwd) {
    LaunchOptions options; options.program = program; options.directory = cwd;
    options.arguments = arguments; options.stop_on_entry = true;
    return cxdbg_cli(options);
}
int cxdbg_cli(const LaunchOptions& requested) {
    const auto directory = fs::absolute(requested.directory.empty() ? fs::current_path() : requested.directory).lexically_normal();
    const auto executable = fs::absolute(requested.program).lexically_normal();
    std::error_code error;
    if (!local_path(directory) || !local_path(executable) || !fs::is_directory(directory, error) ||
        !fs::is_regular_file(executable, error) || error) {
        std::cerr << "cxdbg: choose an existing local executable and working directory\n"; return 1;
    }
    auto options = requested;
    options.program = executable; options.directory = directory;
    interrupt_requested = 0; InterruptScope interrupts;
    auto engine = make_local_engine();
    auto input = stdio_debug_input();
    return debug_terminal(*engine, options, *input, std::cout, std::cerr);
}
}
