// SPDX-License-Identifier: Apache-2.0
#include "migration_install.hpp"
#include "migration_ir.hpp"
#include "migration_json.hpp"
#include "migration_path.hpp"
#include "digest.hpp"
#include "../support/cx/core/text.hpp"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cx::migration {
namespace {
constexpr size_t max_entries = 50000, max_details = 2000;
constexpr uint64_t mib = 1u << 20;
[[noreturn]] void invalid(const string &message) { fail("migration-install", message); }

// Do not send untrusted paths to a shell or treat them as CMake lists.
string identity(const string &name) { return migration_path_key(name, "migration-install"); }
void check_component(const string &value) {
    if (value.empty() || value == "." || value == ".." ||
        value.find_first_of("/\\:;|<>*?\"") != string::npos ||
        std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        invalid("unsafe path component in staged files or manifest");
    auto text = TextView::check(std::string_view(value));
    if (!text) {
        internal::Failure error("migration-install",
                                "expected UTF-8 file names (invalid byte offset " +
                                    std::to_string(text.error().byte_offset()) + ")");
        error.evidence = {{"schema", "cx.migration.path-encoding/1"},
                          {"encoding", "UTF-8"},
                          {"byteOffset", text.error().byte_offset()},
                          {"offsetUnit", "byte"},
                          {"offsetBase", 0},
                          {"offsetScope", "path-component"}};
        throw error;
    }
#ifdef _WIN32
    auto key = identity(value.substr(0, value.find('.')));
    while (key.ends_with(' '))
        key.pop_back();
    if (value.ends_with('.') || value.ends_with(' ') || key == "CON" || key == "PRN" ||
        key == "AUX" || key == "NUL" || key == "CONIN$" || key == "CONOUT$" ||
        ((key.starts_with("COM") || key.starts_with("LPT")) &&
         (key.size() == 4 ? key[3] >= '0' && key[3] <= '9'
                          : key.substr(3) == "¹" || key.substr(3) == "²" || key.substr(3) == "³")))
        invalid("unsafe Windows file name");
#endif
}

// Validate every explicitly supplied ancestor. A junction can appear as a
// directory in MinGW. cx::fs::is_symlink checks all reparse points there.
Path checked_path(const string &name, bool directory) {
    if (name.empty())
        invalid("empty directory or file name");
    auto input = path(name);
#ifdef _WIN32
    if ((input.has_root_name() && (!input.is_absolute() || u8(input.root_name()).size() != 2)) ||
        (input.has_root_directory() && !input.has_root_name()))
        invalid("expected a local drive or relative path");
#endif
    auto full = fs::absolute(input);
    auto current = full.root_path();
    for (const auto &part : full.relative_path()) {
        if (part.empty() || part == ".")
            continue;
        if (part == "..") {
            current = current.parent_path();
            continue;
        }
        check_component(u8(part));
        current /= part;
        std::error_code ec;
        if (fs::is_symlink(current, ec) || ec || !fs::exists(current, ec) || ec)
            invalid("expected an existing path without links or reparse points");
    }
    if (current == current.root_path() ||
        !(directory ? fs::is_directory(current) : fs::is_regular_file(current)))
        invalid(directory ? "expected a staged directory" : "expected a regular manifest file");
#ifdef _WIN32
    // Receipts store canonical paths and managed() compares those literally.
    // Preserve safe case variations without accepting redirects or aliases.
    auto actual = fs::canonical(current);
    if (identity(u8(actual)) != identity(u8(current)))
        invalid("expected a canonical local path without redirects");
    return actual;
#else
    return current;
#endif
}

// Hold each directory until its children have been visited. Under Linux,
// enumerate through the descriptor so replacing a parent with a link cannot
// redirect traversal. Under Windows, reject reparse points and deny deletion.
struct Pinned {
    Path name;
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~Pinned() {
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
    Pinned(const Path &file, bool directory, const Pinned *parent = nullptr) : name(file) {
        handle = CreateFileW(
            file.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | (directory ? FILE_SHARE_WRITE : 0), nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0), nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (handle == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(handle, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) ||
            bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory) {
            if (handle != INVALID_HANDLE_VALUE)
                CloseHandle(handle);
            invalid("staged path changed or is unreadable");
        }
        if (!parent) {
            std::wstring final(32768, L'\0');
            auto count = GetFinalPathNameByHandleW(handle, final.data(), DWORD(final.size()),
                                                   FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (count <= 4 || count >= final.size() || !final.starts_with(L"\\\\?\\") ||
                identity(u8(Path(final.substr(4, count - 4)))) != identity(u8(file))) {
                CloseHandle(handle);
                invalid("staged root or metadata resolved to a different location");
            }
        }
    }
#else
    int descriptor = -1;
    ~Pinned() {
        if (descriptor >= 0)
            ::close(descriptor);
    }
    Pinned(const Path &file, bool directory, const Pinned *parent = nullptr) {
        constexpr int ancestors = O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
        const int flags =
            O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (directory ? O_DIRECTORY : 0);
        if (parent) {
            descriptor = ::openat(parent->descriptor, file.filename().c_str(), flags);
        } else {
            // Reopen every ancestor relative to the last checked directory.
            // A subsequent replacement cannot redirect an initial root or list.
            const auto directory_path = file.parent_path().relative_path();
            int current = ::open("/", ancestors);
            for (const auto &part : directory_path) {
                if (current < 0)
                    break;
                auto next = ::openat(current, part.c_str(), ancestors);
                ::close(current);
                current = next;
            }
            if (current >= 0) {
                descriptor = ::openat(current, file.filename().c_str(), flags);
                ::close(current);
            }
        }
        struct stat info{};
        if (descriptor < 0 || ::fstat(descriptor, &info) ||
            !(directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode))) {
            if (descriptor >= 0)
                ::close(descriptor);
            invalid("staged path changed or is unreadable");
        }
        name = Path("/proc/self/fd") / std::to_string(descriptor);
    }
#endif
    Pinned(const Pinned &) = delete;
    Pinned &operator=(const Pinned &) = delete;
};
string read_text(const string &name, uint64_t limit) {
    Pinned pinned(checked_path(name, false), false);
    auto size = fs::file_size(pinned.name);
    if (size > limit || fs::hard_link_count(pinned.name) != 1)
        invalid("expected a bounded metadata file without hard links");
    std::ifstream input(pinned.name, std::ios::binary);
    string bytes(static_cast<size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(size)) ||
        input.peek() != std::char_traits<char>::eof() || input.bad())
        invalid("metadata changed or could not be read");
    return bytes;
}

struct File {
    string path, digest, unsupported;
    uint64_t bytes = 0;
    unsigned execute = 0;
    bool operator==(const File &) const = default;
};
struct Tree {
    std::map<string, File> files;
    std::map<string, string> declared;
    string manifest;
    uint64_t bytes = 0;
    size_t entries = 0, names = 0;
    bool operator==(const Tree &) const = default;

    void visit(const Path &dir, const string &base = {}, unsigned depth = 0,
               const Pinned *ancestor = nullptr) {
        if (depth > 64)
            invalid("staged directory exceeds 64 levels");
        Pinned parent(dir, true, ancestor);
#ifdef _WIN32
        std::set<string> sibling_names;
#endif
        for (const auto &entry : fs::directory_iterator(parent.name)) {
            auto file = entry.path();
            auto leaf = u8(file.filename());
            check_component(leaf);
#ifdef _WIN32
            if (!sibling_names.insert(identity(leaf)).second)
                invalid("ambiguous Windows directory entries");
#endif
            auto name = base + leaf;
            if (++entries > max_entries || name.size() > 4096 || (names += name.size()) > 8 * mib)
                invalid("too many staged entries or path bytes");
            File value;
            value.path = name;
            if (fs::is_symlink(file)) {
                value.unsupported = "link";
            } else if (fs::is_directory(file)) {
                visit(file, name + "/", depth + 1, &parent);
                continue;
            } else if (!fs::is_regular_file(file)) {
                value.unsupported = "special-file";
            } else {
                Pinned input(file, false, &parent);
                if (fs::hard_link_count(input.name) != 1) {
                    value.unsupported = "hard-link";
                } else {
                    value.bytes = fs::file_size(input.name);
                    if (value.bytes > 256 * mib || (bytes += value.bytes) > 1024 * mib)
                        invalid("staged data exceeds 256 MiB per file or 1 GiB per directory");
#ifdef _WIN32
                    value.digest = checked_file_hash(input.name, value.bytes, {});
#else
                    struct stat before{}, after{};
                    if (::fstat(input.descriptor, &before) || before.st_size < 0 ||
                        static_cast<uint64_t>(before.st_size) != value.bytes ||
                        before.st_nlink != 1)
                        invalid("staged file changed before reading");
                    value.execute = unsigned(before.st_mode) & 0111;
                    try {
                        value.digest = bounded_file_hash(input.name, value.bytes);
                    } catch (const internal::Failure &error) {
                        if (error.code != "read")
                            throw;
                        invalid(
                            "staged file changed or could not be read within its expected size");
                    }
                    if (::fstat(input.descriptor, &after) || before.st_dev != after.st_dev ||
                        before.st_ino != after.st_ino || before.st_size != after.st_size ||
                        before.st_mode != after.st_mode || before.st_nlink != after.st_nlink ||
                        before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
                        before.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
                        before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
                        before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
                        invalid("staged file metadata changed while reading");
#endif
                    if (fs::file_size(input.name) != value.bytes)
                        invalid("staged file size changed while reading");
                }
            }
            if (!files.emplace(identity(name), std::move(value)).second)
                invalid("duplicate staged path under host file name rules");
        }
    }

    Tree(const Path &root, const string &list) {
        if (!list.empty()) {
            const auto data = read_text(list, 8 * mib);
            manifest = hash(data);
            std::istringstream lines(data.starts_with("\xef\xbb\xbf") ? data.substr(3) : data);
            string line;
            while (std::getline(lines, line)) {
                if (line.ends_with('\r'))
                    line.pop_back();
#ifdef _WIN32
                std::replace(line.begin(), line.end(), '\\', '/');
#endif
                if (line.empty() || line.size() > 8192 || line.find("//") != string::npos ||
                    line.find('\0') != string::npos || line.ends_with('/'))
                    invalid("expected one nonempty file path per manifest line");
                auto p = path(line);
                // Never open a path selected by a manifest. Remove the prefix
                // only after matching its complete components, including drive.
                auto it = p.begin();
                if (p.has_root_path()) {
                    if (!p.is_absolute())
                        invalid("ambiguous manifest drive or path");
                    for (const auto &part : root) {
                        if (it == p.end() || identity(u8(*it)) != identity(u8(part)))
                            invalid("absolute manifest path is outside its staged prefix");
                        ++it;
                    }
                }
                string name;
                for (; it != p.end(); ++it) {
                    auto part = u8(*it);
                    check_component(part);
                    if (!name.empty())
                        name += '/';
                    name += part;
                }
                if (name.empty() || name.size() > 4096 || declared.size() >= max_entries ||
                    !declared.emplace(identity(name), name).second)
                    invalid("empty, oversized or duplicate manifest entry");
            }
        }
        visit(root);
    }

    Json summary() const {
        return {{"entries", files.size()},
                {"bytesRead", bytes},
                {"listed", declared.size()},
                {"manifestSha256", manifest.empty() ? Json(nullptr) : Json(manifest)}};
    }
    const File *lookup(const string &key) const {
        auto it = files.find(key);
        return it == files.end() ? nullptr : &it->second;
    }
    void check(const string &key, const string &side, Strings &issues) const {
        if (manifest.empty())
            return;
        if (declared.contains(key) && !files.contains(key))
            issues.push_back(side + "-missing");
        if (!declared.contains(key) && files.contains(key))
            issues.push_back(side + "-unlisted");
    }
    Json evidence(const string &key) const {
        Json row = {{"listed", manifest.empty() ? Json(nullptr) : Json(declared.contains(key))}};
        if (auto *file = lookup(key)) {
            row["path"] = file->path;
            if (!file->unsupported.empty())
                row["unsupported"] = file->unsupported;
            else {
                row["sha256"] = file->digest;
                row["bytes"] = file->bytes;
#ifndef _WIN32
                row["executeBits"] = file->execute;
#endif
            }
        }
        return row;
    }
};

string category(const string &name, bool executable) {
    auto base = lower(u8(path(name).filename()));
    if (base.ends_with(".cmake")) {
        if (base.ends_with("configversion.cmake") || base.ends_with("config-version.cmake"))
            return "cmake-version";
        if (base.ends_with("config.cmake"))
            return "cmake-config";
        if (base.ends_with("targets.cmake") || base.find("targets-") != string::npos)
            return "cmake-targets";
        return "cmake-other";
    }
    if (base.ends_with(".pc"))
        return "pkg-config";
    if (base.ends_with(".h") || base.ends_with(".hpp") || base.ends_with(".hxx") ||
        base.ends_with(".hh") || base.ends_with(".h++") || base.ends_with(".inc") ||
        base.ends_with(".inl") || lower(name).starts_with("include/"))
        return "header";
    if (base.ends_with(".a"))
        return "static-library";
    if (base.ends_with(".lib"))
        return "library";
    if (base.ends_with(".dll") || base.ends_with(".so") || base.ends_with(".dylib") ||
        base.find(".so.") != string::npos)
        return "shared-library";
    if (base.ends_with(".exe") || executable)
        return "executable";
    return "other";
}

struct Comparison {
    std::map<string, size_t> counts{{"identical", 0},     {"changed", 0}, {"missing", 0},
                                    {"extra", 0},         {"absent", 0},  {"uncovered", 0},
                                    {"manifestIssues", 0}};
    std::map<string, std::map<string, size_t>> categories;
    Json problems = Json::array(), identical = Json::array();
    size_t total = 0;
    void compare(const Tree &original, const Tree &candidate) {
        std::map<string, string> paths;
        for (auto tree : {&original, &candidate}) {
            for (const auto &[key, file] : tree->files)
                paths.emplace(key, file.path);
            paths.insert(tree->declared.begin(), tree->declared.end());
        }
        total = paths.size();
        for (const auto &[key, name] : paths) {
            auto *a = original.lookup(key), *b = candidate.lookup(key);
            Strings issues;
            original.check(key, "reference", issues);
            candidate.check(key, "candidate", issues);
            counts.at("manifestIssues") += issues.size();
            auto kind = category(name, (a && a->execute) || (b && b->execute));
            string state;
            if ((a && !a->unsupported.empty()) || (b && !b->unsupported.empty()))
                state = "uncovered";
            else if (!a && !b)
                state = "absent";
            else if (!a)
                state = "extra";
            else if (!b)
                state = "missing";
            else {
                bool bytes = a->digest == b->digest;
                bool mode = a->execute == b->execute;
                if (!bytes)
                    issues.push_back("content");
                if (!mode)
                    issues.push_back("execute-bits");
                state = bytes && mode ? "identical" : "changed";
            }
            ++counts.at(state);
            ++categories[kind][state];
            Json &rows = (state == "identical" && issues.empty()) ? identical : problems;
            if (rows.size() < max_details)
                rows.push_back({{"path", name},
                                {"category", kind},
                                {"status", state},
                                {"issues", issues},
                                {"reference", original.evidence(key)},
                                {"candidate", candidate.evidence(key)}});
        }
    }
    string status() const {
        if (counts.at("changed") || counts.at("missing") || counts.at("extra") ||
            counts.at("absent") || counts.at("manifestIssues"))
            return "different";
        if (!total || counts.at("uncovered"))
            return "incomplete";
        return "match";
    }
    Json details() {
        for (auto &item : identical) {
            if (problems.size() >= max_details)
                break;
            problems.push_back(std::move(item));
        }
        return std::move(problems);
    }
};

// A build record can explain a candidate file. It does not certify which
// target the installer selected, or that the two binaries have the same ABI.
Json products(const Json &doc, const string &profile, const Path &record, const Tree &candidate) {
    Json verified;
    string state = "unavailable";
    if (fs::exists(record)) {
        try {
            auto data = parse_migration_json(read_text(u8(record), 32 * mib),
                                             {JsonRoot::object, 128, 64, 2000000});
            if (data.at("plan") != doc.at("plan"))
                state = "other-plan";
            else if (data.contains("profiles") && data.at("profiles").contains(profile)) {
                auto &build = data.at("profiles").at(profile);
                if (build.at("build") == "pass" && build.at("outputs").is_object()) {
                    verified = std::move(build.at("outputs"));
                    state = "recorded";
                }
            }
        } catch (JsonIssue) {
            invalid("invalid migration verification metadata");
        } catch (const Json::exception &) {
            invalid("incomplete migration verification metadata");
        }
    }
    std::map<string, std::vector<const File *>> by_name;
    for (auto &[_, file] : candidate.files)
        by_name[identity(u8(path(file.path).filename()))].push_back(&file);
    Json evidence = Json::array();
    for (auto &[id, origin] : doc.at("origins").items()) {
        if (evidence.size() >= max_details)
            break;
        const auto &product =
            origin.contains("profiles") ? origin.at("profiles").at(profile) : origin;
        string name = product.at("output");
        auto &found = by_name[identity(name)];
        Json item = {{"package", id},
                     {"name", name},
                     {"installHint", !origin.at("install").empty()},
                     {"paths", found.size()}};
        if (found.empty())
            item["status"] = "not-staged";
        else if (found.size() != 1)
            item["status"] = "ambiguous";
        else {
            auto &file = *found.front();
            item["path"] = file.path;
            if (!file.unsupported.empty())
                item["status"] = "uncovered";
            else if (!verified.contains(id))
                item["status"] = "not-recorded";
            else {
                const auto &output = verified.at(id);
                if (!output.is_object() || !output.contains("name") || output.at("name") != name ||
                    !output.contains("sha256") || !output.at("sha256").is_string())
                    invalid("verification metadata does not match the selected target");
                auto digest = output.at("sha256").get<string>();
                if (digest.size() != 64 ||
                    digest.find_first_not_of("0123456789abcdef") != string::npos)
                    invalid("invalid candidate output digest in verification metadata");
                item["recordedSha256"] = digest;
                item["stagedSha256"] = file.digest;
                item["status"] = file.digest == digest ? "same-bytes" : "different-bytes";
            }
        }
        evidence.push_back(std::move(item));
    }
    return {{"record", state},
            {"omitted", doc.at("origins").size() - evidence.size()},
            {"outputs", std::move(evidence)}};
}
} // namespace

Path install_directory(const string &name) { return checked_path(name, true); }
Json compare_installations(const InstallInputs &inputs, const Json &doc, const string &profile,
                           const Path &record) {
    try {
        auto left = install_directory(inputs.reference_prefix);
        auto right = install_directory(inputs.candidate_prefix);
        auto a = identity(u8(left)) + "/", b = identity(u8(right)) + "/";
        if (a.starts_with(b) || b.starts_with(a) || fs::equivalent(left, right))
            invalid("use two distinct, non-overlapping staged directories");
        Tree original(left, inputs.reference_manifest);
        Tree candidate(right, inputs.candidate_manifest);
        auto artifacts = products(doc, profile, record, candidate);
        Comparison diff;
        diff.compare(original, candidate);
        if (original !=
                Tree(install_directory(inputs.reference_prefix), inputs.reference_manifest) ||
            candidate !=
                Tree(install_directory(inputs.candidate_prefix), inputs.candidate_manifest) ||
            artifacts != products(doc, profile, record, candidate))
            invalid("installation evidence changed during comparison");
        auto files = diff.details();
        return {{"format", "cx-install-comparison/1"},
                {"schema", 1},
                {"command", "migrate"},
                {"action", "install-check"},
                {"plan", doc.at("plan")},
                {"configuration", profile},
                {"status", diff.status()},
                {"scope", "pre-staged regular files and optional manifests only"},
                {"executed", false},
                {"installationVerified", false},
                {"abiVerified", false},
#ifdef _WIN32
                {"caseSensitive", false},
                {"executeBitsChecked", false},
#else
                {"caseSensitive", true},
                {"executeBitsChecked", true},
#endif
                {"reference", original.summary()},
                {"candidate", candidate.summary()},
                {"counts", diff.counts},
                {"categories", diff.categories},
                {"products", std::move(artifacts)},
                {"omitted", diff.total - files.size()},
                {"files", std::move(files)}};
    } catch (const fs::filesystem_error &) {
        invalid("unable to inspect staged files safely");
    }
}
} // namespace cx::migration
