#pragma once
#ifdef _WIN32
#include "cx.hpp"
#include <windows.h>
namespace cx {
int windows_job(const Strings &);
internal::ProcessResult windows_worker(const Path &state, const std::map<string, string> &files,
                                       const Path &store, Path &workspace, const Strings &args,
                                       unsigned timeout);
string invoke_environment(const Path &, Strings, const Path &, const string &,
                          const std::map<string, string> &);

void set_windows_env(const char *, const string &);
void prepend_windows_path(string &, const Path &);
void windows_copy_libraries(const Path &, const Path &);
int windows_watch_signal(const string &, const string &);
class WindowsProcess {
    HANDLE process_ = nullptr;
    HANDLE job_ = nullptr;
    int code_ = 0;

  public:
    WindowsProcess() = default;
    WindowsProcess(const WindowsProcess &) = delete;
    WindowsProcess &operator=(const WindowsProcess &) = delete;
    void start(const Path &, const Strings &, const Path &, bool redirect = false,
               const Path &session = {}, PSID sandbox = nullptr, const Path &worker = {},
               const Path &capture = {});
    void stop();
    void swap(WindowsProcess &);
    bool wait_for(DWORD milliseconds);
    void measure(const Path &);
    bool running() const { return process_ != nullptr; }
    int status() const { return code_; }
    ~WindowsProcess() { stop(); }
};
class WindowsControls {
    HANDLE pause_ = nullptr, retry_ = nullptr, stop_ = nullptr;

  public:
    WindowsControls();
    WindowsControls(const WindowsControls &) = delete;
    bool pause() { return WaitForSingleObject(pause_, 0) == WAIT_OBJECT_0; }
    bool retry() { return WaitForSingleObject(retry_, 0) == WAIT_OBJECT_0; }
    bool stop() { return WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0; }
    ~WindowsControls();
};
} // namespace cx
#endif
