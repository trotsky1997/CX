#include <cstdio>

import cx.fs;

namespace {

const char *kind_name(cx::fs::FileKind kind) noexcept {
    switch (kind) {
    case cx::fs::FileKind::regular:
        return "regular";
    case cx::fs::FileKind::directory:
        return "directory";
    case cx::fs::FileKind::symlink:
        return "symlink";
    case cx::fs::FileKind::block:
        return "block";
    case cx::fs::FileKind::character:
        return "character";
    case cx::fs::FileKind::fifo:
        return "fifo";
    case cx::fs::FileKind::socket:
        return "socket";
    case cx::fs::FileKind::unknown:
        return "unknown";
    }
    return "unknown";
}

} // namespace

int main() {
    auto root = cx::Path::from_utf8(".");
    if (!root) {
        std::fputs("Could not create the root Path\n", stderr);
        return 1;
    }

    auto walker = cx::fs::walk(*root);
    if (!walker) {
        std::fputs("Could not open the directory\n", stderr);
        return 2;
    }

    for (;;) {
        auto next = walker->next();
        if (!next) {
            std::fputs("Directory traversal failed: ", stderr);
            std::fputs(next.error().code().data(), stderr);
            std::fputc('\n', stderr);
            return 3;
        }
        if (!*next) break;

        const auto &entry = **next;
        std::printf("depth=%zu kind=%s path=", entry.depth, kind_name(entry.kind));
        auto path_text = entry.path.to_text();
        if (path_text) {
            const auto value = path_text->utf8();
            (void)std::fwrite(value.data(), 1, value.size(), stdout);
        } else {
            std::fputs("<path is not valid UTF-8>", stdout);
        }
        std::fputc('\n', stdout);
    }
    return 0;
}
