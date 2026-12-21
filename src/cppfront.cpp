#include "cppfront.hpp"
#include "output.hpp"
#include <algorithm>
#include <sstream>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace cx {
namespace {
Path setting(const char *name) {
    auto text = env(name);
    if (text.empty())
        return {};
    auto value = path(text);
    if (!value.is_absolute() || text.find_first_of("\r\n") != string::npos)
        fail("cppfront", string(name) + " must be an absolute path");
    return value.lexically_normal();
}

bool runnable(const Path &file) {
    if (!fs::is_regular_file(file))
        return false;
#ifdef _WIN32
    return file.extension() == ".exe";
#else
    return ::access(file.c_str(), X_OK) == 0;
#endif
}

Path on_path(const Path &root) {
    std::istringstream search(env("PATH"));
    string value;
    while (std::getline(search, value, path_separator)) {
        if (value.size() > 1 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);
        auto file = binary(path(value) / "cppfront");
        // No relative PATH components, project binaries or implicit current
        // directory. Only the user can opt into an in-tree tool via CX_CPPFRONT.
        auto relative = file.lexically_normal().lexically_relative(root);
        if (!file.is_absolute() || (!relative.empty() && *relative.begin() != "..") ||
            !runnable(file) || inside(root, file))
            continue;
        return fs::canonical(file);
    }
    fail("cppfront", "cppfront is required for Cpp2. Set CX_CPPFRONT_ROOT to the absolute "
                     "directory containing bin/cppfront and include/cpp2util.h");
}
} // namespace

void Cppfront::locate(const Path &root) {
    auto prefix = setting("CX_CPPFRONT_ROOT");
    executable = setting("CX_CPPFRONT");
    include = setting("CX_CPPFRONT_INCLUDE");
    if (!prefix.empty()) {
        if (!executable.empty() || !include.empty())
            fail("cppfront", "choose CX_CPPFRONT_ROOT or CX_CPPFRONT and CX_CPPFRONT_INCLUDE");
        executable = binary(prefix / "bin/cppfront");
        include = prefix / "include";
    } else if (executable.empty()) {
        // In the Linux launcher this prefix is mounted at /usr/lib/cx. An
        // external extension stays outside that mount and outside the SDK index.
        auto bundled = this_exe().parent_path().parent_path() / "lib/cppfront";
        if (fs::exists(binary(bundled / "bin/cppfront"))) {
            executable = binary(bundled / "bin/cppfront");
            if (include.empty())
                include = bundled / "include";
        } else
            executable = on_path(root);
    }
    if (!runnable(executable))
        fail("cppfront", "missing or non-executable cppfront: " + u8(executable));
    executable = fs::canonical(executable);
    if (include.empty())
        include = setting("CPPFRONT_INCLUDE");
    if (include.empty()) {
        auto dir = executable.parent_path();
        for (const auto &p : {dir.parent_path() / "include", dir.parent_path() / "include/cppfront",
                              dir / "include", dir})
            if (fs::is_regular_file(p / "cpp2util.h")) {
                include = p;
                break;
            }
    }
    if (include.empty() || !fs::is_regular_file(include / "cpp2util.h"))
        fail("cppfront", "missing cpp2util.h. Set CX_CPPFRONT_INCLUDE to the matching "
                         "absolute include directory or use CX_CPPFRONT_ROOT");
    include = fs::canonical(include);
    Json headers = Json::object();
    for (auto name : {"cpp2util.h", "cpp2regex.h", "cpp2taylor.h", "cpp2ad_stack.h", "cpp2regex.h2",
                      "cpp2taylor.h2"}) {
        auto file = include / name;
        if (fs::is_regular_file(file))
            headers[name] = file_hash(file);
    }
    auto digest = file_hash(executable);
    auto pin = hash(Json::array({"cppfront/1", digest, headers}).dump());
    Json details = {{"name", "cppfront"},     {"path", u8(executable)},
                    {"include", u8(include)}, {"executableSha256", digest},
                    {"headers", headers},     {"sha256", pin},
                    {"present", true},        {"executed", false}};
    auto metadata = executable.parent_path().parent_path() / "extension.json";
    if (fs::exists(metadata) || fs::is_symlink(metadata)) {
        if (fs::is_symlink(metadata) || !fs::is_regular_file(metadata) ||
            fs::file_size(metadata) > 65536)
            fail("integrity", "invalid cppfront extension manifest: " + u8(metadata));
        auto manifest = Json::parse(read(metadata), nullptr, false);
        if (!manifest.is_object() || manifest["format"] != "cx-cppfront-extension/1" ||
            !manifest["revision"].is_string() || !manifest["files"].is_object())
            fail("integrity", "invalid cppfront extension manifest: " + u8(metadata));
        Json actual = {{"bin/" + u8(executable.filename()), digest}};
        for (const auto &[name, value] : headers.items())
            actual["include/" + name] = value;
        auto license = metadata.parent_path() / "LICENSE";
        if (fs::is_regular_file(license))
            actual["LICENSE"] = file_hash(license);
        auto &files = manifest.at("files");
        for (const auto &[name, value] : actual.items())
            if (!files.contains(name) || files.at(name) != value)
                fail("integrity", "cppfront file differs from extension.json: " + name);
        if (files.size() != actual.size() || !actual.contains("LICENSE"))
            fail("integrity", "incomplete cppfront extension: " + u8(metadata.parent_path()));
        details["revision"] = manifest.at("revision");
    }
    identity = std::move(details);
}

void Cppfront::probe() {
    if (identity.at("executed") == true)
        return;
    Temp work;
    auto r = run_process(executable, {"-version"}, work.dir);
    auto line = trim(r.out + r.err);
    line = line.substr(0, line.find_first_of("\r\n"));
    if (r.status != 0 || !line.starts_with("cppfront compiler ") || line.size() > 512)
        fail("cppfront", "unexpected cppfront -version result from " + u8(executable) +
                             " (status " + std::to_string(r.status) + "): " + line.substr(0, 512));
    identity["version"] = line;
    identity["executed"] = true;
}

Json Cppfront::inspect(const Path &root, const Json &config, bool execute) {
    if (identity.is_null())
        locate(root);
    for (const auto &pin : {config.value("sha256", ""), env("CX_CPPFRONT_SHA256")})
        if (!pin.empty() && pin != identity.at("sha256").get<string>())
            fail("pin", "cppfront SHA-256 mismatch. Expected " + pin + ", found " +
                            identity.at("sha256").get<string>());
    if (execute)
        probe();
    return identity;
}

int cppfront_command(const Options &opt) {
    auto data = Cppfront().inspect(fs::current_path(), Json::object(), true);
    if (opt.json) {
        data["format"] = "cx-cppfront/1";
        data["host"] = host().id;
        data["schema"] = 1;
        cout << json_text(data);
    } else {
        cout << data.at("version").get<string>() << "\n"
             << "  program   " << data.at("path").get<string>() << "\n"
             << "  headers   " << data.at("include").get<string>() << "\n"
             << "  sha256    " << data.at("sha256").get<string>() << "\n";
    }
    return 0;
}

void Cpp2Translation::describe(Json &unit) const {
    unit["language"] = "cpp2";
    unit["frontend"] = data;
    unit["source"] = u8(source);
    unit["sourceSha256"] = data.at("sourceSha256");
    unit["generatedSource"] = u8(generated);
    unit["generatedSha256"] = data.at("generatedSha256");
}
} // namespace cx
