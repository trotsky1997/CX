// SPDX-License-Identifier: Apache-2.0
#include "cxdbg.hpp"
#include "cxdbg_output.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef exception_info
#undef exception_info
#endif
#include <algorithm>
#include <cwctype>
#include <map>
#include <limits>
#include <stdexcept>

namespace cx::debug {
namespace {
std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const auto size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (!size) throw std::runtime_error("invalid UTF-8 debugger argument");
    std::wstring value(size, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), value.data(), size);
    return value;
}
std::wstring quote(const std::wstring& text) {
    std::wstring value = L"\"";
    unsigned slashes = 0;
    for (const auto c : text) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') { value.append(slashes * 2 + 1, L'\\'); value += c; }
        else { value.append(slashes, L'\\'); value += c; }
        slashes = 0;
    }
    value.append(slashes * 2, L'\\'); value += L'"'; return value;
}
std::wstring fold(std::wstring text) {
    for (auto& c : text) c = static_cast<wchar_t>(towupper(c));
    return text;
}
std::string win_error(DWORD value = GetLastError()) { return "Win32 error " + std::to_string(value); }
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    HANDLE take() { const auto handle = value; value = nullptr; return handle; }
};
bool capture_pipe(Handle& read, Handle& write, std::string& error) {
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, TRUE};
    if (!CreatePipe(&read.value, &write.value, &attributes, 0) ||
        !SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0)) {
        error = win_error(); return false;
    }
    return true;
}
class LocalEngine final : public Engine {
    HANDLE process_ = nullptr, output_ = nullptr, errors_ = nullptr;
    DWORD pid_ = 0;
    std::uint64_t image_base_ = 0;
    State state_ = State::idle;
    bool pending_ = false, initial_break_ = true, stop_on_entry_ = true, pause_requested_ = false;
    DWORD pending_status_ = DBG_CONTINUE;
    DEBUG_EVENT pending_event_{};
    std::map<DWORD, HANDLE> threads_;
    OutputText output_text_, error_text_;
    std::string program_name_;
    std::string module_name_;
    std::optional<ExceptionStop> exception_;
    DWORD stepping_thread_ = 0;
    bool stepping_had_trap_ = false;
    bool native_x64_ = false;
    struct CodeBreakpoint { unsigned char original; bool armed; };
    std::map<std::uint64_t, CodeBreakpoint> image_breakpoints_;
    std::optional<std::uint64_t> displaced_breakpoint_;
    std::vector<HANDLE> step_threads_;
    bool continue_after_displaced_ = false;

