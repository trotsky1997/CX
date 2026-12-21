#pragma once
#include "cx.hpp"

namespace cx {
// A fresh /dev hides Linux tmpfs workspaces below /dev/shm. Restore the
// selected project and tool directories read-only, before writable overlays.
inline void mount_workspace_tmpfs(Strings &args, std::initializer_list<Path> paths) {
#ifdef __linux__
    const Path shared("/dev/shm");
    std::set<Path> mounts;
    for (const auto &p : paths) {
        if (p.empty() || !p.is_absolute() || !u8(p).starts_with("/dev/"))
            continue;
        const auto directory = fs::canonical(p);
        if (directory == shared || !inside(shared, directory))
            continue;
        mounts.insert(directory);
    }
    std::vector<Path> placed;
    for (const auto &dir : mounts) {
        bool nested = false;
        for (const auto &root : placed)
            nested |= inside(root, dir);
        if (nested)
            continue;
        args.insert(args.end(), {"--ro-bind", u8(dir), u8(dir)});
        placed.push_back(dir);
    }
#else
    (void)args;
    (void)paths;
#endif
}
} // namespace cx
