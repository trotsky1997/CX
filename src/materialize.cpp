#include "upstream.hpp"
#include "homebrew.hpp"
#include "conda.hpp"
#include "conan.hpp"
#include "registry_build.hpp"
#include "windows_catalog.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
Path archive_file(const Path &work, const Registry &reg, const Options &o, const Json &source,
                  const string &name) {
    auto urls = source.at("urls").get<Strings>();
    if (!o.archive.empty()) {
        auto data = fs::absolute(path(o.archive));
        if (!fs::is_regular_file(data) || fs::is_symlink(data) ||
            fs::file_size(data) > 512ull * 1024 * 1024)
            fail("archive", "--archive must be a regular file no larger than 512 MiB");
        fs::copy_file(data, work / "input");
        return work / "input";
    }
    if (!reg.directory.empty()) {
        Strings files;
        if (source.contains("archivePath")) {
            auto rel = source.at("archivePath").get<string>();
            (void)local(reg.directory, rel, "registry archive");
            files.push_back(rel);
        }
        if (source.contains("sha256"))
            files.push_back("archives/" + source.at("sha256").get<string>());
        for (auto &url : urls) {
            auto cut = url.rfind('/');
            auto file = url.substr(cut == string::npos ? 0 : cut + 1);
            if (file.empty() ||
                file.find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-") !=
                    string::npos ||
                file == "." || file == "..")
                continue;
            files.push_back("archives/" + name + "/" + file);
            files.push_back("archives/" + file);
        }
        for (auto &rel : files) {
            if (reg.documents) {
                auto i = reg.documents->find(rel);
                if (i == reg.documents->end())
                    continue;
                write(work / "input", i->second);
                return work / "input";
            }
            auto f = local(reg.directory, rel, "registry archive");
            if (!fs::is_regular_file(f) || fs::file_size(f) > 512ull * 1024 * 1024)
                continue;
            fs::copy_file(f, work / "input");
            return work / "input";
        }
    }
    if (o.offline)
        fail("offline", "missing verified upstream archive for " + name +
                            ". Supply --archive with cx add or import an offline bundle.");
    if (reg.format == "homebrew" && source.value("bottle", false) && urls.size() == 1 &&
        urls[0].starts_with("https://ghcr.io/v2/homebrew/core/"))
        download_bottle(urls[0], work / "input");
    else
        download(urls, work / "input", source.at("integrity"));
    return work / "input";
}
void apply_changes(const Registry &reg, const Options &o, const Path &work, const Path &root,
                   Json &source) {
    auto &patches = source.at("patches");
    if (!patches.is_array() || patches.size() > 512)
        fail("patch", "invalid number of patches");
    auto export_dir = work / "conan-sources";
    if (source.contains("conanExport")) {
        if (reg.format != "conan")
            fail("integrity", "unexpected Conan export in a different registry");
        if (o.offline && reg.directory.empty())
            fail("offline", "missing exported Conan patches");
        conan_patches(reg, source, export_dir);
    }
    size_t ordinal = 0;
    for (auto &item : patches) {
        auto file = work / ("patch-" + std::to_string(ordinal++));
        if (item.contains("member")) {
            if (!source.contains("conanExport"))
                fail("integrity", "patch without a pinned Conan export");
            auto part = local(export_dir, item.at("member"), "Conan export patch");
            if (!fs::is_regular_file(part) || fs::is_symlink(part) ||
                fs::file_size(part) > 8 * 1024 * 1024)
                fail("patch", "missing or oversized Conan patch");
            fs::copy_file(part, file);
        } else if (item.contains("file")) {
            if (o.offline && reg.directory.empty())
                fail("offline", "missing patch " + item.at("file").get<string>());
            write(file, registry_text(reg, item.at("file")));
        } else {
            if (o.offline)
                fail("offline", "missing remote patch");
            download({item.at("url").get<string>()}, file);
        }
        if (fs::file_size(file) > 8 * 1024 * 1024)
            fail("patch", "patch exceeds 8 MiB");
        if (item.contains("integrity"))
            verify_integrity(file, item.at("integrity"));
        if (item.contains("sha256"))
            verify_integrity(file, "sha256:" + item.at("sha256").get<string>());
        auto digest = file_hash(file);
        item["sha256"] = digest;
        if (item.contains("overlay")) {
            auto rel = item.at("overlay").get<string>();
            auto dest = local(root, rel, "overlay");
            if (rel.starts_with(".git/") || rel.starts_with(".cx/"))
                fail("patch", "unsafe overlay path");
            fs::create_directories(dest.parent_path());
            write(dest, read(file));
        } else
            apply_diff(root, read(file), item.value("strip", 1));
    }
}
Json interface(const Path &root, const Json &adapter, const string &name) {
    auto inc = adapter.value("includes", Strings{});
    auto units = adapter.value("sources", Strings{});
    if (!adapter.contains("includes")) {
        for (string path : {"include", "single_include", "includes"})
            if (fs::is_directory(root / path))
                inc.push_back(path);
        if (inc.empty())
            for (auto &item : fs::directory_iterator(root)) {
                if (!item.is_regular_file())
                    continue;
                auto ext = item.path().extension();
                if (ext == ".hpp" || ext == ".hh" || ext == ".h" || ext == ".hxx") {
                    inc.push_back(".");
                    break;
                }
            }
    }
    if (inc.empty() && units.empty() && adapter.value("kind", "") == "binary") {
        if (!adapter.value("defines", Strings{}).empty())
            fail("adapter", "a binary payload cannot declare compiler definitions");
        return {{"kind", "binary"}, {"includes", Json::array()}, {"sources", Json::array()},
                {"defines", Json::array()}};
    }
    if (inc.empty() && units.empty())
        fail("adapter", "no public headers automatically discovered for " + name +
                            ". Declare [adapters." + name + "] includes and sources in cx.toml.");
    for (auto &rel : inc) {
        auto folder = rel == "." ? root : local(root, rel, "adapter.includes");
        if (!fs::is_directory(folder))
            fail("adapter", "no include directory " + rel);
    }
    std::set<string> seen;
    for (auto &rel : units) {
        auto file = local(root, rel, "adapter.sources");
        static const std::set<Path> allowed = {".cc", ".cxx", ".cpp", ".c"};
        if (!fs::is_regular_file(file) || !allowed.contains(file.extension()) ||
            !seen.insert(rel).second)
            fail("adapter", "expected a unique C or C++ source, got " + rel);
    }
    auto defines = adapter.value("defines", Strings{});
    static const std::regex symbol("^[a-zA-Z_][a-zA-Z_0-9]*(=[a-zA-Z0-9_+.,-]+)?$");
    for (auto &d : defines)
        if (d.size() > 512 || !std::regex_match(d, symbol))
            fail("adapter", "invalid definition " + d);
    Json result = {{"kind", units.empty() ? "headers" : "sources"},
                   {"includes", inc},
                   {"sources", units},
                   {"defines", defines}};
    if (adapter.contains("cStandard") || adapter.contains("gnuC")) {
        int standard = adapter.value("cStandard", 17);
        if ((standard != 90 && standard != 99 && standard != 11 && standard != 17 &&
             standard != 23) ||
            !std::ranges::any_of(units, [](const string &s) { return s.ends_with(".c"); }))
            fail("adapter", "C settings need a C source and C90, C99, C11, C17 or C23");
        result["cStandard"] = standard;
        result["gnuC"] = adapter.value("gnuC", false);
    }
    for (auto key : {"threads", "linkThreads"})
        if (adapter.contains(key) && adapter.at(key).get<bool>())
            result[key] = true;
    if (adapter.contains("compile")) {
        auto &usage = adapter.at("compile");
        if (units.empty() || usage.contains("compile") || usage.contains("sources") ||
            !usage.contains("includes") || !usage.contains("defines"))
            fail("adapter", "invalid compile requirements for " + name);
        Json local = usage;
        local["sources"] = units;
        auto validated = interface(root, local, name);
        validated.erase("kind");
        validated.erase("sources");
        result["compile"] = validated;
    }
    if (adapter.contains("privateDependencies")) {
        auto deps = adapter.at("privateDependencies").get<Strings>();
        for (auto &key : deps)
            (void)coordinate("vendor:" + key);
        result["privateDependencies"] = deps;
    }
    return result;
}
} // namespace
Json validate_interface(const Path &dir, const Json &description, const string &name) {
    return interface(dir, description, name);
}
Path install_upstream(const Path &root, const Registry &reg, const Options &opt, Json &binding,
                      const Json &adapter) {
    Temp scratch;
    auto &record = binding.at("upstream");
    auto name = record.at("name").get<string>();
    auto &source = record.at("source");
    auto archive = archive_file(scratch.dir, reg, opt, source, name);
    verify_integrity(archive, source.at("integrity"));
    if (source.contains("sha256"))
        verify_integrity(archive, "sha256:" + source.at("sha256").get<string>());
    source["sha256"] = file_hash(archive);
    auto extracted = scratch.dir / "extracted";
    auto extraction = source.value("extraction", "archive");
    if (extraction == "file") {
        auto filename = source.at("filename").get<string>();
        static const std::regex leaf("^[A-Za-z0-9_+.-]{1,200}$");
        if (source.value("payload", "") != "binary" || !std::regex_match(filename, leaf) ||
            filename == "." || filename == ".." || filename.starts_with('.'))
            fail("archive", "expected a safe filename for a binary payload");
        fs::create_directory(extracted);
        fs::copy_file(archive, local(extracted, filename, "binary payload"));
    } else if (extraction == "conda" && reg.format == "conda-forge")
        extract_conda(archive, extracted, record);
    else if (extraction == "archive")
        extract_archive(archive, extracted);
    else
        fail("archive", "unsupported registry extraction method");
    if (reg.format == "choco")
        extracted = winfeed::unpack_chocolatey(extracted, scratch.dir, record);
    auto prefix = source.at("stripPrefix").get<string>();
    auto dir = extracted;
    if (prefix == "auto") {
        auto first = fs::directory_iterator(extracted);
        if (first != fs::directory_iterator() && first->is_directory()) {
            auto single = first->path();
            if (++first == fs::directory_iterator())
                dir = single;
        }
    } else if (!prefix.empty() && prefix != ".")
        dir = local(extracted, prefix, "archive prefix");
    if (!fs::is_directory(dir))
        fail("archive", "missing archive prefix " + prefix);
    apply_changes(reg, opt, scratch.dir, dir, source);
    // Upstream Git housekeeping can silently drop files when a downstream
    // commits the published snapshot or alters line-ending conversion.
    // The archive checksum still covers the untouched upstream bytes.
    Strings excluded;
    for (const auto &item : fs::recursive_directory_iterator(dir)) {
        auto name = u8(item.path().filename());
        if (item.is_regular_file() &&
            (name == ".gitignore" || name == ".gitattributes" || name == ".gitmodules"))
            excluded.push_back(u8(item.path().lexically_relative(dir)));
    }
    std::sort(excluded.begin(), excluded.end());
    for (const auto &file : excluded)
        fs::remove(local(dir, file, "Git metadata"));
    source["excludedGitFiles"] = excluded;
    bool regenerate = record.contains("build") && record.at("build").contains("generated");
    auto api = binding.contains("interface") && !regenerate
                   ? interface(dir, binding.at("interface"), name)
                   : package_interface(dir, machine(opt.target), binding, adapter);
    if (binding.contains("interface") && binding.at("interface") != api)
        fail("integrity", "resolved interface differs from lock");
    binding["interface"] = api;
    auto stage = scratch.dir / "package";
    fs::create_directory(stage);
    fs::rename(dir, stage / "src");
    for (auto &item : fs::directory_iterator(stage / "src")) {
        auto f = u8(item.path().filename());
        if (item.is_regular_file() && package_metadata(f) && !f.ends_with(".toml"))
            fs::copy_file(item.path(), stage / item.path().filename());
    }
    auto digest = source_digest(stage);
    auto &tree = binding["release"]["source"];
    if (tree.contains("sha256") && tree.at("sha256") != digest)
        fail("integrity", "expanded package tree differs from lock");
    tree = {{"project", name}, {"path", "."}, {"sha256", digest}};
    Plan batch;
    batch.root = root;
    auto &node = batch.nodes[record.at("locator").get<string>()];
    node.dir = stage;
    node.registry = binding;
    cache_sources(batch);
    return local(root, ".cx/store/" + digest, "upstream cache");
}
} // namespace cx