    Event event(EventKind kind, DWORD thread = 0, std::string reason = {}, std::string message = {}, int code = 0) const {
        return {kind, pid_, thread, code, std::move(reason), std::move(message)};
    }
    Module main_module() const {
        Module result{program_name_, module_name_, program_name_};
        if (image_base_) result.image_base = image_base_;
        return result;
    }
    Event module_event(EventKind kind) const {
        auto result = event(kind); result.module = main_module(); return result;
    }
    void close_file_handle(const DEBUG_EVENT& event) {
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && event.u.CreateProcessInfo.hFile) CloseHandle(event.u.CreateProcessInfo.hFile);
        if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && event.u.LoadDll.hFile) CloseHandle(event.u.LoadDll.hFile);
    }
    bool remember_thread(DWORD id, HANDLE source, std::string& error) {
        HANDLE owned = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &owned, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            error = win_error(); return false;
        }
        const auto previous = threads_.find(id);
        if (previous != threads_.end()) CloseHandle(previous->second);
        threads_[id] = owned; return true;
    }
    void drain(HANDLE& handle, OutputText& decoder, const char* category, std::vector<Event>& events, bool final = false) {
        if (!handle) return;
        unsigned reads = 0;
        for (; reads < (final ? 1024u : 8u); ++reads) {
            DWORD available = 0;
            if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr)) {
                if (GetLastError() != ERROR_BROKEN_PIPE) events.push_back(event(EventKind::output, 0, "stderr", "Child output: " + win_error() + "\n"));
                final = true; break;
            }
            if (!available) break;
            char bytes[4096]; DWORD received = 0;
            if (!ReadFile(handle, bytes, std::min<DWORD>(available, sizeof(bytes)), &received, nullptr)) {
                final = true; break;
            }
            if (!received) { final = true; break; }
            auto text = decoder.append(std::string_view(bytes, received));
            if (!text.empty()) events.push_back(event(EventKind::output, 0, category, std::move(text)));
        }
        if (final) {
            if (reads == 1024) events.push_back(event(EventKind::output, 0, "stderr", "Additional child output omitted after exit.\n"));
            auto tail = decoder.append({}, true);
            if (!tail.empty()) events.push_back(event(EventKind::output, 0, category, std::move(tail)));
            CloseHandle(handle); handle = nullptr;
        }
    }
    void drain_output(std::vector<Event>& events, bool final = false) {
        drain(output_, output_text_, "stdout", events, final);
        drain(errors_, error_text_, "stderr", events, final);
    }
    bool continue_pending(std::string& error) {
        if (!pending_) return true;
        if (!ContinueDebugEvent(pending_event_.dwProcessId, pending_event_.dwThreadId, pending_status_)) {
            error = win_error(); return false;
        }
        pending_ = false; exception_.reset(); return true;
    }
    bool clear_step(std::string& error) {
#if defined(_M_X64) || defined(__x86_64__)
        if (stepping_thread_) {
            const auto handle = threads_.find(stepping_thread_);
            if (handle != threads_.end() && !stepping_had_trap_) {
                CONTEXT context{};
                context.ContextFlags = CONTEXT_CONTROL;
                if (!GetThreadContext(handle->second, &context)) { error = win_error(); return false; }
                context.EFlags &= ~DWORD(0x100);
                if (!SetThreadContext(handle->second, &context)) { error = win_error(); return false; }
            }
        }
#endif
        stepping_thread_ = 0;
        stepping_had_trap_ = false;
        return true;
    }
    bool replace_code_byte(std::uint64_t address, unsigned char byte, std::string& error) {
        const auto location = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address));
        DWORD protection = 0;
        if (!VirtualProtectEx(process_, location, 1, PAGE_EXECUTE_READWRITE, &protection)) {
            error = win_error(); return false;
        }
        SIZE_T written = 0;
        bool ok = WriteProcessMemory(process_, location, &byte, 1, &written) && written == 1;
        if (ok) ok = FlushInstructionCache(process_, location, 1) != FALSE;
        if (!ok) error = win_error();
        DWORD ignored = 0;
        if (!VirtualProtectEx(process_, location, 1, protection, &ignored)) {
            if (ok) error = win_error();
            ok = false;
        }
        return ok;
    }
    void release_step_threads() {
        for (const auto handle : step_threads_) (void)ResumeThread(handle);
        step_threads_.clear();
    }
    bool hold_step_threads(DWORD active, std::string& error) {
        for (const auto& [id, handle] : threads_) {
            if (id == active) continue;
            if (SuspendThread(handle) == DWORD(-1)) {
                error = win_error();
                release_step_threads();
                return false;
            }
            step_threads_.push_back(handle);
        }
        return true;
    }
    bool finish_displaced(std::string& error) {
        bool ok = true;
        if (displaced_breakpoint_) {
            const auto breakpoint = image_breakpoints_.find(*displaced_breakpoint_);
            if (breakpoint != image_breakpoints_.end()) {
                ok = replace_code_byte(breakpoint->first, 0xcc, error);
                breakpoint->second.armed = ok;
            }
            displaced_breakpoint_.reset();
        }
        release_step_threads();
        return ok;
    }
    bool stop_at_breakpoint(DWORD thread, std::uint64_t address, std::string& error) {
#if defined(_M_X64) || defined(__x86_64__)
        const auto breakpoint = image_breakpoints_.find(address);
        const auto handle = threads_.find(thread);
        if (breakpoint == image_breakpoints_.end() || !breakpoint->second.armed || handle == threads_.end())
            return false;
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL;
        if (!GetThreadContext(handle->second, &context)) { error = win_error(); return false; }
        if (context.Rip != address && context.Rip != address + 1) {
            error = "Owned breakpoint instruction pointer does not identify its code byte"; return false;
        }
        if (!replace_code_byte(address, breakpoint->second.original, error)) return false;
        context.Rip = address;
        if (!SetThreadContext(handle->second, &context)) {
            error = win_error();
            std::string ignored;
            (void)replace_code_byte(address, 0xcc, ignored);
            return false;
        }
        breakpoint->second.armed = false;
        displaced_breakpoint_ = address;
        return true;
#else
        (void)thread; (void)address; (void)error;
        return false;
#endif
    }
    void close_all() {
        release_step_threads();
        for (const auto& [id, handle] : threads_) { (void)id; CloseHandle(handle); }
        threads_.clear();
        if (output_) CloseHandle(output_);
        if (errors_) CloseHandle(errors_);
        if (process_) CloseHandle(process_);
        output_ = errors_ = process_ = nullptr;
        image_base_ = 0;
        stepping_thread_ = 0;
    }
