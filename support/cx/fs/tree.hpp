#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include "copy.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#endif

namespace cx::fs {

enum class TreeCopyFailure : std::uint8_t {
    source_status,
    destination_status,
    overlap,
    depth_limit,
    entry_limit,
    file_size_limit,
    total_size_limit,
    unsupported_entry,
    create_directory,
    copy_file,
    enumerate,
};

struct TreeCopyLimits {
    // Depth zero is the source root. Immediate children have depth one.
    std::size_t max_depth = 64;
    std::size_t max_entries = 100000;
    std::uintmax_t max_file_bytes = 1ull << 30;
    std::uintmax_t max_total_bytes = 1ull << 32;
};

struct TreeCopyReport {
    std::size_t entries_copied = 0;
    std::size_t directories_created = 0;
    std::size_t files_copied = 0;
    std::uintmax_t bytes_copied = 0;
};

struct TreeCopyError {
    TreeCopyFailure reason;
    TreeCopyReport progress{};
    std::optional<std::filesystem::filesystem_error> filesystemCause;
    std::optional<FileCopyError> fileCause;
    std::optional<std::size_t> offending_depth;
    std::optional<std::uintmax_t> observed_size;

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (reason) {
        case TreeCopyFailure::source_status: return "cx.fs.tree.source_status";
        case TreeCopyFailure::destination_status: return "cx.fs.tree.destination_status";
        case TreeCopyFailure::overlap: return "cx.fs.tree.overlap";
        case TreeCopyFailure::depth_limit: return "cx.fs.tree.depth_limit";
        case TreeCopyFailure::entry_limit: return "cx.fs.tree.entry_limit";
        case TreeCopyFailure::file_size_limit: return "cx.fs.tree.file_size_limit";
        case TreeCopyFailure::total_size_limit: return "cx.fs.tree.total_size_limit";
        case TreeCopyFailure::unsupported_entry: return "cx.fs.tree.unsupported_entry";
        case TreeCopyFailure::create_directory: return "cx.fs.tree.create_directory";
        case TreeCopyFailure::copy_file: return "cx.fs.tree.copy_file";
        case TreeCopyFailure::enumerate: return "cx.fs.tree.enumerate";
        }
        return "cx.fs.tree.unknown";
    }
};

// Recursively copies ordinary directories and regular files in deterministic
// native filename order. Existing destinations are never overwritten. Symlinks
// and (on Windows) reparse points are rejected. Failure reports retain completed
// progress; the operation is not transactional and never removes source data.
[[nodiscard]] Result<TreeCopyReport, TreeCopyError>
copy_tree(const Path &source, const Path &destination, TreeCopyLimits limits = {});

} // namespace cx::fs
