// SPDX-License-Identifier: Apache-2.0
// Real task-owned descriptor workload through the selected Native system archive.
#include <cxc/system.h>

static bool write_one(int fd, unsigned char value) {
    return cx_sys_fs_write(fd, &value, 1u) == 1;
}
static bool read_exact(int dir, const char* name, const unsigned char* expected, unsigned count) {
    int fd = cx_sys_fs_open_read(dir, name);
    if (fd < 0) return false;
    unsigned char bytes[8] = {};
    int got = cx_sys_fs_read(fd, bytes, 8u);
    bool correct = got == int(count);
    for (unsigned i=0; i<count && correct; ++i) {
        if (bytes[i] != expected[i]) correct = false;
    }
    if (cx_sys_fs_read(fd, bytes, 8u) != 0) correct = false;
    if (cx_sys_fd_close_owned(&fd) != 0 || fd != -1) correct = false;
    if (cx_sys_fd_close_owned(&fd) != 0 || fd != -1) correct = false;
    return correct;
}

static bool one_round(int dir, const char* source, const char* destination, unsigned char tag) {
    int first = cx_sys_fs_open_exclusive(dir, source);
    int second = cx_sys_fs_open_exclusive(dir, destination);
    if (first < 0 || second < 0 || first == second) return false;
    if (!write_one(first, tag)) return false;
    int copy = cx_sys_fd_duplicate(first);
    if (copy < 3 || copy == first || copy == second) return false;
    if (cx_sys_fd_flags(copy) != 1 || cx_sys_fd_flags(second) != 1) return false;
    if (!write_one(copy, static_cast<unsigned char>(tag+1u))) return false;
    if (!write_one(second, static_cast<unsigned char>(tag+10u))) return false;
    // Bad source must not discard the separate owned destination or its flag.
    if (cx_sys_fd_replace(-1, second) != -9 || cx_sys_fd_flags(second) != 1) return false;
    if (!write_one(second, static_cast<unsigned char>(tag+11u))) return false;
    // Atomic replacement now shares the first open description.
    if (cx_sys_fd_replace(copy, second) != second || cx_sys_fd_flags(second) != 0) return false;
    if (!write_one(second, static_cast<unsigned char>(tag+2u))) return false;
    if (cx_sys_fd_replace(copy, copy) != copy || cx_sys_fd_flags(copy) != 1) return false;
    if (!write_one(first, static_cast<unsigned char>(tag+3u))) return false;
    if (cx_sys_fd_close_owned(&copy) != 0 || copy != -1) return false;
    if (cx_sys_fd_close_owned(&copy) != 0 || copy != -1) return false;
    if (cx_sys_fd_close_owned(&second) != 0 || second != -1) return false;
    if (cx_sys_fd_close_owned(&second) != 0 || second != -1) return false;
    if (cx_sys_fd_close_owned(&first) != 0 || first != -1) return false;
    if (cx_sys_fd_close_owned(&first) != 0 || first != -1) return false;

    const unsigned char left[4] = {tag, static_cast<unsigned char>(tag+1u),
        static_cast<unsigned char>(tag+2u), static_cast<unsigned char>(tag+3u)};
    const unsigned char right[2] = {static_cast<unsigned char>(tag+10u), static_cast<unsigned char>(tag+11u)};
    return read_exact(dir, source, left, 4u) && read_exact(dir, destination, right, 2u);
}
int main() {
    int dir = cx_sys_fs_open_dir(".");
    if (dir < 0) return 1;
    if (!one_round(dir, "source00", "destination00", 16u)) return 2;
    if (!one_round(dir, "source01", "destination01", 17u)) return 3;
    if (!one_round(dir, "source02", "destination02", 18u)) return 4;
    if (!one_round(dir, "source03", "destination03", 19u)) return 5;
    if (!one_round(dir, "source04", "destination04", 20u)) return 6;
    if (!one_round(dir, "source05", "destination05", 21u)) return 7;
    if (!one_round(dir, "source06", "destination06", 22u)) return 8;
    if (!one_round(dir, "source07", "destination07", 23u)) return 9;
    if (!one_round(dir, "source08", "destination08", 24u)) return 10;
    if (!one_round(dir, "source09", "destination09", 25u)) return 11;
    if (!one_round(dir, "source10", "destination10", 26u)) return 12;
    if (!one_round(dir, "source11", "destination11", 27u)) return 13;
    if (!one_round(dir, "source12", "destination12", 28u)) return 14;
    if (!one_round(dir, "source13", "destination13", 29u)) return 15;
    if (!one_round(dir, "source14", "destination14", 30u)) return 16;
    if (!one_round(dir, "source15", "destination15", 31u)) return 17;
    if (cx_sys_fd_close_owned(&dir) != 0 || dir != -1) return 18;
    if (cx_sys_fd_close_owned(&dir) != 0 || dir != -1) return 19;
    return 42;
}