public:
    ~LocalEngine() override {
        if (process_ && state_ != State::exited) {
            (void)TerminateProcess(process_, 1);
            std::string ignored; (void)continue_pending(ignored);
            DEBUG_EVENT event{};
            for (unsigned count = 0; count < 256 && WaitForDebugEvent(&event, 10); ++count) {
                if (event.dwProcessId != pid_) break;
                close_file_handle(event);
                (void)ContinueDebugEvent(event.dwProcessId, event.dwThreadId, DBG_CONTINUE);
                if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) break;
            }
        }
        close_all();
    }
    bool launch(const LaunchOptions& options, std::string& error) override {
        if (state_ != State::idle) { error = "Engine may launch only one owned program"; return false; }
        const auto program_utf8 = options.program.generic_u8string();
        program_name_.assign(reinterpret_cast<const char*>(program_utf8.data()), program_utf8.size());
        const auto module_utf8 = options.program.filename().u8string();
        module_name_.assign(reinterpret_cast<const char*>(module_utf8.data()), module_utf8.size());
        if (program_name_.empty() || program_name_.find('\0') != std::string::npos ||
            options.program.native().starts_with(L"\\\\") || options.directory.native().starts_with(L"\\\\")) {
            error = "Program and directory must be local paths"; return false;
        }
        try {
            std::wstring command = quote(options.program.native());
            for (const auto& argument : options.arguments) {
                if (argument.find('\0') != std::string::npos) { error = "Program arguments cannot contain NUL"; return false; }
                command += L' '; command += quote(widen(argument));
            }
            std::map<std::wstring, std::wstring> environment;
            const auto original = GetEnvironmentStringsW();
            if (!original) { error = win_error(); return false; }
            for (const wchar_t* item = original; *item; item += wcslen(item) + 1) {
                const auto equal = wcschr(item + (*item == L'=' ? 1 : 0), L'=');
                if (equal) environment[fold(std::wstring(item, equal))] = equal + 1;
            }
            FreeEnvironmentStringsW(original);
            for (const auto& [name, value] : options.environment) {
                if (name.empty() || name.find('=') != std::string::npos || name.find('\0') != std::string::npos || value.find('\0') != std::string::npos) {
                    error = "Invalid program environment entry"; return false;
                }
                environment[fold(widen(name))] = widen(value);
            }
            std::vector<wchar_t> block;
            for (const auto& [name, value] : environment) {
                const auto line = name + L"=" + value;
                block.insert(block.end(), line.begin(), line.end()); block.push_back(0);
            }
            block.push_back(0);
            if (block.size() == 1) block.push_back(0);
            Handle output_read, output_write, error_read, error_write, input;
            if (!capture_pipe(output_read, output_write, error) || !capture_pipe(error_read, error_write, error)) return false;
            SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, TRUE};
            input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (input.value == INVALID_HANDLE_VALUE) { error = win_error(); return false; }
            SIZE_T attribute_size = 0;
            (void)InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
            std::vector<unsigned char> attribute_storage(attribute_size);
            auto attribute_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.data());
            if (!InitializeProcThreadAttributeList(attribute_list, 1, 0, &attribute_size)) { error = win_error(); return false; }
            struct AttributeRelease { LPPROC_THREAD_ATTRIBUTE_LIST value; ~AttributeRelease() { DeleteProcThreadAttributeList(value); } } release{attribute_list};
            HANDLE inherited[]{output_write.value, error_write.value, input.value};
            if (!UpdateProcThreadAttribute(attribute_list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr)) {
                error = win_error(); return false;
            }
            STARTUPINFOEXW startup{}; startup.StartupInfo.cb = sizeof(startup);
            startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            startup.StartupInfo.hStdOutput = output_write.value;
            startup.StartupInfo.hStdError = error_write.value;
            startup.StartupInfo.hStdInput = input.value;
            startup.lpAttributeList = attribute_list;
            PROCESS_INFORMATION process{};
            const auto directory = options.directory.native();
            const DWORD flags = DEBUG_ONLY_THIS_PROCESS | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW;
            if (!CreateProcessW(options.program.c_str(), command.data(), nullptr, nullptr, TRUE, flags, block.data(),
                directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &process)) { error = win_error(); return false; }
            process_ = process.hProcess; pid_ = process.dwProcessId;
