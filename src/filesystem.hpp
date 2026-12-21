#pragma once
#include <filesystem>
#include <system_error>

#ifndef _WIN32
namespace cx {
namespace fs = std::filesystem;
}
#else
namespace cx::fs {
using namespace std::filesystem;
// The MinGW implementation may identify junctions and file symlinks as
// ordinary directories/files. Don't traverse reparse points in project data.
path canonical(const path &);
path canonical(const path &, std::error_code &);
path weakly_canonical(const path &);
bool is_symlink(const path &p, std::error_code &ec) noexcept;
bool is_symlink(const path &p);
uintmax_t remove_all(const path &p, std::error_code &ec) noexcept;
uintmax_t remove_all(const path &p);
void copy(const path &source, const path &dest, copy_options options);
class recursive_directory_iterator {
    std::filesystem::recursive_directory_iterator impl;

  public:
    recursive_directory_iterator() = default;
    explicit recursive_directory_iterator(const path &root);
    recursive_directory_iterator(const path &root, directory_options options, std::error_code &ec);
    const directory_entry &operator*() const { return *impl; }
    const directory_entry *operator->() const { return impl.operator->(); }
    recursive_directory_iterator &operator++();
    recursive_directory_iterator &increment(std::error_code &ec);
    bool operator==(const recursive_directory_iterator &other) const { return impl == other.impl; }
    void disable_recursion_pending() { impl.disable_recursion_pending(); }
    int depth() const { return impl.depth(); }
    recursive_directory_iterator begin() const { return *this; }
    recursive_directory_iterator end() const { return {}; }
};
} // namespace cx::fs
#endif
