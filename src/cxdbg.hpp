#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cx::debug {

enum class State { idle, running, stopped, exited };
enum class EventKind { process, stopped, continued, thread_started, thread_exited, output, exited, module_loaded, module_unloaded };

struct Module {
    std::string id, name, path;
    std::optional<std::uint64_t> image_base = std::nullopt;
    bool main_image = true;
};
struct ExceptionStop {
    std::uint64_t thread = 0;
    std::string id, description, break_mode, kind;
    std::optional<std::uint64_t> code;
    std::optional<bool> first_chance;
};

struct LaunchOptions {
    std::filesystem::path program;
    std::filesystem::path directory;
    std::vector<std::string> arguments;
    std::vector<std::pair<std::string, std::string>> environment;
    bool stop_on_entry = true;
};

struct Event {
    EventKind kind = EventKind::output;
    std::uint64_t process = 0;
    std::uint64_t thread = 0;
    int exit_code = 0;
    std::string reason;
    std::string message;
    std::optional<Module> module = std::nullopt;
    // Present for an owned software breakpoint, in the main image's address space.
    std::optional<std::uint64_t> breakpoint_offset = std::nullopt;
};

struct Thread {
    std::uint64_t id = 0;
    std::string name;
};

struct StackFrame {
    std::uint64_t pc = 0, sp = 0, bp = 0;
    bool return_address = false;
    // Present only when this engine has actual OS mapping evidence for the
    // explicitly launched main image. Raw PC is always retained separately.
    std::string module, address_kind;
    std::optional<std::uint64_t> module_offset;
};
struct StackScalarSlot {
    std::int64_t frame_offset = 0;
    std::uint8_t width = 0;
};
struct StackTrace {
    std::vector<StackFrame> frames;
    bool available = false, partial = true;
    std::string method = "frame-pointer", reason;
};

// This session owns the debuggee it launches. All operations apply to that
// child and are called on one session thread. Attach is a separate capability.
class Engine {
public:
    virtual ~Engine() = default;
    virtual bool launch(const LaunchOptions&, std::string& error) = 0;
    virtual bool resume(std::uint64_t thread, std::string& error) = 0;
    virtual bool pause(std::string& error) = 0;
    virtual bool step(std::uint64_t thread, std::string& error) = 0;
    virtual bool terminate(std::string& error) = 0;
    virtual std::vector<Event> poll(std::chrono::milliseconds wait, std::string& error) = 0;
    virtual State state() const noexcept = 0;
    virtual std::vector<Thread> threads() const = 0;
    virtual std::uint64_t process_id() const noexcept = 0;
    // Instruction step-in only; this does not promise source stepping/step-over.
    virtual bool supports_step() const noexcept = 0;
    // Instruction breakpoints use link-time ELF addresses or PE RVAs in the owned main image.
    // Module::image_base converts a link-time address to a runtime address.
    virtual bool supports_instruction_breakpoints() const noexcept { return false; }
    virtual bool set_main_image_breakpoints(const std::vector<std::uint64_t>&, std::string& error) {
        error = "Main image instruction breakpoints are unavailable on this backend";
        return false;
    }
    // True only when stops/continues apply to every thread in this owned child.
    virtual bool all_threads_controlled() const noexcept { return false; }
    virtual bool supports_modules() const noexcept { return false; }
    // First native subset: only the main image of this explicitly launched child.
    // No arbitrary PID/module probe or remote symbol lookup is accepted.
    virtual std::vector<Module> modules() const { return {}; }
    virtual bool supports_exception_info() const noexcept { return false; }
    virtual std::optional<ExceptionStop> exception_info(std::uint64_t) const { return std::nullopt; }
    virtual bool supports_stack() const noexcept { return false; }
    // Only a thread returned by this stopped owned session is accepted. No PID
    // or arbitrary memory address is an input; the bounded private unwind reads
    // only frame links inside that thread's observed stack window.
    virtual StackTrace stack_trace(std::uint64_t, std::size_t = 64) {
        StackTrace trace; trace.reason = "Native stack frames are unavailable on this backend"; return trace;
    }
    // Read only scalar locations derived from local debug material for the
    // current frame of the owned stopped child. No process id or memory API.
    virtual bool supports_stack_scalars() const noexcept { return false; }
    virtual std::vector<std::optional<std::uint64_t>> read_stack_scalars(
        std::uint64_t, const StackFrame&, std::span<const StackScalarSlot>) { return {}; }
};

std::unique_ptr<Engine> make_local_engine();

} // namespace cx::debug
