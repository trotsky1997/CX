#pragma once
#include <filesystem>
#include <string>

#ifndef _WIN32
namespace cx {
namespace fs = std::filesystem;
}
#else
#include <iterator>
#include <memory>
#include <system_error>

namespace cx::fs {
using namespace std::filesystem;
// The MinGW implementation may identify junctions and file symlinks as
// ordinary directories/files. Don't traverse reparse points in project data.
path canonical(const path &);
path canonical(const path &, std::error_code &);
path weakly_canonical(const path &);
path weakly_canonical(const path &, std::error_code &) noexcept;
bool exists(const path &p, std::error_code &ec) noexcept;
bool is_directory(const path &p, std::error_code &ec) noexcept;
bool is_regular_file(const path &p, std::error_code &ec) noexcept;
inline bool exists(file_status status) noexcept { return std::filesystem::exists(status); }
inline bool is_directory(file_status status) noexcept { return std::filesystem::is_directory(status); }
inline bool is_regular_file(file_status status) noexcept { return std::filesystem::is_regular_file(status); }
inline bool is_symlink(file_status status) noexcept { return std::filesystem::is_symlink(status); }
inline bool exists(const path &p) {
    std::error_code ec;
    bool result = cx::fs::exists(p, ec);
    if (ec) throw filesystem_error("exists", p, ec);
    return result;
}
inline bool is_directory(const path &p) {
    std::error_code ec;
    bool result = cx::fs::is_directory(p, ec);
    if (ec) throw filesystem_error("is_directory", p, ec);
    return result;
}
inline bool is_regular_file(const path &p) {
    std::error_code ec;
    bool result = cx::fs::is_regular_file(p, ec);
    if (ec) throw filesystem_error("is_regular_file", p, ec);
    return result;
}
bool is_symlink(const path &p, std::error_code &ec) noexcept;
bool is_symlink(const path &p);
uintmax_t remove_all(const path &p, std::error_code &ec) noexcept;
uintmax_t remove_all(const path &p);
bool remove(const path &p, std::error_code &ec) noexcept;
bool create_directory(const path &p, std::error_code &ec) noexcept;
bool create_directories(const path &p, std::error_code &ec) noexcept;
uintmax_t file_size(const path &p, std::error_code &ec) noexcept;
inline bool remove(const path &p) {
    std::error_code ec;
    bool result = cx::fs::remove(p, ec);
    if (ec) throw filesystem_error("remove", p, ec);
    return result;
}
inline bool create_directory(const path &p) {
    std::error_code ec;
    bool result = cx::fs::create_directory(p, ec);
    if (ec) throw filesystem_error("create_directory", p, ec);
    return result;
}
inline bool create_directories(const path &p) {
    std::error_code ec;
    bool result = cx::fs::create_directories(p, ec);
    if (ec) throw filesystem_error("create_directories", p, ec);
    return result;
}
inline uintmax_t file_size(const path &p) {
    std::error_code ec;
    auto result = cx::fs::file_size(p, ec);
    if (ec) throw filesystem_error("file_size", p, ec);
    return result;
}
void rename(const path &from, const path &to);
void rename(const path &from, const path &to, std::error_code &ec) noexcept;
void copy(const path &source, const path &dest, copy_options options);
// Use native wide enumeration instead of MinGW's fixed-buffer directory layer.
// Returned entries retain the caller's logical path, never an API-only prefix.
class directory_iterator {
    struct State;
    std::shared_ptr<State> impl;

  public:
    using iterator_category = std::input_iterator_tag;
    using value_type = directory_entry;
    using difference_type = std::ptrdiff_t;
    using pointer = const directory_entry *;
    using reference = const directory_entry &;
    struct postfix_proxy {
        directory_entry value;
        reference operator*() const { return value; }
    };
    directory_iterator() = default;
    explicit directory_iterator(const path &root);
    directory_iterator(const path &root, std::error_code &ec);
    directory_iterator(const path &root, directory_options options);
    directory_iterator(const path &root, directory_options options, std::error_code &ec);
    reference operator*() const;
    pointer operator->() const;
    directory_iterator &operator++();
    postfix_proxy operator++(int) {
        postfix_proxy old{**this};
        ++*this;
        return old;
    }
    directory_iterator &increment(std::error_code &ec);
    bool operator==(const directory_iterator &other) const;
    directory_iterator begin() const { return *this; }
    directory_iterator end() const { return {}; }
};
class recursive_directory_iterator {
    struct State;
    std::shared_ptr<State> impl;

  public:
    recursive_directory_iterator() = default;
    explicit recursive_directory_iterator(const path &root);
    recursive_directory_iterator(const path &root, directory_options options, std::error_code &ec);
    const directory_entry &operator*() const;
    const directory_entry *operator->() const;
    recursive_directory_iterator &operator++();
    recursive_directory_iterator &increment(std::error_code &ec);
    bool operator==(const recursive_directory_iterator &other) const;
    void disable_recursion_pending();
    int depth() const;
    recursive_directory_iterator begin() const { return *this; }
    recursive_directory_iterator end() const { return {}; }
};
} // namespace cx::fs
#endif

namespace cx {
using Path = fs::path;
std::string u8(const Path &);
Path path(const std::string &);
bool inside(const Path &parent, const Path &candidate);
Path local(const Path &base, const std::string &relative, const std::string &field);
} // namespace cx
