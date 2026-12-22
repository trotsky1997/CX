// SPDX-License-Identifier: Apache-2.0
// Native fs-shim contract checks; all paths are inside a new private fixture.
#include "filesystem.hpp"
#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

namespace fs = cx::fs;
int main(int argc, char **argv) {
    if (argc != 3)
        return 1;
    const auto root = std::filesystem::u8path(argv[1]);
    const auto deep = std::filesystem::u8path(argv[2]);
    const auto cwd = std::filesystem::current_path();
    std::error_code ec = std::make_error_code(std::errc::permission_denied);
    const fs::directory_iterator empty(std::filesystem::path{}, ec);
    if (!ec || empty != fs::directory_iterator())
        return 2;
    ec = std::make_error_code(std::errc::permission_denied);
    if (fs::is_symlink(std::filesystem::path{}, ec) || ec)
        return 3;
    ec = std::make_error_code(std::errc::permission_denied);
    // Executed only against the corrected implementation: empty is a no-op.
    if (fs::remove_all(std::filesystem::path{}, ec) != 0 || ec ||
        !std::filesystem::is_regular_file(root / "keep.txt"))
        return 4;
    bool canonical_rejected = false;
    try {
        (void)fs::canonical(std::filesystem::path{});
    } catch (const fs::filesystem_error &) {
        canonical_rejected = true;
    }
    if (!canonical_rejected)
        return 13;
    ec.clear();
    const fs::directory_iterator missing(root / "missing", ec);
    if (!ec || missing != fs::directory_iterator())
        return 5;
    const auto count = std::distance(fs::directory_iterator(deep), fs::directory_iterator());
    if (count != 3)
        return 6;
    auto it = fs::directory_iterator(deep);
    auto alias = it;
    const auto first = it->path();
    const auto previous = *it++;
    if (previous.path() != first || it != alias || it == fs::directory_iterator() ||
        it->path() == first)
        return 7;
    std::vector<std::string> seen;
    for (auto entry = fs::recursive_directory_iterator(deep);
         entry != fs::recursive_directory_iterator(); ++entry) {
        const auto relative = entry->path().lexically_relative(deep).generic_string();
        if (relative.empty() || relative.starts_with("..") || relative.starts_with("//?/") ||
            entry.depth() != 0)
            return 8;
        seen.push_back(relative);
        if (entry->is_directory())
            entry.disable_recursion_pending();
    }
    std::sort(seen.begin(), seen.end());
    if (seen != std::vector<std::string>{"nested", "one.txt", "two.txt"})
        return 9;
    ec.clear();
    bool child = false;
    for (auto entry = fs::recursive_directory_iterator(deep);
         entry != fs::recursive_directory_iterator(); entry.increment(ec)) {
        if (ec)
            return 10;
        if (entry->path().filename() == "child.txt") {
            if (entry.depth() != 1)
                return 11;
            child = true;
        }
    }
    if (ec || !child || std::filesystem::current_path() != cwd)
        return 12;
    const auto copied = root / "copied";
    fs::copy(deep, copied, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
    if (!std::filesystem::is_regular_file(copied / "nested/child.txt"))
        return 14;
    if (fs::remove_all(copied) != 5 || std::filesystem::exists(copied))
        return 15;
    if (fs::remove_all(deep) != 5 || std::filesystem::exists(deep) ||
        !std::filesystem::is_regular_file(root / "keep.txt"))
        return 16;
    return 0;
}
