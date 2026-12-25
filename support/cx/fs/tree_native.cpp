// SPDX-License-Identifier: Apache-2.0
#include "tree.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace cx::fs {
namespace {
namespace native_fs = std::filesystem;

struct EntryInfo {
    native_fs::file_status status;
    native_fs::file_type type;
};

#ifdef _WIN32
[[nodiscard]] bool is_reparse_point(const native_fs::path &p) noexcept {
    // SAFETY: path is a live NUL-terminated native UTF-16 filesystem path; the
    // returned attribute value is used only to reject reparse traversal.
    const DWORD attributes = ::GetFileAttributesW(p.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}
#endif

[[nodiscard]] TreeCopyError error(TreeCopyFailure why, const TreeCopyReport &progress) {
    TreeCopyError e{why};
    e.progress = progress;
    return e;
}

[[nodiscard]] bool within_lexical(const native_fs::path &parent,
                                  const native_fs::path &candidate) {
    auto a = parent.lexically_normal();
    auto b = candidate.lexically_normal();
    auto ai = a.begin();
    auto bi = b.begin();
    for (; ai != a.end() && bi != b.end(); ++ai, ++bi)
        if (*ai != *bi) return false;
    return ai == a.end();
}

[[nodiscard]] bool checked_add(std::uintmax_t a, std::uintmax_t b,
                               std::uintmax_t &out) noexcept {
    if (b > std::numeric_limits<std::uintmax_t>::max() - a) return false;
    out = a + b;
    return true;
}

} // namespace

Result<TreeCopyReport, TreeCopyError>
copy_tree(const Path &source, const Path &destination, TreeCopyLimits limits) {
    TreeCopyReport report{};
    std::error_code ec;
    const auto src = native_fs::canonical(source.native(), ec);
    if (ec) {
        auto e = error(TreeCopyFailure::source_status, report);
        e.filesystemCause.emplace("canonical source", source.native(), ec);
        return std::unexpected(std::move(e));
    }
    const auto src_status = native_fs::symlink_status(src, ec);
    if (ec || src_status.type() != native_fs::file_type::directory) {
        auto e = error(TreeCopyFailure::source_status, report);
        if (ec) e.filesystemCause.emplace("inspect source", src, ec);
        return std::unexpected(std::move(e));
    }
#ifdef _WIN32
    if (is_reparse_point(src)) return std::unexpected(error(TreeCopyFailure::unsupported_entry, report));
#endif

    const auto dst_abs = native_fs::absolute(destination.native(), ec).lexically_normal();
    if (ec) {
        auto e = error(TreeCopyFailure::destination_status, report);
        e.filesystemCause.emplace("resolve destination", destination.native(), ec);
        return std::unexpected(std::move(e));
    }
    const auto src_norm = src.lexically_normal();
    if (within_lexical(src_norm, dst_abs) || within_lexical(dst_abs, src_norm))
        return std::unexpected(error(TreeCopyFailure::overlap, report));

    const auto dst_status = native_fs::symlink_status(dst_abs, ec);
    if (!ec && dst_status.type() != native_fs::file_type::not_found) {
        auto e = error(TreeCopyFailure::destination_status, report);
        e.filesystemCause.emplace("destination exists", dst_abs, std::make_error_code(std::errc::file_exists));
        return std::unexpected(std::move(e));
    }
    if (ec && ec != std::errc::no_such_file_or_directory) {
        auto e = error(TreeCopyFailure::destination_status, report);
        e.filesystemCause.emplace("inspect destination", dst_abs, ec);
        return std::unexpected(std::move(e));
    }
    ec.clear();

    struct Work { native_fs::path from; native_fs::path to; std::size_t depth; };
    std::vector<Work> pending;
    pending.push_back({src, dst_abs, 0});
    while (!pending.empty()) {
        Work item = std::move(pending.back());
        pending.pop_back();
        if (item.depth > limits.max_depth) {
            auto e = error(TreeCopyFailure::depth_limit, report); e.offending_depth = item.depth;
            return std::unexpected(std::move(e));
        }
        if (item.depth == 0) {
            if (!native_fs::create_directory(item.to, ec) || ec) {
                auto e = error(TreeCopyFailure::create_directory, report);
                e.filesystemCause.emplace("create destination root", item.to, ec ? ec : std::make_error_code(std::errc::file_exists));
                return std::unexpected(std::move(e));
            }
            ++report.directories_created;
        }
        std::vector<native_fs::directory_entry> children;
        native_fs::directory_iterator it(item.from, native_fs::directory_options::none, ec), end;
        if (ec) {
            auto e = error(TreeCopyFailure::enumerate, report); e.filesystemCause.emplace("enumerate directory", item.from, ec);
            return std::unexpected(std::move(e));
        }
        for (; it != end; it.increment(ec)) {
            if (ec) {
                auto e = error(TreeCopyFailure::enumerate, report); e.filesystemCause.emplace("advance directory iterator", item.from, ec);
                return std::unexpected(std::move(e));
            }
            children.push_back(*it);
        }
        std::sort(children.begin(), children.end(), [](const auto &a, const auto &b) {
            return a.path().filename().native() < b.path().filename().native();
        });
        std::vector<Work> subdirs;
        for (const auto &child : children) {
            if (report.entries_copied >= limits.max_entries)
                return std::unexpected(error(TreeCopyFailure::entry_limit, report));
            const auto child_path = child.path();
            const auto child_depth = item.depth + 1;
            const auto status = native_fs::symlink_status(child_path, ec);
            if (ec) {
                auto e = error(TreeCopyFailure::source_status, report); e.filesystemCause.emplace("inspect entry", child_path, ec);
                return std::unexpected(std::move(e));
            }
#ifdef _WIN32
            if (is_reparse_point(child_path))
                return std::unexpected(error(TreeCopyFailure::unsupported_entry, report));
#endif
            const auto target = item.to / child_path.filename();
            if (status.type() == native_fs::file_type::directory) {
                if (child_depth > limits.max_depth) {
                    auto e = error(TreeCopyFailure::depth_limit, report); e.offending_depth = child_depth;
                    return std::unexpected(std::move(e));
                }
                if (!native_fs::create_directory(target, ec) || ec) {
                    auto e = error(TreeCopyFailure::create_directory, report);
                    e.filesystemCause.emplace("create directory", target, ec ? ec : std::make_error_code(std::errc::file_exists));
                    return std::unexpected(std::move(e));
                }
                ++report.entries_copied; ++report.directories_created;
                subdirs.push_back({child_path, target, child_depth});
            } else if (status.type() == native_fs::file_type::regular) {
                const auto size = native_fs::file_size(child_path, ec);
                if (ec) {
                    auto e = error(TreeCopyFailure::source_status, report); e.filesystemCause.emplace("query file size", child_path, ec);
                    return std::unexpected(std::move(e));
                }
                if (size > limits.max_file_bytes) {
                    auto e = error(TreeCopyFailure::file_size_limit, report); e.observed_size = size;
                    return std::unexpected(std::move(e));
                }
                std::uintmax_t total = 0;
                if (!checked_add(report.bytes_copied, size, total) || total > limits.max_total_bytes) {
                    auto e = error(TreeCopyFailure::total_size_limit, report); e.observed_size = size;
                    return std::unexpected(std::move(e));
                }
                auto from = Path::native(child_path);
                auto to = Path::native(target);
                if (!from || !to) {
                    // Native filesystem traversal owns these paths. Preserve
                    // the checked Path boundary if a conversion is refused.
                    return std::unexpected(error(TreeCopyFailure::unsupported_entry, report));
                }
                auto copied = cx::fs::copy_file(*from, *to);
                if (!copied) {
                    auto e = error(TreeCopyFailure::copy_file, report); e.fileCause = std::move(copied.error());
                    return std::unexpected(std::move(e));
                }
                report.bytes_copied = total; ++report.entries_copied; ++report.files_copied;
            } else {
                return std::unexpected(error(TreeCopyFailure::unsupported_entry, report));
            }
        }
        for (auto rit = subdirs.rbegin(); rit != subdirs.rend(); ++rit) pending.push_back(std::move(*rit));
    }
    return report;
}

} // namespace cx::fs
