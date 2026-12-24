#ifdef _WIN32
#include "windows.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <cwctype>
#include <utility>

namespace cx::fs {
namespace {
Path api_path(const Path &input) {
    if (input.empty())
        return input;
    auto full = std::filesystem::absolute(input).lexically_normal();
    full.make_preferred();
    auto text = full.native();
    if (text.starts_with(L"\\\\?\\") || text.starts_with(L"\\\\.\\"))
        return full;
    if (text.starts_with(L"\\\\"))
        return Path(L"\\\\?\\UNC\\" + text.substr(2));
    return Path(L"\\\\?\\" + text);
}
bool skip_denied(directory_options options, DWORD error) {
    return error == ERROR_ACCESS_DENIED &&
           (options & directory_options::skip_permission_denied) != directory_options::none;
}
} // namespace

// Resolve through a handle. A restricted worker can open its own directories
// without permission to inspect each ancestor of the private checkout.
Path canonical(const Path &p) {
    const auto native = api_path(p);
    HANDLE f = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw filesystem_error("cannot open path", p,
                               std::error_code(int(GetLastError()), std::system_category()));
    std::wstring value(32768, L'\0');
    auto n = GetFinalPathNameByHandleW(f, value.data(), DWORD(value.size()),
                                       FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    auto saved = GetLastError();
    CloseHandle(f);
    if (!n || n >= value.size())
        throw filesystem_error("cannot resolve path", p,
                               std::error_code(int(saved), std::system_category()));
    value.resize(n);
    if (value.starts_with(L"\\\\?\\UNC\\"))
        value = L"\\\\" + value.substr(8);
    else if (value.starts_with(L"\\\\?\\") && value.size() > 5 && value[5] == L':')
        value.erase(0, 4);
    return Path(value);
}
Path canonical(const Path &p, std::error_code &ec) {
    ec.clear();
    try {
        return cx::fs::canonical(p);
    } catch (const filesystem_error &error) {
        ec = error.code();
        return {};
    }
}
Path weakly_canonical(const Path &input) {
    auto value = std::filesystem::absolute(input).lexically_normal();
    auto base = value;
    while (GetFileAttributesW(api_path(base).c_str()) == INVALID_FILE_ATTRIBUTES) {
        auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND &&
            error != ERROR_DIRECTORY && error != ERROR_INVALID_NAME)
            throw filesystem_error("cannot inspect path", base,
                                   std::error_code(int(error), std::system_category()));
        auto parent = base.parent_path();
        if (parent == base)
            return value;
        base = std::move(parent);
    }
    auto normalized = cx::fs::canonical(base);
    if (value == base)
        return normalized;
    return normalized / value.lexically_relative(base);
}
Path weakly_canonical(const Path &input, std::error_code &ec) noexcept {
    ec.clear();
    try {
        return cx::fs::weakly_canonical(input);
    } catch (const filesystem_error &error) {
        ec = error.code();
    } catch (const std::bad_alloc &) {
        ec = std::make_error_code(std::errc::not_enough_memory);
    } catch (...) {
        ec = std::make_error_code(std::errc::io_error);
    }
    return {};
}
bool exists(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    if (p.empty()) return false;
    auto flags = GetFileAttributesW(api_path(p).c_str());
    if (flags != INVALID_FILE_ATTRIBUTES) return true;
    auto error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND && error != ERROR_INVALID_NAME)
        ec = std::error_code(int(error), std::system_category());
    return false;
}
bool is_directory(const Path &p, std::error_code &ec) noexcept {
    ec.clear(); auto flags = GetFileAttributesW(api_path(p).c_str());
    if (flags != INVALID_FILE_ATTRIBUTES) return (flags & FILE_ATTRIBUTE_DIRECTORY) != 0;
    auto error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND && error != ERROR_INVALID_NAME)
        ec = std::error_code(int(error), std::system_category());
    return false;
}
bool is_regular_file(const Path &p, std::error_code &ec) noexcept {
    ec.clear(); auto flags = GetFileAttributesW(api_path(p).c_str());
    if (flags != INVALID_FILE_ATTRIBUTES)
        return !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    auto error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND && error != ERROR_INVALID_NAME)
        ec = std::error_code(int(error), std::system_category());
    return false;
}
bool is_symlink(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    if (p.empty())
        return false;
    try {
        DWORD flags = GetFileAttributesW(api_path(p).c_str());
        if (flags != INVALID_FILE_ATTRIBUTES)
            return (flags & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND &&
            error != ERROR_INVALID_NAME && error != ERROR_DIRECTORY)
            ec = std::error_code(int(error), std::system_category());
    } catch (const filesystem_error &error) {
        ec = error.code();
    } catch (const std::bad_alloc &) {
        ec = std::make_error_code(std::errc::not_enough_memory);
    } catch (...) {
        ec = std::make_error_code(std::errc::io_error);
    }
    return false;
}
bool is_symlink(const Path &p) {
    std::error_code ec;
    bool result = cx::fs::is_symlink(p, ec);
    if (ec)
        throw filesystem_error("cannot inspect link", p, ec);
    return result;
}
struct directory_iterator::State {
    Path root;
    directory_options options = directory_options::none;
    HANDLE find = INVALID_HANDLE_VALUE;
    directory_entry entry;
    bool ended = true;
    ~State() { close(); }
    void close() {
        if (find != INVALID_HANDLE_VALUE)
            FindClose(std::exchange(find, INVALID_HANDLE_VALUE));
        ended = true;
    }
    void select(const WIN32_FIND_DATAW &data, std::error_code &ec) {
        entry.assign(root / data.cFileName, ec);
        if (ec)
            close();
    }
    void next(std::error_code &ec) {
        WIN32_FIND_DATAW data{};
        while (FindNextFileW(find, &data)) {
            const std::wstring_view name(data.cFileName);
            if (name != L"." && name != L"..") {
                select(data, ec);
                return;
            }
        }
        const auto error = GetLastError();
        close();
        if (error != ERROR_NO_MORE_FILES && !skip_denied(options, error))
            ec = std::error_code(int(error), std::system_category());
    }
};
directory_iterator::directory_iterator(const Path &root)
    : directory_iterator(root, directory_options::none) {}
