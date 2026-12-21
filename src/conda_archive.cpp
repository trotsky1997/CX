// SPDX-License-Identifier: Apache-2.0
#include "conda.hpp"
#include <algorithm>
#include <fstream>

namespace cx {
namespace {
Json metadata_file(const Path &dir, const string &rel, uint64_t limit) {
    auto path = local(dir, rel, "Conda metadata");
    if (!fs::is_regular_file(path) || fs::is_symlink(path) || fs::file_size(path) > limit)
        fail("archive", "missing or oversized Conda metadata " + rel);
    auto data = Json::parse(read(path), nullptr, false);
    if (!data.is_object())
        fail("archive", "invalid Conda metadata " + rel);
    return data;
}

void signature(const Path &file, const string &magic) {
    std::ifstream input(file, std::ios::binary);
    string first(magic.size(), '\0');
    if (!input.read(first.data(), static_cast<std::streamsize>(first.size())) || first != magic)
        fail("archive", "invalid Conda container or compression format");
}

void validate_paths(const Path &dir, const Strings &skipped) {
    if (!fs::exists(dir / "info/paths.json"))
        return;
    auto manifest = metadata_file(dir, "info/paths.json", 64u * 1024 * 1024);
    if (manifest.value("paths_version", 0) != 1 || !manifest.contains("paths") ||
        !manifest.at("paths").is_array() || manifest.at("paths").size() > 250000)
        fail("archive", "invalid Conda package path inventory");
    std::set<string> seen;
    for (const auto &item : manifest.at("paths")) {
        auto rel = item.at("_path").get<string>();
        if (!seen.insert(rel).second)
            fail("integrity", "duplicate Conda path " + rel);
        auto file = local(dir, rel, "Conda package file");
        auto kind = item.value("path_type", "hardlink");
        if (kind == "softlink" && std::binary_search(skipped.begin(), skipped.end(), rel))
            continue;
        if (kind == "directory" && fs::is_directory(file))
            continue;
        if (kind != "hardlink" || !fs::is_regular_file(file))
            fail("integrity", "missing or invalid Conda package file " + rel);
        if (item.contains("size_in_bytes") && item.at("size_in_bytes") != fs::file_size(file))
            fail("integrity", "Conda package file size mismatch for " + rel);
        if (item.contains("sha256") && !item.at("sha256").is_null() &&
            item.at("sha256") != file_hash(file))
            fail("integrity", "Conda package file digest mismatch for " + rel);
        if ((rel.starts_with("include/") || rel.starts_with("Library/include/")) &&
            item.contains("prefix_placeholder") && !item.at("prefix_placeholder").is_null())
            fail("adapter", "Conda header requires prefix relocation: " + rel);
    }
    for (const auto &entry : fs::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file())
            continue;
        auto rel = u8(entry.path().lexically_relative(dir));
        if (!rel.starts_with("info/") && !seen.contains(rel))
            fail("integrity", "unlisted Conda payload file " + rel);
    }
}
} // namespace

void extract_conda(const Path &archive, const Path &dir, Json &record) {
    auto &meta = record.at("conda-forge");
    auto &source = record.at("source");
    auto filename = meta.at("filename").get<string>();
    if (meta.contains("size") && meta.at("size") != fs::file_size(archive))
        fail("integrity", "incorrect Conda archive size");
    Strings skipped;
    if (meta.at("archiveFormat") == "conda") {
        signature(archive, "PK\x03\x04");
        auto outer = dir.parent_path() / "container";
        extract_archive(archive, outer);
        auto description = metadata_file(outer, "metadata.json", 65536);
        if (description.value("conda_pkg_format_version", 0) != 2 || !filename.ends_with(".conda"))
            fail("archive", "expected Conda package format 2");
        auto suffix = filename.substr(0, filename.size() - 6) + ".tar.zst";
        auto pkg = local(outer, "pkg-" + suffix, "Conda payload");
        auto info = local(outer, "info-" + suffix, "Conda inventory");
        if (std::distance(fs::directory_iterator(outer), fs::directory_iterator()) != 3 ||
            !fs::is_regular_file(pkg) || !fs::is_regular_file(info))
            fail("archive", "expected metadata.json and the matching Conda tar streams");
        signature(pkg, "\x28\xb5\x2f\xfd");
        signature(info, "\x28\xb5\x2f\xfd");
        auto details = dir.parent_path() / "metadata";
        extract_archive(info, details);
        if (!fs::is_directory(details / "info") ||
            std::distance(fs::directory_iterator(details), fs::directory_iterator()) != 1)
            fail("archive", "Conda metadata must be confined to info/");
        extract_conda_payload(pkg, dir, skipped);
        if (fs::exists(dir / "info"))
            fail("archive", "Conda payload shadows its metadata");
        fs::rename(details / "info", dir / "info");
        source["infoSha256"] = file_hash(info);
        source["payloadSha256"] = file_hash(pkg);
    } else if (meta.at("archiveFormat") == "tar.bz2" && filename.ends_with(".tar.bz2")) {
        signature(archive, "BZh");
        extract_conda_payload(archive, dir, skipped);
    } else
        fail("archive", "unknown Conda archive format");
    auto index = metadata_file(dir, "info/index.json", 4u * 1024 * 1024);
    for (string field : {"name", "version", "build"})
        if (!index.contains(field) || index.at(field) != meta.at(field))
            fail("integrity", "Conda archive disagrees with channel " + field);
    if (!index.contains("build_number") || index.at("build_number") != meta.at("buildNumber") ||
        (index.contains("subdir") && index.at("subdir") != meta.at("subdir")))
        fail("integrity", "Conda archive build number or subdir differs from its channel");
    if (!index.contains("subdir")) {
        auto platform = index.value("platform", "");
        auto arch = index.value("arch", "");
        auto section = meta.at("subdir").get<string>();
        if (section != "noarch" && (!section.starts_with(platform + "-") ||
                                    (section.ends_with("-64") && arch != "x86_64") ||
                                    (section.ends_with("-aarch64") && arch != "aarch64")))
            fail("integrity", "missing Conda archive target identity");
    }
    std::sort(skipped.begin(), skipped.end());
    source["omittedLibraryLinks"] = skipped;
    source["indexSha256"] = file_hash(dir / "info/index.json");
    validate_paths(dir, skipped);
}
} // namespace cx
