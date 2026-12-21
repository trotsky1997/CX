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
// The base SDK does not depend on the host compiler. The optional NVIDIA
// extension provides a read-only location for nvcc's host tools and driver.
bool gpu_requested() {
    const auto value = std::getenv("CX_CUDA_SDK");
    return value && !std::strcmp(value, "1");
}
void gpu_mounts(std::vector<string> &args, string &paths) {
    const string host = "/usr/lib/cx-host";
    args.insert(args.end(), {"--ro-bind", "/usr", host});
    for (const auto *key : {"CX_CUDA_HOST", "CUDA_PATH", "CUDA_HOME", "CX_NVCC", "CUDNN_ROOT"}) {
        const char *value = std::getenv(key);
        if (!value)
            continue;
        string dir = value;
        if (dir == "/usr" || dir.starts_with("/usr/"))
            args.insert(args.end(), {"--setenv", key, host + dir.substr(4)});
    }
    if (::access("/usr/lib/wsl/lib/libcuda.so.1", R_OK) == 0) {
        // dxcore loads the driver by its original absolute path on WSL.
        args.insert(args.end(), {"--ro-bind", "/usr/lib/wsl", "/usr/lib/wsl"});
        paths += ":/usr/lib/wsl/lib";
    } else {
        // Expose driver libraries individually. Never add all host libraries
        // to LD_LIBRARY_PATH, which would replace the SDK runtime.
        const string folder = "/usr/lib/cx-nvidia";
        args.insert(args.end(), {"--tmpfs", folder});
        for (const char *name :
             {"libcuda.so.1", "libnvidia-ml.so.1", "libnvidia-ptxjitcompiler.so.1",
              "libnvidia-nvvm.so.4", "libnvidia-gpucomp.so.1", "libnvidia-fatbinaryloader.so.1"}) {
            for (const string root : {"/usr/lib/x86_64-linux-gnu/", "/usr/lib64/", "/usr/lib/",
                                      "/lib/x86_64-linux-gnu/"}) {
                if (::access((root + name).c_str(), R_OK))
                    continue;
                args.insert(args.end(), {"--ro-bind", root + name, folder + "/" + name});
                break;
            }
        }
        args.insert(args.end(), {"--remount-ro", folder});
        paths += ":" + folder;
    }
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
    const char *mode = std::getenv("CX_LINUX_MODE");
    bool portable = mode && !std::strcmp(mode, "host-glibc");
    if (mode && *mode && !portable && std::strcmp(mode, "namespace"))
        return error("CX_LINUX_MODE must be namespace or host-glibc");
    if (!portable && (string(cwd).starts_with("/usr/") || string(cwd) == "/usr"))
        return error("use a workspace outside /usr, which is supplied by the SDK");
    for (auto name : {"LD_PRELOAD", "LD_AUDIT", "LD_LIBRARY_PATH", "CX_CXX", "CX_CXC", "CX_SCANNER",
                      "CX_CURL", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "CPATH", "GCC_EXEC_PREFIX",
                      "LIBRARY_PATH", "COMPILER_PATH", "LD_ORIGIN_PATH", "GIT_EXEC_PATH",
                      "GCC_COLORS", "COLLECT_GCC", "GXX_INCLUDE_PATH", "LD_RUN_PATH"})
        ::unsetenv(name);
    // The caller must explicitly select the system loader. This does not
    // relax sandbox requests made by the project or the command line.
    if (portable) {
        const string root = library + "/cx";
        const string engine = root + "/lib/cxc";
        const string path = root + "/host-glibc";
        string entry = compiler ? engine + "/bin/cxc" : root + "/bin/cx";
        if (::access((path + "/libgcc_s.so.1").c_str(), R_OK) ||
            ::access((tree + "/include/stdint.h").c_str(), R_OK) ||
            ::access((tree + "/lib/Scrt1.o").c_str(), R_OK))
            return error("host-glibc needs the application distribution and its target sysroot");
        if (::setenv("CX_ACTIVE_SDK", prefix.c_str(), 1) ||
            ::setenv("PATH", (tree + "/bin").c_str(), 1) ||
            ::setenv("LD_LIBRARY_PATH", (engine + "/lib64:" + path).c_str(), 1) ||
            ::setenv("GIT_EXEC_PATH", (library + "/git-core").c_str(), 1) ||
            ::setenv("LC_ALL", "C.UTF-8", 1))
            return error("cannot configure the host-glibc process");
        argv[0] = entry.data();
        ::execv(argv[0], argv);
        return error("host-glibc needs a compatible x86-64 Linux loader and an executable CX tree. " +
                     string(std::strerror(errno)));
    }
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
    if (::access((tree + "/lib/cx/lib/cxc/bin/cxc").c_str(), X_OK) == 0) {
        string paths = "/usr/lib/cx/lib/cxc/lib64";
        if (!compiler && gpu_requested())
            gpu_mounts(args, paths);
        args.insert(args.end(), {"--setenv", "LD_LIBRARY_PATH", paths});
    } else if (compiler)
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
