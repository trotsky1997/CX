#include "cppfront.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include "upstream.hpp"
#include <algorithm>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace cx {
namespace {
bool runnable(const Path &file) {
    if (!fs::is_regular_file(file))
        return false;
#ifdef _WIN32
    return file.extension() == ".exe";
#else
    return ::access(file.c_str(), X_OK) == 0;
#endif
}

bool checksum(const Json &value) {
    if (!value.is_string())
        return false;
    const auto &text = value.get_ref<const string &>();
    return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == string::npos;
}

bool field(const Json &data, const char *key, const string &expected) {
    return data.contains(key) && data.at(key).is_string() &&
           data.at(key).get_ref<const string &>() == expected;
}

std::pair<Json, string> manifest(const Path &file) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file) || fs::file_size(file) > 1048576)
        fail("cppfront", "the selected CXC SDK is missing its built-in Cpp2 component: " +
                             u8(file) + ". Repair or install the complete CX/CXC toolchain.");
    auto text = read(file);
    auto data = Json::parse(text, nullptr, false);
    if (!data.is_object())
        fail("integrity", "invalid CXC component inventory: " + u8(file));
    return {std::move(data), hash(text)};
}
} // namespace

void select_cpp2(Node &node) {
    auto &cfg = node.cfg;
    auto cpp2 = [](const string &name) { return name.ends_with(".cpp2") || name.ends_with(".h2"); };
    auto active = [&] {
        if (cfg.contains("cppfront"))
            return true;
        if (cfg.contains("file"))
            return cpp2(cfg.at("file").get_ref<const string &>());
        if (cfg.contains("native")) {
            const auto &model = cfg.at("native");
            // Selecting another build profile cannot change a package's trust boundary.
            for (auto key : {"sources", "sourcesRelease"})
                if (model.contains(key))
                    for (auto &source : model.at(key))
                        if (cpp2(source.get_ref<const string &>()))
                            return true;
            return false;
        }
        if (imported_source(node)) {
            const auto &model = node.registry.at("interface");
            if (!model.contains("sources"))
                return false;
            for (const auto &source : model.at("sources"))
                if (cpp2(source.get_ref<const string &>()))
                    return true;
            return false;
        }
        if (cfg.contains("programs"))
            for (auto &entry : cfg.at("programs"))
                if (cpp2(entry.get_ref<const string &>()))
                    return true;
        for (auto &name : {"apps", "examples"}) {
            auto dir = node.dir / name;
            if (fs::is_directory(dir) && !fs::is_symlink(dir))
                for (const auto &entry : fs::directory_iterator(dir))
                    if (entry.path().extension() == ".cpp2" && !entry.is_symlink() &&
                        entry.is_regular_file())
                        return true;
        }
        for (auto &name : {"src", "tests"}) {
            auto dir = node.dir / name;
            if (!fs::is_directory(dir) || fs::is_symlink(dir))
                continue;
            for (const auto &entry : fs::recursive_directory_iterator(dir))
                if (entry.path().extension() == ".cpp2" && !entry.is_symlink() &&
                    entry.is_regular_file())
                    return true;
        }
        return false;
    };
    if (!active())
        return;
    if (!cfg.contains("cppfront"))
        cfg["cppfront"] = Json::object();
    auto &frontend = cfg.at("cppfront");
    if (frontend.value("dialect", "cx") != "cx" ||
        frontend.value("language", cpp2_language) != cpp2_language)
        fail("cppfront", node.id + " requires a different Cpp2 language version");
    frontend["dialect"] = "cx";
    frontend["language"] = cpp2_language;
    if (cfg.contains("safety") && cfg.at("safety").value("mode", "") == "legacy")
        fail("safety", "CX Cpp2 requires strict or verified mode throughout " + node.id);
}

