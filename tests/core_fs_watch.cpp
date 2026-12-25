// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/watch.hpp>
#include <cx/fs/temporary.hpp>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stop_token>
#include <string>
#include <vector>

namespace {
using namespace cx;
using namespace cx::fs;

Path child(const Path &parent, const char *name) {
    auto leaf = Path::from_utf8(name);
    assert(leaf);
    auto result = parent.join(*leaf);
    assert(result);
    return std::move(*result);
}

void write_file(const Path &path, const char *text) {
    std::ofstream out(path.native(), std::ios::binary | std::ios::trunc);
    assert(out);
    out << text;
    out.close();
    assert(out);
}

void test_watch_set() {
    auto cwd = Path::native(std::filesystem::current_path());
    assert(cwd);
    auto temp = TemporaryDirectory::create(*cwd, "cx-watch-test");
    assert(temp);
    const Path a = child(temp->path(), "a.txt");
    const Path b = child(temp->path(), "b.txt");
    const Path moved = child(temp->path(), "moved.txt");

    WatchSet watch;
    write_file(a, "a");
    assert(watch.add(a));
    auto empty = watch.poll();
    assert(empty.empty());

    write_file(b, "b");
    assert(watch.add(b));
    write_file(a, "changed-size");
    auto changed = watch.poll();
    assert(changed.size() == 1);
    assert(changed[0].path == a);
    assert(changed[0].kind == WatchEventKind::modified);

    std::error_code ec;
    std::filesystem::rename(a.native(), moved.native(), ec);
    assert(!ec);
    auto renamed = watch.poll();
    assert(renamed.size() == 1);
    assert(renamed[0].path == a);
    assert(renamed[0].kind == WatchEventKind::removed);

    assert(watch.poll().empty()); // removal was already delivered
    assert(watch.remove(a));
    assert(watch.add(moved));
    assert(watch.remove(b));
    assert(watch.add(a));
    auto ordered = watch.poll();
    assert(ordered.empty());

    std::stop_source stopped;
    stopped.request_stop();
    auto cancelled = watch.poll(stopped.get_token());
    assert(cancelled.empty());

    assert(watch.remove(a));
    assert(watch.remove(moved));
    assert(std::filesystem::remove(moved.native()));
    assert(std::filesystem::remove(b.native()));
    assert(temp->remove());
}
} // namespace

int main() {
    test_watch_set();
}
