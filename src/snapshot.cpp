#include "snapshot.hpp"
#include <regex>

namespace cx {
bool implementation(const string &file) {
    static const std::set<string> code = {".cppm", ".ixx", ".mpp", ".cpp", ".cc",  ".cxx", ".hpp",
                                          ".hh",   ".h",   ".hxx", ".inc", ".inl", ".ipp", ".c"};
    for (auto &p : path(file))
        if (p == "tests" || p == "test" || p == "examples" || p == "fuzz" || p == "benches" ||
            p == "tools")
            return false;
    return code.contains(u8(path(file).extension()));
}
Tree snapshot(const Path &dir) { return snapshot(dir, {}); }
Tree snapshot(const Path &dir, const std::set<string> &formal_manifests) {
    Tree files;
    size_t bytes = 0;
    for (auto i = fs::recursive_directory_iterator(dir); i != fs::recursive_directory_iterator();
         ++i) {
        auto name = u8(i->path().filename());
        if (name.empty() || name.front() == '.' || name == "build" || name == "target" ||
            name == "node_modules" || name == "out") {
            i.disable_recursion_pending();
            continue;
        }
        if (fs::is_symlink(i->path()))
            fail("change", "symlink in snapshot: " + u8(i->path().lexically_relative(dir)));
        if (!i->is_regular_file())
            continue;
        auto key = u8(i->path().lexically_relative(dir));
        static const std::set<string> data = {".toml", ".cppm", ".ixx", ".mpp",  ".cpp", ".cc",
                                              ".cxx",  ".hpp",  ".hh",  ".h",    ".c",   ".hxx",
                                              ".inc",  ".inl",  ".ipp", ".py",   ".pl",  ".txt",
                                              ".md",   ".json", ".csv", ".rgba", ".png", ".bin"};
        bool formal = !formal_manifests.empty() &&
                      (name == "formal.lock" || name == "bindings.lock" ||
                       name == "lean-toolchain" || name.ends_with(".lean") ||
                       formal_manifests.contains(key));
        if (!formal && name != "cx.lock" && name != "cx.dispatch.lock" &&
            !data.contains(u8(i->path().extension())))
            continue;
        bytes += i->file_size();
        if (bytes > 256 * 1024 * 1024 || files.size() > 80000)
            fail("change", "snapshot exceeds size limit");
        files.emplace(key, read(i->path()));
    }
    if (!files.contains("cx.toml"))
        fail("change", "candidate must be a CX project root");
    return files;
}
Json digests(const Tree &files) {
    Json result = Json::object();
    for (auto &[key, bytes] : files)
        result[key] = hash(bytes);
    return result;
}
void stage(const Tree &tree, const Path &dest) {
    for (auto &[key, contents] : tree)
        write(local(dest, key, "snapshot path"), contents);
}
Strings modified(const Tree &prior, const Tree &now) {
    Strings out;
    for (auto &[name, body] : prior)
        if (!now.contains(name) || body != now.at(name))
            out.push_back(name);
    for (auto &[name, _] : now)
        if (!prior.contains(name))
            out.push_back(name);
    return out;
}
Tree apply_overlay(const Path &root, const Tree &base, const Json &patches, bool code_only) {
    if (!patches.is_object() || patches.size() > 4096)
        fail("change", "expected a JSON map of relative paths to replacement text or null");
    Tree edited = base;
    size_t bytes = 0;
    for (auto &[key, contents] : patches.items()) {
        auto dest = local(root, key, "overlay");
        if (dest != root / path(key) || u8(dest.lexically_relative(root)) != key)
            fail("change", "unsupported overlay path " + key);
        for (auto &part : path(key))
            if (u8(part).starts_with("."))
                fail("change", "hidden overlay path " + key);
        if (code_only && !implementation(key))
            fail("change", "preview accepts C++ source and header edits only: " + key);
        if (contents.is_null()) {
            if (!edited.erase(key) && code_only)
                fail("change", "cannot remove missing snapshot input " + key);
        } else if (contents.is_string()) {
            bytes += contents.get_ref<const string &>().size();
            if (bytes > 32 * 1024 * 1024)
                fail("change", "overlay exceeds 32 MiB");
            edited[key] = contents.get<string>();
        } else
            fail("change", "value must be text or null at " + key);
    }
    return edited;
}
void stage_packages(const Path &verified, const Path &workspace) {
    if (fs::is_symlink(verified))
        fail("path", "symlinked source cache");
    if (!fs::is_directory(verified))
        return;
    for (auto &e : fs::directory_iterator(verified)) {
        auto key = u8(e.path().filename());
        if (fs::is_symlink(e.path()) || !e.is_directory() ||
            !std::regex_match(key, std::regex("[0-9a-f]{64}")) || source_digest(e.path()) != key)
            fail("integrity", "frozen package changed");
        auto dst = local(workspace, ".cx/store/" + key, "frozen release");
        if (fs::exists(dst)) {
            if (source_digest(dst) != key)
                fail("integrity", "damaged package cache " + key);
            continue;
        }
        fs::create_directories(dst.parent_path());
        fs::copy(e.path(), dst, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
    }
}
} // namespace cx
