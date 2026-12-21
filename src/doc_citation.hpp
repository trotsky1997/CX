// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "doc_reference.hpp"

namespace cx::reference::citation {
inline string uri(const Path &file) {
    static constexpr char digits[] = "0123456789ABCDEF";
    auto value = u8(fs::absolute(file).lexically_normal());
    string result = value.starts_with("//") ? "file:" : value.starts_with('/') ? "file://" : "file:///";
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~')
            result += static_cast<char>(c);
        else {
            result += '%';
            result += digits[c >> 4];
            result += digits[c & 15];
        }
    }
    return result;
}

inline Json position(const Path &file, const Json &source) {
    Json jump = {{"kind", "file"}, {"uri", uri(file)}};
    for (auto key : {"line", "column", "endLine"})
        if (source.value(key, 0) > 0)
            jump[key] = source.at(key);
    return jump;
}

// Only inspect bounded local paths. An API file can be copied from another
// machine or queried without its source tree. Do not follow its paths outside
// this project or infer validity from timestamps.
class Snapshots {
    struct File {
        Path path;
        string digest;
        bool mentioned = false;
        bool missing = false;
    };
    Index &index;
    std::map<string, File> files;
    size_t bytes = 0;
    string index_uri, html_uri, html;

    File inspect(const string &label) {
        if (label.empty() || label.size() > 1024 || label.contains('\0'))
            return {};
        auto relative = path(label);
        if (relative.has_root_path() || relative.lexically_normal() != relative)
            return {};
        auto file = index.root;
        std::error_code ec;
        // The Windows filesystem adapter recognizes directory junctions in
        // addition to symlinks. Check each component before following it.
        for (const auto &part : relative) {
            if (part == "." || part == "..")
                return {};
            file /= part;
            if (fs::is_symlink(file, ec) || ec)
                return {{}, {}, false, ec == std::errc::no_such_file_or_directory};
        }
        if (!fs::is_regular_file(file, ec))
            return {{}, {}, false, !ec || ec == std::errc::no_such_file_or_directory};
        auto size = fs::file_size(file, ec);
        if (ec || size > 4u * 1024 * 1024 || bytes + size > 96u * 1024 * 1024)
            return {};
        bytes += size;
        auto body = read(file);
        auto token = index.query.leaf.starts_with("operator") ? "operator" : index.query.leaf;
        return {file, hash(body), body.contains(token), false};
    }

  public:
    Snapshots(Index &index, const Path &api) : index(index), index_uri(uri(api)) {
        auto page = api.parent_path() / "index.html";
        std::error_code ec;
        if (fs::is_regular_file(page, ec) && !fs::is_symlink(page, ec) &&
            fs::file_size(page, ec) <= 4u * 1024 * 1024 && !ec) {
            html = read(page);
            html_uri = uri(page);
        }
    }

    bool attach(Json &origin, const string &label, const string &expected, bool supplied) {
        origin["indexUri"] = index_uri;
        auto anchor = text(origin, "anchor");
        if (!anchor.empty() && anchor.size() <= 128 &&
            anchor.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                     "0123456789_-.:") == string::npos &&
            html.contains("id=\"" + anchor + "\""))
            origin["htmlUri"] = html_uri + "#" + anchor;

        auto [it, inserted] = files.try_emplace(label);
        if (inserted)
            it->second = inspect(label);
        const auto &file = it->second;
        if (!expected.empty())
            origin["sourceSha256"] = expected;
        if (!file.digest.empty())
            origin["currentSha256"] = file.digest;
        string state = "unverified";
        if (!expected.empty()) {
            if (file.digest.empty())
                state = file.missing ? "missing" : "unavailable";
            else
                state = expected == file.digest ? "matching" : "modified";
        } else if (!file.digest.empty() && !file.mentioned)
            state = "not-located";
        origin["sourceStatus"] = state;
        if (state == "modified" || state == "missing" || state == "not-located") {
            bool keep = supplied || index.request.source == "api";
            index.note("reference-stale", string(keep ? "Historical API entry for " :
                                                        "Skipped outdated API entry for ") +
                                            label + " (" + state + ")");
            return keep;
        }
        if (!file.digest.empty() && state == "matching")
            origin["jump"] = position(file.path, origin);
        return true;
    }
};
} // namespace cx::reference::citation