void Cppfront::locate(const Path &) {
    // The frontend belongs to the selected host CXC SDK. Cross-target tools
    // cannot supply a foreign executable for a host-side translation step.
    auto selected_driver = fs::canonical(compiler.empty() ? tool("cxc") : compiler);
    Json packaged;
    const auto direct_inventory = selected_driver.parent_path().parent_path() / "share/cxc/sdk.json";
    if (!fs::exists(fs::symlink_status(direct_inventory))) {
        packaged = packaged_cxc_driver(selected_driver);
        if (!packaged.is_null())
            selected_driver = path(packaged.at("driver").get<string>());
    }
    const auto prefix = selected_driver.parent_path().parent_path();
    const auto inventory = local(prefix, "share/cxc/sdk.json", "CXC inventory");
    const auto component = local(prefix, "share/cxc/cpp2.json", "CXC Cpp2 inventory");
    auto [sdk, sdk_digest] = manifest(inventory);
    auto [data, component_digest] = manifest(component);
#ifdef _WIN32
    const string os = "windows", driver = "bin/cxc.exe", program = "libexec/cxc/cppfront.exe";
#else
    const string os = "linux", driver = "bin/cxc", program = "libexec/cxc/cppfront";
#endif
    const string includes = "include/cxc/cpp2", license = "share/cxc/licenses/cppfront-LICENSE";
    if (!field(sdk, "schema", "cxc.sdk.v1") || !field(sdk, "host", os) ||
        !sdk.contains("version") || !sdk.at("version").is_string() ||
        !sdk.contains("files") || !sdk.at("files").is_object() ||
        !data.contains("version") || data.at("version") != sdk.at("version") ||
        !field(data, "schema", "cxc.cpp2.v1") || !field(data, "language", cpp2_language) ||
        !field(data, "executable", program) || !field(data, "include", includes) || !data.contains("revision") ||
        !data.at("revision").is_string() || data.at("revision").get_ref<const string &>().size() != 40 ||
        data.at("revision").get_ref<const string &>().find_first_not_of("0123456789abcdef") != string::npos ||
        !data.contains("files") || !data.at("files").is_object() || data.at("files").size() > 256)
        fail("integrity", "incompatible CXC built-in Cpp2 component: " + u8(component));
    const auto &files = sdk.at("files");
    const auto driver_digest = file_hash(selected_driver);
    if (!field(files, driver.c_str(), driver_digest) ||
        !field(files, "share/cxc/cpp2.json", component_digest) ||
        !fs::equivalent(selected_driver, local(prefix, driver, "CXC driver")))
        fail("integrity", "the built-in Cpp2 component differs from the selected CXC SDK");
    const auto &component_files = data.at("files");
    for (const auto &[name, digest] : component_files.items()) {
        const auto file = local(prefix, name, "CXC Cpp2 input");
        if (!checksum(digest) || !files.contains(name) || files.at(name) != digest ||
            fs::is_symlink(file) || !fs::is_regular_file(file) || fs::canonical(file) != file ||
            file_hash(file) != digest.get_ref<const string &>())
            fail("integrity", "CXC built-in Cpp2 file has changed: " + name);
    }
    executable = local(prefix, program, "CXC Cpp2 frontend");
    include = local(prefix, includes, "CXC Cpp2 headers");
    if (!component_files.contains(program) || !component_files.contains(license) || !runnable(executable))
        fail("integrity", "incomplete CXC built-in Cpp2 frontend");
    Json headers = Json::object();
    for (auto name : {"cpp2util.h", "cpp2regex.h", "cpp2taylor.h", "cpp2ad_stack.h", "cpp2regex.h2",
                      "cpp2taylor.h2"}) {
        auto relative = includes + "/" + name;
        if (!component_files.contains(relative))
            fail("integrity", "missing CXC Cpp2 support header: " + relative);
        headers[name] = component_files.at(relative);
    }
    auto digest = file_hash(executable);
    auto pin = hash(Json::array({"cxc-cpp2/1", cpp2_language, sdk.at("version"), driver_digest,
                                  component_digest, digest, headers}).dump());
    Json details = {{"name", "cppfront"},     {"path", u8(executable)},
                    {"include", u8(include)}, {"executableSha256", digest},
                    {"headers", headers},     {"sha256", pin},
                    {"present", true},        {"executed", false},
                    {"requiredLanguage", cpp2_language}, {"provider", "cxc"}, {"builtin", true},
                    {"revision", data.at("revision")}, {"language", cpp2_language},
                    {"cxcRoot", u8(prefix)}, {"cxcDriver", u8(selected_driver)},
                    {"cxcDriverSha256", driver_digest}, {"cxcVersion", sdk.at("version")},
                    {"cxcSdkManifest", u8(inventory)}, {"cxcSdkManifestSha256", sdk_digest},
                    {"componentManifest", u8(component)},
                    {"componentManifestSha256", component_digest}, {"componentFiles", component_files}};
    if (!packaged.is_null()) {
        details["cxcLauncher"] = packaged.at("launcher");
        details["cxcLauncherSha256"] = packaged.at("launcherSha256");
        details["cxSdkManifest"] = packaged.at("sdkManifest");
        details["cxSdkManifestSha256"] = packaged.at("sdkManifestSha256");
    }
    identity = std::move(details);
}

void Cppfront::probe() {
    if (identity.at("executed") == true)
        return;
    Temp work;
    auto language = run_process(executable, {"-cx-version"}, work.dir);
    if (language.status || trim(language.out) != cpp2_language || !trim(language.err).empty())
        fail("cppfront", "CX Cpp2 requires a translator implementing " + string(cpp2_language) +
                             " in the selected CXC SDK. Repair or install the complete CX/CXC toolchain.");
    auto r = run_process(executable, {"-version"}, work.dir);
    auto line = trim(r.out + r.err);
    line = line.substr(0, line.find_first_of("\r\n"));
    if (r.status != 0 || !line.starts_with("cppfront compiler ") || line.size() > 512)
        fail("cppfront", "unexpected cppfront -version result from " + u8(executable) +
                             " (status " + std::to_string(r.status) + "): " + line.substr(0, 512));
    identity["dialect"] = "cx";
    identity["language"] = cpp2_language;
    identity["minimumSafety"] = "strict";
    identity["version"] = line;
    identity["executed"] = true;
}

Json Cppfront::inspect(const Path &root, const Json &config, bool execute) {
    if (identity.is_null())
        locate(root);
    auto pin = config.value("sha256", "");
    if (!pin.empty() && pin != identity.at("sha256").get<string>())
        fail("pin", "CXC Cpp2 frontend SHA-256 mismatch. Expected " + pin + ", found " +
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
             << "  language  " << cpp2_language << " (strict or verified)\n"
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