directory_iterator::directory_iterator(const Path &root, std::error_code &ec)
    : directory_iterator(root, directory_options::none, ec) {}
directory_iterator::directory_iterator(const Path &root, directory_options options) {
    std::error_code ec;
    *this = directory_iterator(root, options, ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory", root, ec);
}
directory_iterator::directory_iterator(const Path &root, directory_options options,
                                       std::error_code &ec) {
    ec.clear();
    if (root.empty()) {
        ec = std::make_error_code(std::errc::no_such_file_or_directory);
        return;
    }
    auto state = std::make_shared<State>();
    state->root = root;
    state->options = options;
    WIN32_FIND_DATAW data{};
    Path pattern;
    try {
        pattern = api_path(root / L"*");
    } catch (const filesystem_error &error) {
        ec = error.code();
        return;
    }
    state->find = FindFirstFileW(pattern.c_str(), &data);
    if (state->find == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (skip_denied(options, error))
            return;
        if (error == ERROR_FILE_NOT_FOUND) {
            const auto flags = GetFileAttributesW(api_path(root).c_str());
            if (flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY))
                return;
        }
        ec = std::error_code(int(error), std::system_category());
        return;
    }
    state->ended = false;
    const std::wstring_view name(data.cFileName);
    if (name == L"." || name == L"..")
        state->next(ec);
    else
        state->select(data, ec);
    impl = std::move(state);
}
directory_iterator::reference directory_iterator::operator*() const { return impl->entry; }
directory_iterator::pointer directory_iterator::operator->() const { return &impl->entry; }
directory_iterator &directory_iterator::increment(std::error_code &ec) {
    ec.clear();
    if (impl && !impl->ended)
        impl->next(ec);
    return *this;
}
directory_iterator &directory_iterator::operator++() {
    std::error_code ec;
    const auto root = impl->root;
    increment(ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory", root, ec);
    return *this;
}
bool directory_iterator::operator==(const directory_iterator &other) const {
    const bool ended = !impl || impl->ended;
    const bool other_ended = !other.impl || other.impl->ended;
    return ended || other_ended ? ended == other_ended : impl == other.impl;
}

struct recursive_directory_iterator::State {
    std::vector<directory_iterator> stack;
    directory_options options = directory_options::none;
    bool pending = true;
};
recursive_directory_iterator::recursive_directory_iterator(const Path &root) {
    std::error_code ec;
    *this = recursive_directory_iterator(root, directory_options::none, ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory tree", root, ec);
}
recursive_directory_iterator::recursive_directory_iterator(const Path &root,
                                                           directory_options options,
                                                           std::error_code &ec) {
    ec.clear();
    if (cx::fs::is_symlink(root, ec))
        ec = std::make_error_code(std::errc::too_many_symbolic_link_levels);
    if (ec)
        return;
    auto first = directory_iterator(root, options, ec);
    if (ec || first == directory_iterator())
        return;
    impl = std::make_shared<State>();
    impl->options = options;
    impl->stack.push_back(std::move(first));
}
const directory_entry &recursive_directory_iterator::operator*() const {
    return *impl->stack.back();
}
const directory_entry *recursive_directory_iterator::operator->() const { return &**this; }
recursive_directory_iterator &recursive_directory_iterator::increment(std::error_code &ec) {
    ec.clear();
    if (!impl || impl->stack.empty())
        return *this;
    const auto current = **this;
    const bool descend = std::exchange(impl->pending, true);
    const bool link = cx::fs::is_symlink(current.path(), ec);
    if (!ec && descend && !link && current.is_directory(ec)) {
        auto child = directory_iterator(current.path(), impl->options, ec);
        if (!ec && child != directory_iterator()) {
            impl->stack.push_back(std::move(child));
            return *this;
        }
    }
    while (!ec && !impl->stack.empty()) {
        impl->stack.back().increment(ec);
        if (!ec && impl->stack.back() != directory_iterator())
            return *this;
        impl->stack.pop_back();
    }
    if (ec)
        impl->stack.clear();
    return *this;
}
recursive_directory_iterator &recursive_directory_iterator::operator++() {
    const auto current = impl->stack.back()->path();
    std::error_code ec;
    increment(ec);
    if (ec)
        throw filesystem_error("cannot enumerate directory tree", current, ec);
    return *this;
}
bool recursive_directory_iterator::operator==(const recursive_directory_iterator &other) const {
    const bool ended = !impl || impl->stack.empty();
    const bool other_ended = !other.impl || other.impl->stack.empty();
    return ended || other_ended ? ended == other_ended : impl == other.impl;
}
void recursive_directory_iterator::disable_recursion_pending() {
    impl->pending = false;
}
int recursive_directory_iterator::depth() const { return int(impl->stack.size()) - 1; }
uintmax_t remove_all(const Path &p) {
    if (p.empty())
        return 0;
    if (cx::fs::is_symlink(p)) {
        const auto native = api_path(p);
        auto flags = GetFileAttributesW(native.c_str());
        if (!((flags & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(native.c_str())
                                                 : DeleteFileW(native.c_str())))
            throw filesystem_error("cannot remove reparse point", p,
                                   std::error_code(int(GetLastError()), std::system_category()));
        return 1;
    }
    uintmax_t total = 0;
    if (std::filesystem::is_directory(p))
        for (auto &child : cx::fs::directory_iterator(p))
            total += cx::fs::remove_all(child.path());
    return total + std::filesystem::remove(api_path(p));
}
bool remove(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    if (p.empty()) return false;
    auto native = api_path(p);
    auto flags = GetFileAttributesW(native.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES) {
        auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return false;
        ec = std::error_code(int(error), std::system_category()); return false;
    }
    BOOL ok = (flags & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(native.c_str()) : DeleteFileW(native.c_str());
    if (!ok) ec = std::error_code(int(GetLastError()), std::system_category());
    return ok != FALSE;
}
bool create_directory(const Path &p, std::error_code &ec) noexcept {
    ec.clear(); if (CreateDirectoryW(api_path(p).c_str(), nullptr)) return true;
    auto error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS) return false;
    ec = std::error_code(int(error), std::system_category()); return false;
}
bool create_directories(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    try { if (p.empty() || cx::fs::is_directory(p)) return false;
        auto parent = p.parent_path();
        if (!parent.empty() && !cx::fs::is_directory(parent)) cx::fs::create_directories(parent, ec);
        if (ec) return false;
        return cx::fs::create_directory(p, ec);
    } catch (...) { ec = std::make_error_code(std::errc::io_error); return false; }
}
uintmax_t file_size(const Path &p, std::error_code &ec) noexcept {
    ec.clear(); WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(api_path(p).c_str(), GetFileExInfoStandard, &data)) {
        ec = std::error_code(int(GetLastError()), std::system_category()); return static_cast<uintmax_t>(-1);
    }
    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { ec = std::make_error_code(std::errc::is_a_directory); return static_cast<uintmax_t>(-1); }
    return (uintmax_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}
void rename(const Path &from, const Path &to) {
    std::error_code ec; cx::fs::rename(from, to, ec);
    if (ec) throw filesystem_error("cannot rename", from, to, ec);
}
void rename(const Path &from, const Path &to, std::error_code &ec) noexcept {
    ec.clear();
    if (!MoveFileExW(api_path(from).c_str(), api_path(to).c_str(), MOVEFILE_WRITE_THROUGH))
        ec = std::error_code(int(GetLastError()), std::system_category());
}
uintmax_t remove_all(const Path &p, std::error_code &ec) noexcept {
    ec.clear();
    try {
        return cx::fs::remove_all(p);
    } catch (const filesystem_error &e) {
        ec = e.code();
    } catch (...) {
        ec = std::make_error_code(std::errc::io_error);
    }
    return static_cast<uintmax_t>(-1);
}
void copy(const Path &source, const Path &dest, copy_options options) {
    if (cx::fs::is_symlink(dest))
        throw filesystem_error("refusing to overwrite a reparse point", dest,
                               std::make_error_code(std::errc::too_many_symbolic_link_levels));
    if (cx::fs::is_symlink(source)) {
        if ((options & copy_options::skip_symlinks) != copy_options::none)
            return;
        throw filesystem_error("cannot copy a reparse point", source,
                               std::make_error_code(std::errc::too_many_symbolic_link_levels));
    }
    if (!std::filesystem::is_directory(source) ||
        (options & copy_options::recursive) == copy_options::none) {
        std::filesystem::copy(source, dest, options);
        return;
    }
    std::filesystem::create_directory(dest);
    for (auto &item : cx::fs::directory_iterator(source))
        cx::fs::copy(item.path(), dest / item.path().filename(), options);
}
} // namespace cx::fs
#endif
