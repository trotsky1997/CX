// SPDX-License-Identifier: Apache-2.0
#include "child.hpp"
#ifndef _WIN32
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace cx::child {
namespace {
[[noreturn]] void error(const string &context, int e) {
    fail("spawn", context + ": " + std::generic_category().message(e));
}
struct Descriptor {
    int fd = -1;
    Descriptor() = default;
    Descriptor(const Descriptor &) = delete;
    void close() {
        if (fd != -1)
            ::close(fd);
        fd = -1;
    }
    ~Descriptor() { close(); }
    void above_stdio() {
        if (fd > 2)
            return;
        int duplicate = fcntl(fd, F_DUPFD_CLOEXEC, 3);
        if (duplicate < 0)
            error("cannot duplicate child pipe", errno);
        close();
        fd = duplicate;
    }
};
struct Pipe {
    Descriptor read, write;
    Capture sink;
    void open() {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC) < 0)
            error("cannot create child pipe", errno);
        read.fd = ends[0];
        write.fd = ends[1];
        read.above_stdio();
        write.above_stdio();
    }
};
struct Actions {
    posix_spawn_file_actions_t data{};
    Actions() { check(posix_spawn_file_actions_init(&data)); }
    Actions(const Actions &) = delete;
    ~Actions() { posix_spawn_file_actions_destroy(&data); }
    void check(int code) {
        if (code)
            error("preparing child descriptors", code);
    }
    void dup(int fd, int target) { check(posix_spawn_file_actions_adddup2(&data, fd, target)); }
    void null(int fd) {
        check(posix_spawn_file_actions_addopen(&data, fd, "/dev/null",
                                               fd == 0 ? O_RDONLY : O_WRONLY, 0));
    }
    void inherit(int fd) {
        if (fcntl(fd, F_GETFD) < 0 && errno == EBADF)
            null(fd);
        else
            dup(fd, fd);
    }
};
struct Child {
    pid_t pid = -1;
    ~Child() {
        if (pid > 0) {
            kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
            }
        }
    }
    int wait() {
        int status{};
        while (waitpid(pid, &status, 0) < 0) {
            if (errno == EINTR)
                continue;
            if (errno == ECHILD)
                pid = -1;
            error("cannot wait for child", errno);
        }
        pid = -1;
        return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
    }
};
void drain(Pipe (&pipes)[2], const string &program) {
    pollfd streams[] = {{pipes[0].read.fd, POLLIN, 0}, {pipes[1].read.fd, POLLIN, 0}};
    std::array<char, 32768> buffer;
    while (streams[0].fd >= 0 || streams[1].fd >= 0) {
        if (poll(streams, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            error("cannot poll captured output", errno);
        }
        for (unsigned i = 0; i < 2; ++i) {
            auto &stream = streams[i];
            if (!stream.revents)
                continue;
            auto count = ::read(stream.fd, buffer.data(), buffer.size());
            if (count < 0) {
                if (errno == EINTR || errno == EAGAIN)
                    continue;
                auto e = errno;
                fail("capture", program + (i ? ": reading stderr: " : ": reading stdout: ") +
                                    std::generic_category().message(e));
            }
            if (count == 0) {
                stream.fd = -1;
                pipes[i].read.close();
            } else
                pipes[i].sink.consume(buffer.data(), static_cast<size_t>(count));
        }
    }
}
} // namespace
internal::ProcessResult run(const Path &program, const Strings &args, const Path &directory,
                            bool capture, int input, const Environment *extra) {
    // An explicit overlay belongs only to this child. Keep the driver's global
    // environment intact while its ordinary build/runtime machinery is active.
    Strings environment_rows;
    std::vector<char*> environment_pointers;
    char** selected_environment=environ;
    if(extra){
        Environment values;
        if(environ)for(char** item=environ;*item;++item){
            const string row(*item);const auto equal=row.find('=');
            if(equal!=string::npos&&equal!=0)values[row.substr(0,equal)]=row.substr(equal+1);
        }
        for(const auto& [name,value]:*extra){
            if(name.empty()||name.find('=')!=string::npos||name.find('\0')!=string::npos||value.find('\0')!=string::npos)
                fail("spawn","invalid child environment entry");
            values[name]=value;
        }
        environment_rows.reserve(values.size());
        for(const auto& [name,value]:values)environment_rows.push_back(name+"="+value);
        environment_pointers.reserve(environment_rows.size()+1);
        for(auto& value:environment_rows)environment_pointers.push_back(value.data());
        environment_pointers.push_back(nullptr);selected_environment=environment_pointers.data();
    }
    auto exe = program.native();
    std::vector<char *> argv;
    argv.reserve(args.size() + 2);
    argv.push_back(exe.data());
    for (auto &arg : args)
        argv.push_back(const_cast<char *>(arg.c_str()));
    argv.push_back(nullptr);
    Pipe pipes[2];
    Actions actions;
    if (!directory.empty())
        actions.check(posix_spawn_file_actions_addchdir_np(&actions.data, directory.c_str()));
    if (input > 0)
        actions.dup(input, 0);
    else if (capture && input < 0)
        actions.null(0);
    else
        actions.inherit(0);
    for (int i = 0; i < 2; ++i) {
        if (capture) {
            pipes[i].open();
            actions.dup(pipes[i].write.fd, i + 1);
        } else
            actions.inherit(i + 1);
    }
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 34)
    actions.check(posix_spawn_file_actions_addclosefrom_np(&actions.data, 3));
#endif
#endif
    pid_t pid;
    int rc = posix_spawn(&pid, exe.c_str(), &actions.data, nullptr, argv.data(), selected_environment);
    if (rc)
        error(exe, rc);
    Child child{pid};
    if (capture) {
        for (auto &pipe : pipes)
            pipe.write.close();
        drain(pipes, exe);
    }
    int status = child.wait();
    pipes[0].sink.check(exe, "stdout");
    pipes[1].sink.check(exe, "stderr");
    return {status, std::move(pipes[0].sink.bytes), std::move(pipes[1].sink.bytes)};
}
} // namespace cx::child
#endif
