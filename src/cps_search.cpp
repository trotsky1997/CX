// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace cx::cps {
namespace {
namespace fs = std::filesystem;

Error search_error(const string& code, const string& message, const Path& source) {
    return Error{code, message, source};
}

bool safe_name(const string& name) {
    if (name.empty() || name == "." || name == "..") return false;
    return name.find('/') == string::npos && name.find('\\') == string::npos &&
           name.find(':') == string::npos;
}

bool ordinary_directory(const fs::path& p, std::error_code& ec) {
    const auto s = fs::symlink_status(p, ec);
    return !ec && fs::is_directory(s);
}

void add_file(const fs::path& dir, const string& filename,
              std::vector<Path>& out, std::set<string>& seen,
              const Limits& limits, Error& error, bool& failed) {
    const fs::path candidate = dir / filename;
    std::error_code ec;
    const auto status = fs::symlink_status(candidate, ec);
    if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) return;
    if (ec) {
        failed = true;
        error = search_error("io_error", "Unable to inspect CPS candidate", Path(candidate));
        return;
    }
    if (!fs::is_regular_file(status) || candidate.extension() != ".cps") return;
    const string key = candidate.lexically_normal().string();
    if (!seen.insert(key).second) return;
    if (out.size() >= limits.max_packages) {
        failed = true;
        error = search_error("limit_exceeded", "CPS candidate limit exceeded", Path(candidate));
        return;
    }
    out.emplace_back(candidate);
}

std::vector<fs::path> version_dirs(const fs::path& base, std::error_code& ec) {
    std::vector<fs::path> dirs;
    fs::directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end;
    if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) {
        ec.clear();
        return dirs;
    }
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code sec;
        if (fs::is_directory(it->symlink_status(sec)) && !sec) dirs.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end(), [](const fs::path& a, const fs::path& b) {
        return a.filename().string() < b.filename().string();
    });
    return dirs;
}
}

Result<std::vector<Path>> find_candidates(const string& name, const SearchOptions& options,
                                          Limits limits) {
    if (!safe_name(name))
        return std::unexpected(search_error("invalid_name", "Package name is not a single path component", Path{}));
    string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    const std::vector<string> filenames{name + ".cps", lower + ".cps"};
    std::vector<fs::path> dirs;
    auto add = [&](const fs::path& p) { dirs.push_back(p); };
    auto add_versioned = [&](const fs::path& parent, const fs::path& tail) {
        add(parent / name / tail);
        std::error_code ec;
        auto versions = version_dirs(parent / name, ec);
        for (const auto& version : versions) add(version / tail);
    };

    for (const auto& root : options.environment_paths) {
        const fs::path r(root);
        add_versioned(r, "cps");
        add_versioned(r, fs::path{});
    }
    for (const auto& prefix : options.prefixes) {
        const fs::path p(prefix);
        if (options.windows) {
            add(p / (name + "-cps"));
            add(p / name / "cps");
            add(p / "cps" / name);
        }
        for (const auto& libdir : options.libdirs) {
            if (safe_name(libdir)) add(p / libdir / "cps" / name);
        }
        add(p / "share" / "cps" / name);
    }

    std::vector<Path> result;
    std::set<string> seen;
    Error error{};
    bool failed = false;
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!ordinary_directory(dir, ec)) {
            if (ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory) {
                return std::unexpected(search_error("io_error", "Unable to inspect CPS search directory", Path(dir)));
            }
            continue;
        }
        for (const auto& filename : filenames) {
            add_file(dir, filename, result, seen, limits, error, failed);
            if (failed) return std::unexpected(error);
        }
    }
    return result;
}

} // namespace cx::cps
