#include "upstream.hpp"
#include <iostream>
#include "package_registry.hpp"
#include "conda.hpp"
#include <syncstream>
#include <archive.h>
#include <archive_entry.h>
#include "codec.hpp"
#include "digest.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <string_view>
#include <cctype>
namespace cx {
namespace {
constexpr uint64_t max_archive = 512u * 1024 * 1024;
constexpr uint64_t max_expanded = 2ull * 1024 * 1024 * 1024;
string safe_member(string name) {
    while (name.starts_with("./"))
        name.erase(0, 2);
    if (name.ends_with('/'))
        name.pop_back();
    if (name.empty() || name == ".")
        return {};
    if (name.size() > 4096 || name.front() == '/' || name.contains('\\') || name.contains(':') ||
        name.contains("//") ||
        std::ranges::any_of(name, [](unsigned char c) { return c < 32 || c == 127; }))
        fail("archive", "unsafe archive member");
    // Git index scans can cover hundreds of thousands of entries. All path
    // separators and reserved device prefixes are ASCII, so avoid converting
    // every pathname to and from a native filesystem object.
    for (size_t start = 0; start < name.size();) {
        auto stop = name.find('/', start);
        if (stop == string::npos)
            stop = name.size();
        auto key = std::string_view(name).substr(start, stop - start);
        auto is = [](std::string_view text, std::string_view word) {
            return text.size() == word.size() &&
                   std::equal(text.begin(), text.end(), word.begin(), [](unsigned char a, char b) {
                       return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b;
                   });
        };
        if (key.empty() || key == "." || key == ".." || is(key, ".git") || is(key, ".cx") ||
            key.ends_with('.') || key.ends_with(' '))
            fail("archive", "unsafe archive component: " + name);
#ifdef _WIN32
        auto device = key.substr(0, key.find('.'));
        while (device.ends_with(' '))
            device.remove_suffix(1);
        auto port = device.substr(0, 3), number = device.substr(port.size());
        if (key.find_first_of("<>\"|?*") != std::string_view::npos || is(device, "con") ||
            is(device, "prn") || is(device, "aux") || is(device, "nul") || is(device, "conin$") ||
            is(device, "conout$") ||
            ((is(port, "com") || is(port, "lpt")) &&
             ((number.size() == 1 && number.front() >= '0' && number.front() <= '9') ||
              number == "\xc2\xb9" || number == "\xc2\xb2" || number == "\xc2\xb3")))
            fail("archive", "reserved path in archive");
#endif
        start = stop + 1;
    }
    return name;
}
} // namespace
static void read_archive(const Path &file, const Path &dir, bool git, GitDocuments *documents,
                         const string &prefix, Strings *omitted_sonames = nullptr) {
    if (!fs::is_regular_file(file) || fs::file_size(file) > max_archive)
        fail("archive", "invalid archive or exceeds 512 MiB");
    if (!documents && !fs::create_directory(dir))
        fail("archive", "destination must be new");
    std::unique_ptr<archive, decltype(&archive_read_free)> input(archive_read_new(),
                                                                 archive_read_free);
    auto a = input.get();
    if (!a)
        fail("archive", "unable to initialize libarchive");
    archive_read_support_format_tar(a);
    if (!git) {
        archive_read_support_format_zip(a);
        archive_read_support_filter_gzip(a);
        archive_read_support_filter_bzip2(a);
        archive_read_support_filter_xz(a);
        archive_read_support_filter_zstd(a);
    }
    auto error = [&]() {
        const char *why = archive_error_string(a);
        fail("archive", why ? why : "invalid archive");
    };
#ifdef _WIN32
    if (archive_read_open_filename_w(a, file.c_str(), 65536) != ARCHIVE_OK)
        error();
#else
    if (archive_read_open_filename(a, file.c_str(), 65536) != ARCHIVE_OK)
        error();
#endif
    uint64_t expanded = 0, entries = 0;
    std::array<char, 65536> buf{};
    for (;;) {
        archive_entry *e = nullptr;
        auto rc = archive_read_next_header(a, &e);
        if (rc == ARCHIVE_EOF)
            break;
        if (rc != ARCHIVE_OK || !e)
            error();
        if (++entries > 250000)
            fail("archive", "archive exceeds 250000 entries");
        auto name = archive_entry_pathname_utf8(e);
        if (!name)
            name = archive_entry_pathname(e);
        if (!name)
            fail("archive", "invalid member name");
        auto rel = safe_member(name);
        auto type = archive_entry_filetype(e);
        if (archive_entry_hardlink(e) || archive_entry_symlink(e) ||
            (type != AE_IFREG && type != AE_IFDIR)) {
            // Some Conda packages ship versioned Unix library aliases. They are
            // never created, followed or linked. Keep their names for auditing.
            if (omitted_sonames && type == AE_IFLNK && !archive_entry_hardlink(e) &&
                rel.starts_with("lib/") && rel.find('/', 4) == string::npos &&
                (rel.contains(".so") || rel.ends_with(".dylib")) && archive_entry_symlink(e)) {
                auto leaf = safe_member(archive_entry_symlink(e));
                if (!leaf.empty() && !leaf.contains('/')) {
                    omitted_sonames->push_back(rel);
                    archive_read_data_skip(a);
                    continue;
                }
            }
            if (git && type == AE_IFLNK) {
                archive_read_data_skip(a);
                continue;
            }
            fail("archive", "links and special files are not permitted: " + rel);
        }
        if (rel.empty()) {
            if (type != AE_IFDIR)
                fail("archive", "empty member path");
            continue;
        }
        if (documents) {
            if (type == AE_IFDIR)
                continue;
            auto size = archive_entry_size(e);
            if (size < 0 || uint64_t(size) > max_archive - expanded ||
                archive_entry_sparse_count(e))
                fail("archive", "invalid Git archive member length");
            expanded += uint64_t(size);
            if (!rel.starts_with(prefix))
                continue;
            auto key = rel.substr(prefix.size());
            if (key.empty())
                fail("archive", "empty Git document path");
            // Native CX projects and shared indexes are materialized separately.
            // Adapter metadata and embedded archives stay in memory.
            if (key != "cx-registry.toml" && key != "cx.toml" && key != "index.json" &&
                key != "modules.json" && !key.starts_with("versions/") &&
                !key.starts_with("ports/") && !key.starts_with("git-trees/") &&
                !key.starts_with("modules/") && !key.starts_with("packages/") &&
                !key.starts_with("recipes/") && !key.starts_with("archives/") &&
                !catalog_member(key))
                continue;
            auto [item, inserted] = documents->try_emplace(key);
            if (!inserted)
                fail("archive", "duplicate archive path: " + rel);
            auto &data = item->second;
            data.resize(static_cast<size_t>(size));
            size_t used = 0;
            while (used < data.size()) {
                auto n = archive_read_data(a, data.data() + used, data.size() - used);
                if (n <= 0)
                    error();
                used += static_cast<size_t>(n);
            }
            continue;
        }
        Path out = dir / path(rel);
        if (type == AE_IFDIR) {
            fs::create_directories(out);
            continue;
        }
        if (archive_entry_size(e) < 0 || uint64_t(archive_entry_size(e)) > max_expanded - expanded)
            fail("archive", "archive expansion exceeds 2 GiB");
        fs::create_directories(out.parent_path());
        if (fs::exists(out))
            fail("archive", "duplicate archive path: " + rel);
        std::ofstream stream(out, std::ios::binary | std::ios::out);
        if (!stream)
            fail("archive", "cannot write " + rel);
        for (;;) {
            auto n = archive_read_data(a, buf.data(), buf.size());
            if (n < 0)
                error();
            if (n == 0)
                break;
            expanded += uint64_t(n);
            if (expanded > max_expanded)
                fail("archive", "archive expansion exceeds 2 GiB");
            stream.write(buf.data(), n);
        }
        stream.close();
        if (!stream)
            fail("archive", "failed writing " + rel);
    }
    if (!entries || archive_read_close(a) != ARCHIVE_OK)
        error();
}
void extract_archive(const Path &file, const Path &dir, bool git) {
    read_archive(file, dir, git, nullptr, {});
}
void extract_conda_payload(const Path &file, const Path &dir, Strings &skipped) {
    read_archive(file, dir, false, nullptr, {}, &skipped);
}
GitDocuments index_git_archive(const Path &file, const string &prefix) {
    GitDocuments docs;
    read_archive(file, {}, true, &docs, prefix);
    return docs;
}
void verify_integrity(const Path &file, const string &integrity) {
    if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > max_archive)
        fail("integrity", "expected an ordinary file of at most 512 MiB");
    auto separator = integrity.find_first_of(":-");
    auto algo = integrity.substr(0, separator);
    if (separator != 6 || integrity.size() <= 7 ||
        (algo != "sha256" && algo != "sha384" && algo != "sha512"))
        fail("integrity", "a SHA-256, SHA-384 or SHA-512 checksum is required");
    auto digest = file_digest(file, algo == "sha256"   ? Digest::sha256
                                    : algo == "sha384" ? Digest::sha384
                                                       : Digest::sha512);
    auto encoded = integrity[separator] == '-';
    string expected = integrity.substr(separator + 1);
    if (!encoded) {
        for (auto &c : expected)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    string actual = encoded ? base64(digest) : hex_bytes(digest);
    if (actual != expected)
        fail("integrity",
             "archive or patch checksum mismatch, expected " + integrity + ", received " + actual);
}
void download(const Strings &urls, const Path &to, const string &integrity) {
    Strings issues;
    string mismatch;
    if (urls.empty() || urls.size() > 16)
        fail("source", "expected between 1 and 16 HTTPS download locations");
    for (const auto &url : urls) {
        if (!url.starts_with("https://") || url.size() > 4096 ||
            url.substr(8, url.find('/', 8) - 8).contains('@') ||
            std::ranges::any_of(url,
                                [](unsigned char c) { return c <= 32 || c == 127 || c == '\\'; }))
            fail("source", "invalid source URL, use HTTPS with no embedded credentials");
        auto r = run_process(tool("curl"),
                             {"--disable",
                              "--globoff",
                              "--fail",
                              "--silent",
                              "--show-error",
                              "--location",
                              "--max-redirs",
                              "5",
                              "--proto",
                              "=https",
                              "--proto-redir",
                              "=https",
                              "--retry",
                              "2",
                              "--retry-max-time",
                              "60",
                              "--connect-timeout",
                              "12",
                              "--max-time",
                              "180",
                              "--max-filesize",
                              std::to_string(max_archive),
                              "--output",
                              u8(to),
                              "--url",
                              url},
                             to.parent_path());
        auto label = url.substr(0, url.find('?'));
        if (!r.status && fs::is_regular_file(to)) {
            // An HTTPS mirror can return a 200 response with the wrong
            // bytes. Only another declared mirror with the *same* digest
            // can satisfy the request. The caller verifies the final file.
            if (integrity.empty() || urls.size() == 1)
                return;
            try {
                verify_integrity(to, integrity);
                return;
            } catch (const internal::Failure &e) {
                if (e.code != "integrity")
                    throw;
                mismatch = e.what();
                issues.push_back(label + " (integrity)");
                std::osyncstream(std::cerr) << "  Rejected  " << label << " (integrity)\n";
                continue;
            }
        }
        issues.push_back(label + " (curl " + std::to_string(r.status) + ")");
    }
    if (!mismatch.empty())
        fail("integrity", mismatch + ". No verified mirror among " + join(issues, ", "));
    fail("source", "cannot fetch " + join(issues, ", "));
}
} // namespace cx
