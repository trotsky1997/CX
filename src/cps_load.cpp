// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace cx::cps {
namespace {

Error load_error(const Path& path, string code, string message) {
    return Error{std::move(code), std::move(message), path};
}

Result<Json> read_document(const Path& path, std::size_t limit) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec)
        return std::unexpected(load_error(path, "io", "descriptor is not a regular file"));

    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return std::unexpected(load_error(path, "io", "cannot determine descriptor size"));
    if (size > limit)
        return std::unexpected(load_error(path, "limit", "aggregate descriptor byte limit exceeded"));

    std::ifstream input(path, std::ios::binary);
    if (!input) return std::unexpected(load_error(path, "io", "cannot open descriptor"));
    std::string data(static_cast<std::size_t>(size), '\0');
    if (size != 0) {
        input.read(data.data(), static_cast<std::streamsize>(data.size()));
        if (!input || input.gcount() != static_cast<std::streamsize>(data.size()))
            return std::unexpected(load_error(path, "io", "cannot read complete descriptor"));
    }
    try {
        return Json::parse(data);
    } catch (const std::exception& e) {
        return std::unexpected(load_error(path, "json", e.what()));
    }
}

bool supplemental_name(std::string_view name, std::string_view base, bool windows) {
    const std::string ext = ".cps";
    if (name.size() <= base.size() + ext.size() ||
        name.substr(name.size() - ext.size()) != ext || name.substr(0, base.size()) != base)
        return false;
    const auto middle = name.substr(base.size(), name.size() - base.size() - ext.size());
    if (middle.empty()) return false;
    if (middle.front() == '-' || middle.front() == '@') return true;
    if (middle.front() == ':' && !windows) return true;
    // Combined appendix/configuration spellings, e.g. base-appendix@debug.cps.
    if ((middle.front() == '-' || middle.front() == '@') &&
        middle.find('@', 1) != std::string_view::npos) return true;
    return false;
}

} // namespace

Result<Package> load_package(const Path& descriptor, Limits limits) {
    auto base = read_document(descriptor, limits.max_bytes);
    if (!base) return std::unexpected(base.error());

    std::vector<std::pair<Path, Json>> supplements;
    std::size_t total_bytes = std::filesystem::file_size(descriptor);
    const auto directory = descriptor.parent_path().empty() ? Path(".") : descriptor.parent_path();
    const auto stem = descriptor.stem().string();
    const bool windows =
#ifdef _WIN32
        true;
#else
        false;
#endif

    std::error_code ec;
    std::filesystem::directory_iterator it(directory, ec), end;
    if (ec) return std::unexpected(load_error(descriptor, "io", "cannot scan descriptor directory"));
    std::vector<Path> paths;
    for (; it != end; it.increment(ec)) {
        if (ec) return std::unexpected(load_error(descriptor, "io", "cannot scan descriptor directory"));
        const Path candidate = it->path();
        if (candidate == descriptor) continue;
        if (supplemental_name(candidate.filename().string(), stem, windows)) paths.push_back(candidate);
    }
    std::sort(paths.begin(), paths.end(), [](const Path& a, const Path& b) {
        return a.filename().generic_string() < b.filename().generic_string();
    });
    if (paths.size() > limits.max_packages)
        return std::unexpected(load_error(descriptor, "limit", "aggregate descriptor file limit exceeded"));

    for (const auto& path : paths) {
        std::error_code size_error;
        const auto size = std::filesystem::file_size(path, size_error);
        if (size_error) return std::unexpected(load_error(path, "io", "cannot determine descriptor size"));
        if (size > limits.max_bytes - std::min(total_bytes, limits.max_bytes))
            return std::unexpected(load_error(path, "limit", "aggregate descriptor byte limit exceeded"));
        total_bytes += static_cast<std::size_t>(size);
        auto document = read_document(path, limits.max_bytes);
        if (!document) return std::unexpected(document.error());
        supplements.emplace_back(path, std::move(*document));
    }

    auto merged = merge_documents(*base, supplements, limits);
    if (!merged) return std::unexpected(merged.error());
    return parse_package(*merged, descriptor, limits);
}

} // namespace cx::cps