#if defined(_M_X64) || defined(__x86_64__)
            BOOL wow64 = FALSE;
            native_x64_ = IsWow64Process(process_, &wow64) && !wow64;
#endif
            CloseHandle(process.hThread);
            output_ = output_read.take(); errors_ = error_read.take();
            stop_on_entry_ = options.stop_on_entry;
            state_ = State::running;
            return true;
        } catch (const std::exception& exception) { error = exception.what(); return false; }
    }
    bool resume(std::uint64_t thread, std::string& error) override {
        if (state_ != State::stopped || !pending_) { error = "Process is not stopped"; return false; }
        if (!threads_.contains(static_cast<DWORD>(thread)) || thread > MAXDWORD) { error = "Thread does not belong to this owned session"; return false; }
        if (stepping_thread_ && !clear_step(error)) return false;
        if (displaced_breakpoint_) {
            if (!step(thread, error)) return false;
            continue_after_displaced_ = true;
            return true;
        }
        if (!continue_pending(error)) return false;
        state_ = State::running; return true;
    }
    bool pause(std::string& error) override {
        if (state_ != State::running || !process_) { error = "Process is not running"; return false; }
        if (!DebugBreakProcess(process_)) { error = win_error(); return false; }
        pause_requested_ = true; return true;
    }
    bool step(std::uint64_t thread, std::string& error) override {
#if defined(_M_X64) || defined(__x86_64__)
        if (!native_x64_ || state_ != State::stopped || !pending_ ||
            pending_status_ != DBG_CONTINUE || stepping_thread_) {
            error = "Instruction stepping requires a continuable stop in the owned Windows x64 child";
            return false;
        }
        if (thread > MAXDWORD || thread != pending_event_.dwThreadId ||
            !threads_.contains(static_cast<DWORD>(thread))) {
            error = "Instruction stepping requires the thread of the owned stop";
            return false;
        }
        const auto id = static_cast<DWORD>(thread);
        const auto handle = threads_.at(id);
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL;
        if (!GetThreadContext(handle, &context)) { error = win_error(); return false; }
        const auto original_flags = context.EFlags;
        context.EFlags |= DWORD(0x100);
        if (displaced_breakpoint_ && !hold_step_threads(id, error)) return false;
        if (!SetThreadContext(handle, &context)) { error = win_error(); release_step_threads(); return false; }
        stepping_thread_ = id;
        stepping_had_trap_ = (original_flags & DWORD(0x100)) != 0;
        if (!continue_pending(error)) {
            context.EFlags = original_flags;
            (void)SetThreadContext(handle, &context);
            release_step_threads();
            stepping_thread_ = 0;
            stepping_had_trap_ = false;
            return false;
        }
        state_ = State::running;
        return true;
#else
        (void)thread;
        error = "Instruction stepping requires native Windows x64";
        return false;
#endif
    }
    bool terminate(std::string& error) override {
        if (!process_ || state_ == State::exited) { error = "No active owned process"; return false; }
        if (!TerminateProcess(process_, 1)) { error = win_error(); return false; }
        if (!continue_pending(error)) return false;
        state_ = State::running; return true;
    }
    std::vector<Event> poll(std::chrono::milliseconds wait, std::string& error) override {
        std::vector<Event> events;
        if (!process_ || state_ == State::exited) return events;
        drain_output(events);
        if (pending_) return events;
        const auto timeout = static_cast<DWORD>(std::clamp<long long>(wait.count(), 0, 100));
        DEBUG_EVENT item{};
        for (unsigned count = 0; count < 32; ++count) {
            if (!WaitForDebugEvent(&item, count || !events.empty() ? 0 : timeout)) {
                const auto code = GetLastError();
                if (code != ERROR_SEM_TIMEOUT) error = win_error(code);
                break;
            }
            if (item.dwProcessId != pid_) { error = "Debug event belongs to another session"; break; }
            DWORD status = DBG_CONTINUE;
            bool stopped = false;
            switch (item.dwDebugEventCode) {
            case CREATE_PROCESS_DEBUG_EVENT:
                image_base_ = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(item.u.CreateProcessInfo.lpBaseOfImage));
                if (!remember_thread(item.dwThreadId, item.u.CreateProcessInfo.hThread, error)) break;
                events.push_back(event(EventKind::process, item.dwThreadId, "launch", program_name_));
                events.push_back(module_event(EventKind::module_loaded));
                events.push_back(event(EventKind::thread_started, item.dwThreadId, "started", "main"));
                close_file_handle(item); break;
            case CREATE_THREAD_DEBUG_EVENT:
                if (remember_thread(item.dwThreadId, item.u.CreateThread.hThread, error))
                    events.push_back(event(EventKind::thread_started, item.dwThreadId, "started"));
                break;
            case EXIT_THREAD_DEBUG_EVENT: {
                if (stepping_thread_ == item.dwThreadId) {
                    stepping_thread_ = 0; stepping_had_trap_ = false; continue_after_displaced_ = false;
                    (void)finish_displaced(error);
                }
                events.push_back(event(EventKind::thread_exited, item.dwThreadId, "exited"));
                const auto found = threads_.find(item.dwThreadId);
                if (found != threads_.end()) { CloseHandle(found->second); threads_.erase(found); }
                break;
            }
            case EXCEPTION_DEBUG_EVENT: {
                const auto code = item.u.Exception.ExceptionRecord.ExceptionCode;
                const auto address = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(item.u.Exception.ExceptionRecord.ExceptionAddress));
                if (code == EXCEPTION_BREAKPOINT && image_breakpoints_.contains(address) &&
                    image_breakpoints_.at(address).armed) {
                    if (stepping_thread_) {
                        continue_after_displaced_ = false;
                        (void)clear_step(error);
                        (void)finish_displaced(error);
                    }
                    const bool hit = stop_at_breakpoint(item.dwThreadId, address, error);
                    stopped = true;
                    initial_break_ = false;
                    exception_.reset();
                    pause_requested_ = false;
                    auto breakpoint = event(EventKind::stopped, item.dwThreadId, hit ? "breakpoint" : "exception",
                        hit ? "Owned main image instruction breakpoint" : "Could not restore the owned breakpoint instruction");
                    if (hit) breakpoint.breakpoint_offset = address - image_base_;
                    events.push_back(std::move(breakpoint));
                } else if (code == EXCEPTION_SINGLE_STEP && stepping_thread_ == item.dwThreadId) {
                    const bool run = continue_after_displaced_;
                    continue_after_displaced_ = false;
                    const bool cleared = clear_step(error);
                    const bool restored = finish_displaced(error);
                    stopped = !run || !cleared || !restored;
                    exception_.reset();
                    pause_requested_ = false;
                    if (stopped) events.push_back(event(EventKind::stopped, item.dwThreadId, "step", "Owned child instruction step completed"));
                } else if (code == EXCEPTION_BREAKPOINT) {
                    const bool entry = initial_break_;
                    initial_break_ = false;
                    stopped = !entry || stop_on_entry_;
                    if (stopped) {
                        const auto reason = pause_requested_ ? "pause" : entry ? "entry" : "exception";
                        if (std::string_view(reason) == "exception")
                            exception_ = ExceptionStop{item.dwThreadId, "windows:" + std::to_string(code),
                                "Owned process breakpoint exception", "always", "windows-exception", code, item.u.Exception.dwFirstChance != 0};
                        else exception_.reset();
                        events.push_back(event(EventKind::stopped, item.dwThreadId, reason,
                            entry ? "Initial debugger breakpoint; source entry has not been resolved" : "Owned process breakpoint exception"));
                        pause_requested_ = false;
                    }
                } else {
                    status = DBG_EXCEPTION_NOT_HANDLED;
                    if (!item.u.Exception.dwFirstChance || stepping_thread_ == item.dwThreadId) {
                        stopped = true;
                        exception_ = ExceptionStop{item.dwThreadId, "windows:" + std::to_string(code),
                            "Windows exception code " + std::to_string(code), item.u.Exception.dwFirstChance ? "always" : "unhandled",
                            "windows-exception", code, item.u.Exception.dwFirstChance != 0};
                        events.push_back(event(EventKind::stopped, item.dwThreadId, "exception", "Exception code " + std::to_string(code)));
                    }
                }
                break;
            }
            case EXIT_PROCESS_DEBUG_EVENT:
                stepping_thread_ = 0; stepping_had_trap_ = false;
                release_step_threads();
                drain_output(events, true);
                events.push_back(module_event(EventKind::module_unloaded));
                exception_.reset();
                for (const auto& [id, handle] : threads_) { (void)handle; events.push_back(event(EventKind::thread_exited, id, "exited")); }
                events.push_back(event(EventKind::exited, item.dwThreadId, "exited", {}, static_cast<int>(item.u.ExitProcess.dwExitCode)));
                state_ = State::exited; break;
            case LOAD_DLL_DEBUG_EVENT:
                close_file_handle(item); break;
            default:
                // Module/debug-string payloads are not read from process memory.
                break;
            }
            if (stopped) {
                if (stepping_thread_) {
                    continue_after_displaced_ = false;
                    const bool cleared = clear_step(error);
                    const bool restored = finish_displaced(error);
                    if (!cleared || !restored) events.push_back(event(EventKind::output, item.dwThreadId, "stderr", "Failed to recover owned instruction step state"));
                }
                pending_ = true; pending_event_ = item; pending_status_ = status;
                state_ = State::stopped; break;
            }
            if (!ContinueDebugEvent(item.dwProcessId, item.dwThreadId, status)) { error = win_error(); break; }
            if (state_ == State::exited) break;
        }
        return events;
    }
    State state() const noexcept override { return state_; }
    std::vector<Thread> threads() const override {
        std::vector<Thread> threads;
        if (state_ != State::exited) for (const auto& [id, handle] : threads_) { (void)handle; threads.push_back({id, "owned thread"}); }
        return threads;
    }
    std::uint64_t process_id() const noexcept override { return process_ && state_ != State::exited ? pid_ : 0; }
    bool supports_step() const noexcept override {
#if defined(_M_X64) || defined(__x86_64__)
        return state_ == State::idle || native_x64_;
#else
        return false;
#endif
    }
    bool supports_instruction_breakpoints() const noexcept override {
#if defined(_M_X64) || defined(__x86_64__)
        return state_ == State::idle || native_x64_;
#else
        return false;
#endif
    }
    bool set_main_image_breakpoints(const std::vector<std::uint64_t>& offsets, std::string& error) override {
        if (!supports_instruction_breakpoints() || !process_ || state_ != State::stopped ||
            !pending_ || !image_base_) {
            error = "Instruction breakpoints require a stopped owned Windows x64 main image";
            return false;
        }
        if (offsets.size() > 64) { error = "At most 64 owned instruction breakpoints can be installed"; return false; }
        std::map<std::uint64_t, CodeBreakpoint> selected;
        for (const auto offset : offsets) {
            if (offset > (std::numeric_limits<std::uint32_t>::max)() ||
                offset > (std::numeric_limits<std::uint64_t>::max)() - image_base_) {
                error = "Breakpoint RVA is outside the owned main image";
                return false;
            }
            const auto address = image_base_ + offset;
            if (const auto current = image_breakpoints_.find(address); current != image_breakpoints_.end()) {
                selected.emplace(address, current->second);
                continue;
            }
            MEMORY_BASIC_INFORMATION region{};
            const auto location = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(address));
            if (VirtualQueryEx(process_, location, &region, sizeof(region)) != sizeof(region) ||
                region.State != MEM_COMMIT || region.Type != MEM_IMAGE ||
                reinterpret_cast<std::uintptr_t>(region.AllocationBase) != image_base_ ||
                (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
                ((region.Protect & 0xff) != PAGE_EXECUTE && (region.Protect & 0xff) != PAGE_EXECUTE_READ &&
                 (region.Protect & 0xff) != PAGE_EXECUTE_READWRITE && (region.Protect & 0xff) != PAGE_EXECUTE_WRITECOPY)) {
                error = "Breakpoint RVA does not address executable code in this owned main image";
                return false;
            }
            unsigned char original = 0;
            SIZE_T read = 0;
            if (!ReadProcessMemory(process_, location, &original, 1, &read) || read != 1) {
                error = win_error(); return false;
            }
            if (original == 0xcc) { error = "The selected code byte is already an instruction trap"; return false; }
            selected.emplace(address, CodeBreakpoint{original, true});
        }
        struct Change { std::uint64_t address; unsigned char before, after; };
        std::vector<Change> changes;
        for (const auto& [address, previous] : image_breakpoints_)
            if (!selected.contains(address) && previous.armed) changes.push_back({address, 0xcc, previous.original});
        for (const auto& [address, next] : selected)
            if (!image_breakpoints_.contains(address)) changes.push_back({address, next.original, 0xcc});
        for (std::size_t i = 0; i < changes.size(); ++i) {
            if (replace_code_byte(changes[i].address, changes[i].after, error)) continue;
            for (std::size_t rollback = i + 1; rollback != 0;) {
                const auto& previous = changes[--rollback];
                std::string rollback_error;
                if (!replace_code_byte(previous.address, previous.before, rollback_error))
                    error += " (owned breakpoint rollback failed: " + rollback_error + ")";
            }
            return false;
        }
        image_breakpoints_ = std::move(selected);
        if (displaced_breakpoint_ && !image_breakpoints_.contains(*displaced_breakpoint_))
            displaced_breakpoint_.reset();
        return true;
    }
    bool all_threads_controlled() const noexcept override { return true; }
    bool supports_modules() const noexcept override { return true; }
    std::vector<Module> modules() const override {
        if (!process_ || state_ == State::idle || state_ == State::exited || program_name_.empty()) return {};
        return {main_module()};
    }
    bool supports_exception_info() const noexcept override { return true; }
    std::optional<ExceptionStop> exception_info(std::uint64_t thread) const override {
        if (!process_ || state_ != State::stopped || !pending_ || !exception_ || exception_->thread != thread || thread > MAXDWORD || !threads_.contains(static_cast<DWORD>(thread))) return std::nullopt;
        return exception_;
    }
    bool supports_stack() const noexcept override {
#if defined(_M_X64) || defined(__x86_64__)
        return true;
#else
        return false;
#endif
    }
    StackTrace stack_trace(std::uint64_t thread, std::size_t limit) override {
        StackTrace result;
        if(!process_ || state_!=State::stopped || !pending_) { result.reason="Stack frames require this stopped owned process"; return result; }
        if(thread>MAXDWORD || !threads_.contains(static_cast<DWORD>(thread))) { result.reason="Thread does not belong to this owned session"; return result; }
        if(!limit || limit>256) { result.reason="Frame limit must be between 1 and 256"; return result; }
#if defined(_M_X64) || defined(__x86_64__)
        BOOL wow64=FALSE;
        if(!IsWow64Process(process_,&wow64)) { result.reason="Cannot determine owned child ABI: "+win_error(); return result; }
        if(wow64) { result.reason="This stack reader supports the native Windows x64 child ABI only"; return result; }
        CONTEXT context{}; context.ContextFlags=CONTEXT_CONTROL|CONTEXT_INTEGER;
        if(!GetThreadContext(threads_.at(static_cast<DWORD>(thread)),&context)) { result.reason="Cannot read stopped owned thread context: "+win_error(); return result; }
        auto frame=[&](std::uint64_t pc,std::uint64_t sp,std::uint64_t bp,bool returned) {
            StackFrame value{pc,sp,bp,returned,{},{},{}};
            MEMORY_BASIC_INFORMATION image{};
            if(image_base_ && pc>=image_base_ && pc-image_base_<=std::numeric_limits<std::uint32_t>::max() &&
                VirtualQueryEx(process_,reinterpret_cast<const void*>(static_cast<std::uintptr_t>(pc)),&image,sizeof(image))==sizeof(image) &&
                image.State==MEM_COMMIT && image.Type==MEM_IMAGE &&
                reinterpret_cast<std::uintptr_t>(image.AllocationBase)==image_base_) {
                value.module=program_name_; value.address_kind="pe-rva"; value.module_offset=pc-image_base_;
            }
            return value;
        };
        result.available=true;
        result.frames.push_back(frame(context.Rip,context.Rsp,context.Rbp,false));
        MEMORY_BASIC_INFORMATION stack{};
        if(VirtualQueryEx(process_,reinterpret_cast<const void*>(static_cast<std::uintptr_t>(context.Rsp)),&stack,sizeof(stack))!=sizeof(stack) ||
            stack.State!=MEM_COMMIT || stack.Type!=MEM_PRIVATE || (stack.Protect&(PAGE_GUARD|PAGE_NOACCESS))) {
            result.reason="Register frame captured; owned committed stack window is unavailable"; return result;
        }
        const auto region=static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(stack.BaseAddress));
        if(stack.RegionSize>std::numeric_limits<std::uint64_t>::max()-region) { result.reason="Owned stack region range is unavailable"; return result; }
        auto low=static_cast<std::uint64_t>(context.Rsp);
        const auto high=std::min(region+stack.RegionSize,low+std::min<std::uint64_t>(1024u*1024u,std::numeric_limits<std::uint64_t>::max()-low));
        auto bp=static_cast<std::uint64_t>(context.Rbp);
        while(result.frames.size()<limit) {
            if(!bp) { result.reason="Frame-pointer chain ended; omitted or optimized frames are not reconstructed"; return result; }
            if((bp&7u) || bp<low || bp>high || high-bp<16) { result.reason="Frame pointer is outside the observed bounded stack window"; return result; }
            std::uint64_t words[2]{}; SIZE_T received=0;
            if(!ReadProcessMemory(process_,reinterpret_cast<const void*>(static_cast<std::uintptr_t>(bp)),words,sizeof(words),&received) || received!=sizeof(words)) {
                result.reason="Cannot read the bounded owned frame link: "+win_error(); return result;
            }
            if(!words[1]) { result.reason="Frame-pointer return address is zero; unwind is partial"; return result; }
            MEMORY_BASIC_INFORMATION code{};
            if(VirtualQueryEx(process_,reinterpret_cast<const void*>(static_cast<std::uintptr_t>(words[1])),&code,sizeof(code))!=sizeof(code) ||
                code.State!=MEM_COMMIT || (code.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
                ((code.Protect&0xff)!=PAGE_EXECUTE && (code.Protect&0xff)!=PAGE_EXECUTE_READ &&
                 (code.Protect&0xff)!=PAGE_EXECUTE_READWRITE && (code.Protect&0xff)!=PAGE_EXECUTE_WRITECOPY)) {
                result.reason="Saved return address is outside an observed executable mapping"; return result;
            }
            result.frames.push_back(frame(words[1],bp+16,words[0],true));
            if(words[0] && words[0]<=bp) { result.reason="Frame-pointer chain does not progress toward the stack base"; return result; }
            low=bp+16; bp=words[0];
        }
        result.reason="Frame limit reached; frame-pointer unwind is partial";
#else
        result.reason="Native stack frames currently require Windows x64";
#endif
        return result;
    }
};
}
std::unique_ptr<Engine> make_local_engine() { return std::make_unique<LocalEngine>(); }
}
#endif

