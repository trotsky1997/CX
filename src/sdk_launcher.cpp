#ifndef _WIN32
// Linux entry point for the relocatable SDK. This program is statically linked.
// The selected toolchain and its dynamic loader come from the unpacked bundle.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using std::string;
string parent(string path) { return path.substr(0, path.find_last_of('/')); }
int error(const string &why) {
    std::fprintf(stderr, "cx[sdk] %s\n", why.c_str());
    return 126;
}
bool is_link(const char *p) {
    struct stat st{};
    return ::lstat(p, &st) == 0 && S_ISLNK(st.st_mode);
}
} // namespace
int main(int argc, char **argv) {
    char location[8192];
    auto n = ::readlink("/proc/self/exe", location, sizeof(location));
    if (n <= 0 || static_cast<size_t>(n) == sizeof(location))
        return error("cannot locate this executable. A mounted Linux procfs is required.");
    string launcher(location, static_cast<size_t>(n));
    string prefix = parent(parent(launcher));
    bool compiler = launcher.ends_with("/cxc");
    string tree = prefix + "/sdk/usr";
    string library = tree + "/lib";
    string loader = library + "/ld-linux-x86-64.so.2";
    if (::access(loader.c_str(), X_OK) || ::access((tree + "/bin/bwrap").c_str(), X_OK))
        return error(
            "unpack the entire archive on an executable Linux filesystem, including sdk/usr");
    if (::getuid() != ::geteuid() || ::getgid() != ::getegid())
        return error("set-id execution is unsupported");
    if (prefix.find_first_of(":\n\r") != string::npos)
        return error("choose an SDK location without a colon or line break");
    char cwd[8192];
    if (!::getcwd(cwd, sizeof(cwd)))
        return error("working directory is unavailable");
    if (string(cwd).starts_with("/usr/") || string(cwd) == "/usr")
        return error("use a workspace outside /usr, which is supplied by the SDK");
    for (auto name : {"LD_PRELOAD", "LD_AUDIT", "LD_LIBRARY_PATH", "CX_CXX", "CX_CXC", "CX_SCANNER",
                      "CX_CURL", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "CPATH", "GCC_EXEC_PREFIX",
                      "LIBRARY_PATH", "COMPILER_PATH"})
        ::unsetenv(name);
    std::vector<string> args = {loader,
                                "--inhibit-cache",
                                "--library-path",
                                library,
                                tree + "/bin/bwrap",
                                "--die-with-parent",
                                "--dev-bind",
                                "/",
                                "/",
                                "--ro-bind",
                                tree,
                                "/usr"};
    // On usr-merged hosts these are already symlinks into /usr.
    for (auto p : {"/bin", "/lib", "/lib64"})
        if (!is_link(p)) {
            string src = string(p) == "/bin" ? "/usr/bin" : "/usr/lib";
            args.insert(args.end(), {"--ro-bind", src, p});
        }
    if (::access((tree + "/lib/cx/lib/cxc/bin/cxc").c_str(), X_OK) == 0)
        args.insert(args.end(), {"--setenv", "LD_LIBRARY_PATH", "/usr/lib/cx/lib/cxc/lib64"});
    else if (compiler)
        return error("CXC is missing from the selected SDK");
    args.insert(args.end(), {"--setenv", "PATH", "/usr/bin:/bin", "--setenv", "CX_ACTIVE_SDK",
                             prefix, "--setenv", "PYTHONDONTWRITEBYTECODE", "1", "--setenv",
                             "LC_ALL", "C.UTF-8", "--chdir", cwd, "--",
                             compiler ? "/usr/lib/cx/lib/cxc/bin/cxc" : "/usr/lib/cx/bin/cx"});
    for (int i = 1; i < argc; ++i)
        args.emplace_back(argv[i]);
    std::vector<char *> raw;
    for (auto &arg : args)
        raw.push_back(arg.data());
    raw.push_back(nullptr);
    ::execv(raw[0], raw.data());
    return error("cannot launch bundled userspace: " + string(std::strerror(errno)));
}
#endif
