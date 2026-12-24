#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/fs/operations.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>
#include <system_error>
#include <vector>
#endif

namespace cx::fs {

enum class GlobErrorCode : std::uint8_t {
    invalid_pattern,
    rooted_pattern,
    invalid_segment,
    pattern_too_large,
    work_limit,
    match_limit,
    invalid_native_encoding,
    walk_error,
};

struct GlobOptions {
    std::size_t max_depth = 64;
    std::size_t max_entries = 100000;
    std::size_t max_matches = 10000;
    // Bounds the product of pattern segments and visited entries in addition
    // to the independently bounded walker and pattern size.
    std::size_t max_work = 10000000;
};

// Path-free error metadata. pattern_position() is a byte offset for pattern
// errors and the offending native segment index for native-encoding errors.
class GlobError {
    GlobErrorCode code_;
    std::size_t position_;
    bool has_position_;
    FsError fs_error_;
    bool has_fs_error_;

  public:
    explicit GlobError(GlobErrorCode code, std::size_t position = 0,
                       bool has_position = false) noexcept
        : code_(code), position_(position), has_position_(has_position),
          fs_error_(FsErrorCode::native_error, FsOperation::none), has_fs_error_(false) {}
    explicit GlobError(FsError error) noexcept
        : code_(GlobErrorCode::walk_error), position_(0), has_position_(false),
          fs_error_(error), has_fs_error_(true) {}
    [[nodiscard]] constexpr GlobErrorCode code_id() const noexcept { return code_; }
    [[nodiscard]] constexpr bool has_position() const noexcept { return has_position_; }
    [[nodiscard]] constexpr std::size_t pattern_position() const noexcept { return position_; }
    [[nodiscard]] constexpr bool has_fs_error() const noexcept { return has_fs_error_; }
    [[nodiscard]] const FsError &fs_error() const noexcept { return fs_error_; }
};

namespace glob_detail {
struct Segment { std::string_view text; std::size_t offset; bool recursive; };

inline bool scalar_match(std::string_view pattern, std::string_view name) noexcept {
    // Two-row dynamic programming over Unicode scalar boundaries. '*' may
    // absorb any number of scalars; '?' consumes exactly one scalar.
    std::vector<unsigned char> row(name.size() + 1), next(name.size() + 1);
    row[0] = 1;
    for (std::size_t p = 0; p < pattern.size();) {
        const unsigned char c = static_cast<unsigned char>(pattern[p]);
        const std::size_t pn = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        std::fill(next.begin(), next.end(), 0);
        if (c == '*') {
            next[0] = row[0];
            for (std::size_t n = 1; n <= name.size(); ++n)
                next[n] = static_cast<unsigned char>(row[n] || next[n - 1]);
        } else {
            for (std::size_t n = 0; n < name.size();) {
                const unsigned char b = static_cast<unsigned char>(name[n]);
                const std::size_t nn = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
                if (row[n] && (c == '?' || (pn == nn && pattern.substr(p, pn) == name.substr(n, nn))))
                    next[n + nn] = 1;
                n += nn;
            }
        }
        row.swap(next);
        p += pn;
    }
    return row[name.size()] != 0;
}

inline bool path_match(const std::vector<Segment> &pattern,
                       const std::vector<std::string_view> &names) {
    std::vector<unsigned char> row(names.size() + 1), next(names.size() + 1);
    row[0] = 1;
    for (const auto &part : pattern) {
        std::fill(next.begin(), next.end(), 0);
        if (part.recursive) {
            next[0] = row[0];
            for (std::size_t i = 1; i <= names.size(); ++i)
                next[i] = static_cast<unsigned char>(row[i] || next[i - 1]);
        } else {
            for (std::size_t i = 0; i < names.size(); ++i)
                if (row[i] && scalar_match(part.text, names[i])) next[i + 1] = 1;
        }
        row.swap(next);
    }
    return row[names.size()] != 0;
}
} // namespace glob_detail

// Matches relative UTF-8 '/' separated paths. '*' and '?' operate within a
// segment; '?' consumes one Unicode scalar. A whole '**' segment matches zero
// or more directory segments. Results are sorted by native spelling. Traversal
// is live, bounded, and does not descend through directory symlinks.
[[nodiscard]] inline Result<std::vector<Path>, GlobError>
glob(const Path &root, TextView relative_pattern, GlobOptions options = {}) {
    const std::string_view raw = relative_pattern.utf8();
    constexpr std::size_t pattern_limit = 4096;
    if (raw.size() > pattern_limit)
        return std::unexpected(GlobError(GlobErrorCode::pattern_too_large, pattern_limit, true));
    if (options.max_work == 0 || options.max_depth == 0 || options.max_entries == 0)
        return std::unexpected(GlobError(GlobErrorCode::work_limit));
    if (raw.empty() || raw.front() == '/' || raw.front() == '\\' ||
        (raw.size() >= 2 && ((raw[0] >= 'A' && raw[0] <= 'Z') ||
                            (raw[0] >= 'a' && raw[0] <= 'z')) && raw[1] == ':'))
        return std::unexpected(GlobError(GlobErrorCode::rooted_pattern, 0, true));

    std::vector<glob_detail::Segment> pattern;
    for (std::size_t start = 0; start <= raw.size();) {
        const std::size_t end = raw.find('/', start);
        const std::size_t stop = end == std::string_view::npos ? raw.size() : end;
        const auto item = raw.substr(start, stop - start);
        if (item.empty() || item == "." || item == ".." || item.find('\\') != std::string_view::npos)
            return std::unexpected(GlobError(GlobErrorCode::invalid_segment, start, true));
        pattern.push_back({item, start, item == "**"});
        if (end == std::string_view::npos) break;
        start = end + 1;
    }

    WalkOptions walk_options{true, options.max_depth, options.max_entries};
    auto walked = walk(root, walk_options);
    if (!walked) return std::unexpected(GlobError(walked.error()));
    std::vector<Path> matches;
    std::size_t work = 0;
    for (;;) {
        auto item = walked->next();
        if (!item) return std::unexpected(GlobError(item.error()));
        if (!*item) break;
        if (++work > options.max_work / pattern.size())
            return std::unexpected(GlobError(GlobErrorCode::work_limit));
        const auto &entry = **item;
        auto relative_native = entry.path.native().lexically_relative(root.native());
        auto relative = Path::native(std::move(relative_native));
        if (!relative) return std::unexpected(GlobError(GlobErrorCode::invalid_native_encoding));
        auto text = relative->to_text();
        if (!text) return std::unexpected(GlobError(GlobErrorCode::invalid_native_encoding,
                                                     entry.depth, true));
        std::vector<std::string_view> names;
        const std::string_view spelling = text->utf8();
        for (std::size_t start = 0; start < spelling.size();) {
            const std::size_t end = spelling.find('/', start);
            const std::size_t stop = end == std::string_view::npos ? spelling.size() : end;
            names.push_back(spelling.substr(start, stop - start));
            if (end == std::string_view::npos) break;
            start = end + 1;
        }
        if (glob_detail::path_match(pattern, names)) {
            if (matches.size() >= options.max_matches)
                return std::unexpected(GlobError(GlobErrorCode::match_limit));
            matches.push_back(entry.path);
        }
    }
    std::sort(matches.begin(), matches.end(), [](const Path &a, const Path &b) {
        return a.native().native() < b.native().native();
    });
    return matches;
}

} // namespace cx::fs
