#include "manifest.hpp"
#include <iostream>
#include "cross.hpp"
#include "wasm.hpp"
#include "vendor.hpp"
#ifdef _WIN32
#include "windows.hpp"
#include "upstream.hpp"
#include <archive.h>
#include <archive_entry.h>
#endif
#include <algorithm>

namespace cx {
namespace {
void copy_package(const Path &dir, const Path &dest) {
    fs::create_directories(dest);
    for (const auto &f : fs::directory_iterator(dir)) {
        auto name = u8(f.path().filename());
        if (package_metadata(name) || name == "README.md") {
            if (fs::is_symlink(f.path()) || !f.is_regular_file())
                fail("pack", "invalid package file " + name);
            fs::copy_file(f.path(), dest / f.path().filename());
        }
    }
    fs::copy(dir / "src", dest / "src",
             fs::copy_options::recursive | fs::copy_options::skip_symlinks);
}

Json inventory(const Path &stage) {
    Json files = Json::object();
    for (auto &item : fs::recursive_directory_iterator(stage)) {
        if (fs::is_symlink(item.path()))
            fail("pack", "symlinks are not permitted in distribution inputs");
        if (!item.is_regular_file())
            continue;
        auto name = u8(item.path().filename()), key = u8(item.path().lexically_relative(stage));
        if (name == ".env" || name.starts_with(".env.") || name.ends_with(".pem") ||
            name.ends_with(".p12") || name.ends_with(".key") || name == "id_rsa" ||
            key.contains("/.git/"))
            fail("pack", "sensitive file name in distribution: " + key);
        files[key] = {{"bytes", item.file_size()}, {"sha256", file_hash(item.path())}};
    }
    return files;
}
Json downstream(const Path &stage, const Node &node, const Options &opt, const Json &compiler) {
    Temp consumer;
    string name = node.cfg.at("name");
    Json config = {{"name", "cx-consumer-check"},
                   {"version", "0.0.0"},
                   {"cpp", node.cfg.at("cpp")},
                   {"requires", node.cfg.at("requires")},
                   {"dependencies", {{name, node.cfg.at("version")}}}};
    auto manifest = emit_toml(manifest_document(config));
    write(consumer.dir / "cx.toml", manifest);
    string source;
    for (auto &module : node.cfg.at("exports"))
        source += "import " + module.get<string>() + ";\n";
    source += opt.with.empty() ? "int main() { return 0; }\n" : read(fs::canonical(path(opt.with)));
    write(consumer.dir / "src/main.cpp", source);
    auto run = [&](Strings args) {
        Strings envelope = {"CX_INDEX=" + u8(stage / "cx-index"),
                            "CX_SOURCE_ROOT=" + u8(stage / "sources"), u8(this_exe())};
        envelope.insert(envelope.end(), args.begin(), args.end());
        envelope.insert(envelope.end(), {"--offline", "--release", "--compiler",
                                         compiler.at("family").get<string>()});
        if (opt.jobs > 0)
            envelope.insert(envelope.end(), {"-j", std::to_string(opt.jobs)});
#ifdef _WIN32
        return invoke_environment(
            this_exe(), Strings(envelope.begin() + 3, envelope.end()), consumer.dir,
            "isolated downstream " + args.at(0),
            {{"CX_INDEX", u8(stage / "cx-index")}, {"CX_SOURCE_ROOT", u8(stage / "sources")}});
#else
        return invoke(tool("env"), envelope, consumer.dir, "isolated downstream " + args.at(0));
#endif
    };
    run({"fetch"});
    run({"build", "--locked"});
    if (opt.allow_tests)
        run({"run", "--locked", "--sandbox", "--timeout", "30"});
    return {
        {"status", "passed"},
        {"consumer", opt.with.empty() ? "import all public modules" : "explicit consumer source"},
        {"sourceSha256", hash(source)},
        {"modules", node.cfg.at("exports")},
        {"compile", true},
        {"link", true},
        {"execution", opt.allow_tests ? "passed" : "not-run"},
        {"offline", true}};
}
// Preserve releases acquired from other projects, with their own owner, namespace
// and source location. Only the closure used by the new package enters the archive.
void prepare_library(const Plan &plan, const Options &opt, const Node &node, const Path &stage,
                     Json &desc) {
    const auto &cfg = node.cfg;
    string name = cfg.at("name");
    Options index;
    index.command = "pack";
    index.arg = "add";
    index.project_id = name;
    index.owner = "local";
    index.selector = node.alias;
    index.index_dir = u8(stage / "cx-index");
    Json records = {{"format", "cx-index/1"}, {"packages", Json::object()}};
    std::set<string> paths;
    for (const auto &[id, n] : plan.nodes) {
        if (n.is_host || !n.tools.empty())
            fail("pack", "generated library requires exported generated sources: " + id);
        Path dest;
        if (!n.registry.is_null()) {
            if (n.registry.contains("upstream"))
                continue;
            auto &release = n.registry.at("release");
            auto &source = release.at("source");
            auto root = local(stage / "sources", source.at("project"), "dependency project");
            dest = source.at("path") == "." ? root
                                            : local(root, source.at("path"), "dependency folder");
            records["packages"][n.cfg.at("name").get<string>()] = {
                {"owner", n.registry.at("owner")}, {"versions", Json::array({release})}};
        } else {
            auto relative = n.dir.lexically_relative(plan.root);
            dest = stage / "sources" / name / relative;
        }
        if (!paths.insert(u8(dest.lexically_normal())).second)
            fail("pack", "overlapping delivery paths at " + id);
        copy_package(n.dir, dest);
        if (source_digest(dest) != source_digest(n.dir))
            fail("pack", "source changed while packaging " + id);
    }
    write(stage / "cx-index/index.json", records.dump(2) + "\n");
    maintain_index(index);
    fs::remove(stage / "cx-index/.cx-index.lock");
    desc["exports"] = cfg.at("exports");
    desc["downstream"] = downstream(stage, node, opt, desc.at("compiler"));
    desc["abi"] = {{"format", "module source"},
                   {"binaryReuse", false},
                   {"coverage", "consumer compile and link only"}};
}
Json materials(const Plan &plan) {
    Json components = Json::array();
    for (auto &id : plan.order) {
        auto &n = plan.nodes.at(id);
        Json item = {{"id", id},
                     {"name", n.cfg.at("name")},
                     {"version", n.cfg.at("version")},
                     {"license", n.cfg.value("license", "NOASSERTION")},
                     {"role", n.is_host ? "host" : "target"},
                     {"dependencies", n.deps},
                     {"buildDependencies", n.tools}};
        if (n.registry.is_object()) {
            item["registry"] = n.registry;
            if (n.registry.contains("upstream") && n.registry.at("upstream").contains("license"))
                item["license"] = n.registry.at("upstream").at("license");
        } else if (fs::is_directory(n.dir / "src") && !n.cfg.contains("native"))
            item["sourceSha256"] = source_digest(n.dir);
        components.push_back(item);
    }
    return {{"format", "cx-materials/1"}, {"target", plan.target.id}, {"components", components}};
}
} // namespace
int publish(const Options &opt) {
    Options request = opt;
    request.arg = "add";
    if (!opt.dry && (opt.owner.empty() || opt.project_id.empty() || opt.index_dir.empty()))
        fail(
            "publish",
            "use --dry-run or provide --index-dir, --owner and --project for a local index update");
    if (opt.allow_tests && opt.with.empty())
        fail("publish", "--run-consumer needs --consumer FILE");
    Project project(fs::current_path());
    Strings members = project.meta.at("publish").get<Strings>();
    if (!opt.selector.empty())
        members = {opt.selector};
    else if (!project.multi)
        members = {project.current};
    if (members.empty())
        fail("publish", "select a library with -p or declare publish in cx.toml");
    if (members.size() != 1 && (!opt.with.empty() || !opt.baseline.empty()))
        fail("publish", "select one package with -p for a specific compatibility check");
    Temp tmp;
    if (opt.dry) {
        if (!request.index_dir.empty()) {
            auto entry = path(request.index_dir) / "index.json";
            if (fs::is_symlink(entry))
                fail("publish", "index.json must not be a symlink");
            if (fs::is_regular_file(entry))
                fs::copy_file(entry, tmp.dir / "index.json");
        }
        if (request.owner.empty())
            request.owner = "preview";
        if (request.project_id.empty())
            request.project_id = "preview";
        request.index_dir = u8(tmp.dir);
    }
    Json report = {{"format", "cx-publication/1"}, {"dryRun", opt.dry},
                   {"owner", request.owner},       {"project", request.project_id},
                   {"sources", Json::object()},    {"packages", Json::object()},
                   {"warnings", Json::array()}};
    for (auto &id : members) {
        if (!project.dirs.contains(id))
            fail("publish", "unknown workspace member: " + id);
        auto &folder = project.dirs.at(id);
        if (fs::is_regular_file(folder / "src/main.cpp") ||
            fs::is_regular_file(folder / "src/main.cpp2"))
            fail("publish", "use cx pack for executable packages");
        Strings args = {"pkg","pack", "-p", id, "--offline", "--release", "--json", "--dry-run"};
        if (!opt.compiler.empty())
            args.insert(args.end(), {"--compiler", opt.compiler});
        if (opt.locked)
            args.push_back("--locked");
        if (opt.jobs)
            args.insert(args.end(), {"-j", std::to_string(opt.jobs)});
        if (!opt.baseline.empty())
            args.insert(args.end(), {"--api-since", opt.baseline});
        if (!opt.with.empty())
            args.insert(args.end(), {"--consumer", opt.with});
        if (opt.allow_tests)
            args.emplace_back("--run-consumer");
        auto result = run_process(this_exe(), args, fs::current_path());
        if (result.status)
            fail("publish", "package checks failed for " + id + "\n" + result.err);
        auto pack = Json::parse(result.out);
        if (pack.at("kind") != "source" || pack.at("downstream").at("status") != "passed")
            fail("publish", "no verified library for " + id);
        Json item = {
            {"name", pack.at("name")},
            {"version", pack.at("version")},
            {"license", pack.at("license")},
            {"downstream", pack.at("downstream")},
            {"compiler", pack.at("compiler")},
            {"files", pack.at("files")},
            {"exports", pack.at("exports")},
            {"abi", pack.at("abi")},
            {"materials", pack.at("materials")},
            {"behavior", opt.allow_tests ? "passed" : "not-run"},
            {"cost", "not-run"},
            {"binaryCompatibility", "not-tested"},
            {"api", pack.contains("apiComparison") ? pack.at("apiComparison") : Json("not-run")}};
        for (auto &component : item.at("materials").at("components")) {
            if (!component.contains("sourceSha256"))
                continue;
            string key = component.at("id");
            auto &checked = report["sources"][key];
            if (!checked.is_null() && checked != component.at("sourceSha256"))
                fail("stale", "source changed: " + key);
            if (checked.is_null()) {
                if (!read_manifest(project.dirs.at(key)).at("package").contains("version")) {
                    if (!opt.dry)
                        fail("publish", "set an explicit package.version for " + key);
                    report["warnings"].push_back(key + ": missing explicit package.version");
                }
                if (component.at("license") == "NOASSERTION" || component.at("license") == "") {
                    if (opt.strict)
                        fail("publish", "missing license metadata for " + key);
                    report["warnings"].push_back(key + ": missing package.license");
                }
            }
            checked = component.at("sourceSha256");
        }
        report["packages"][id] = std::move(item);
    }
    auto status = publish_index(request, report);
    if (opt.json)
        std::cout << report.dump(2) << "\n";
    else {
        for (auto &warning : report.at("warnings"))
            std::cerr << " Warning  " << warning.get<string>() << "\n";
        for (auto &[id, info] : report.at("packages").items())
            std::cout << "Verified  " << id << "  consumer compile + link, execution "
                 << info.at("behavior").get<string>() << ", API "
                 << (info.at("api").is_object() ? "checked" : "not run") << "\n";
        for (auto &name : report.at("added"))
            std::cout << (opt.dry ? "Proposed  " : " Indexed  ") << name.get<string>() << "\n";
        if (opt.dry)
            std::cout << "Dry run complete. No index or source snapshot published.\n";
        else
            std::cout << "Local index  " << u8(fs::absolute(path(opt.index_dir)) / "index.json") << "\n";
    }
    return status;
}
namespace {
void split_symbols(const Path &stage, const string &key, const Options &opt, Json &description) {
    auto executable = stage / path(key);
    string debug = u8(executable.filename()) + ".debug";
    auto folder = stage / "debug";
    fs::create_directories(folder);
    auto binary = windows_cross(opt.target) ? mingw_tool(opt.target_root, "objcopy")
                  : opt.target_root.empty() ? tool("objcopy")
                                            : opt.target_root / "bin/aarch64-linux-gnu-objcopy";
    if (!fs::is_regular_file(binary) && !opt.target_root.empty())
        binary = opt.target_root / "usr/aarch64-linux-gnu/bin/objcopy";
    if (!fs::is_regular_file(binary))
        fail("pack", "the selected target pack lacks objcopy");
    invoke(binary, {"--only-keep-debug", u8(executable), debug}, folder, "extract debug symbols");
    invoke(binary, {"--strip-debug", "--add-gnu-debuglink=" + debug, u8(executable)}, folder,
           "link separate debug information");
    description["debug"] = {{"file", "debug/" + debug},
                            {"sha256", file_hash(folder / path(debug))},
                            {"format", "gnu_debuglink"}};
}
Json smoke_archive(const Path &archive, const Path &folder, const Json &description,
                   const Options &opt) {
    // Only extract the just-built archive. There is no path for ingesting external archives here.
#ifdef _WIN32
    extract_archive(archive, folder, false);
#else
    fs::create_directories(folder);
    invoke(tool("tar"), {"-xf", u8(archive), "--no-same-owner"}, folder,
           "extract staged application");
#endif
    auto inventory_now = inventory(folder);
    inventory_now.erase("package.json");
    if (inventory_now != description.at("files") ||
        Json::parse(read(folder / "package.json")) != description)
        fail("pack", "archive contents differ from the staged inventory");
    int timeout = opt.timeout ? opt.timeout : 30;
    internal::ProcessResult run{};
    if (wasm_target(opt.target)) {
        auto settings = opt;
        settings.timeout = timeout;
        settings.isolated = true;
        auto module = folder / path(description.at("executable"));
        validate_wasm(opt.target_root, module, opt.target);
        run = run_job(module, opt.passthrough, folder, settings, true);
    } else {
#ifdef _WIN32
        Strings args = {"__winjob", std::to_string(timeout), "smoke", "-",
                        u8(folder / path(description.at("executable")))};
        args.insert(args.end(), opt.passthrough.begin(), opt.passthrough.end());
        run = run_process(this_exe(), args, folder);
#else
        Strings args = {"--kill-after=2s",
                        std::to_string(timeout) + "s",
                        u8(tool("bwrap")),
                        "--die-with-parent",
                        "--unshare-all",
                        "--new-session",
                        "--clearenv",
                        "--setenv",
                        "LC_ALL",
                        "C.UTF-8",
                        "--setenv",
                        "PATH",
                        "/usr/bin",
                        "--ro-bind",
                        "/usr",
                        "/usr",
                        "--dev",
                        "/dev",
                        "--proc",
                        "/proc",
                        "--tmpfs",
                        "/tmp"};
        for (auto name : {"/lib", "/lib64", "/etc/ld.so.cache"})
            if (fs::exists(name))
                args.insert(args.end(), {"--ro-bind", name, name});
        args.insert(args.end(), {"--ro-bind", u8(folder), "/app", "--chdir", "/app"});
        if (!opt.target_root.empty()) {
            args.insert(args.end(), {"--ro-bind", u8(opt.target_root), "/cx-target", "--",
                                     "/cx-target/bin/qemu-aarch64-static", "-L",
                                     "/cx-target/usr/aarch64-linux-gnu"});
        } else
            args.push_back("--");
        args.push_back("/app/" + description.at("executable").get<string>());
        args.insert(args.end(), opt.passthrough.begin(), opt.passthrough.end());
        run = run_process(tool("timeout"), args, folder);
#endif
    }
    if (run.status)
        fail("smoke", "unpacked application failed with exit " + std::to_string(run.status) +
                          (run.err.empty() ? string{} : "\n" + run.err.substr(0, 2048)));
    if (!opt.expected_stdout.empty()) {
        auto expected = read(path(opt.expected_stdout));
        if (expected != run.out)
            fail("smoke", "unpacked application stdout mismatch. Expected " + hash(expected) +
                              ", observed " + hash(run.out));
    }
    return {{"status", "passed"},
            {"scope", "unpacked application and resources, private network, no source tree"},
            {"archiveSha256", file_hash(archive)},
            {"exitCode", run.status},
            {"argumentsSha256", hash(Json(opt.passthrough).dump())},
            {"stdoutSha256", hash(run.out)},
            {"stderrSha256", hash(run.err)},
            {"expectedStdoutChecked", !opt.expected_stdout.empty()},
            {"timeoutSeconds", timeout},
            {"execution", target_runner(opt.target)}};
}
} // namespace

int package_output(const Plan &plan, const Options &opt, const Path &app) {
    if (plan.roots.size() != 1)
        fail("pack", "select one package at a time with -p");
    const auto &node = plan.nodes.at(plan.roots.front());
    const auto &cfg = node.cfg;
    string name = cfg.at("name"), version = cfg.at("version");
    bool is_app = !app.empty();
    if (!is_app && (opt.smoke || opt.static_runtime || opt.split_debug))
        fail("pack", "--smoke, --split-debug and --static-runtime require an application");
    if (windows_cross(plan.target.id) && opt.smoke)
        fail("pack", "use the Windows SDK for --smoke. Linux cannot isolate a Windows program");
    if (is_app && (!opt.with.empty() || opt.allow_tests || !opt.baseline.empty()))
        fail("pack", "consumer and public API checks require a library");
    auto out = opt.out.empty() ? local(plan.root, ".cx/dist", "dist") : fs::absolute(path(opt.out));
    auto file = out / (name + "-" + version + (is_app ? "-" + plan.target.id : "-src") + ".tar");
    Json description = {{"format", "cx-distribution/1"},
                        {"name", name},
                        {"version", version},
                        {"kind", is_app ? "executable" : "source"},
                        {"metadataTarget", plan.target.id}};
    Temp temp;
    auto stage = temp.dir / "stage";
    fs::create_directory(stage);
    auto state = load_snapshot(plan.root, "build");
    description["compiler"] = state.at("compiler");
    description["profile"] = opt.release ? "release" : "dev";
    description["actions"] = Json::array();
    for (auto &unit : state.at("units"))
        description["actions"].push_back({{"source", unit.at("label")}, {"key", unit.at("key")}});
    description["license"] = cfg.value("license", "NOASSERTION");
    if (is_app) {
        bool web = wasm_target(plan.target.id);
        const bool pe = plan.target.os == "windows";
        string executable = "bin/" + name + (web ? ".wasm" : pe ? ".exe" : "");
#ifndef _WIN32
        // Preserve the original relative paths used by $ORIGIN for native shared libraries.
        if (!web && !pe && node.cfg.contains("native")) {
            for (auto &[member, other] : plan.nodes) {
                auto &n = other.cfg.at("native");
                if (n.at("kind") != "shared" || !state.at("outputs").contains(member))
                    continue;
                auto lib = path(state.at("outputs").at(member).get<string>());
                string profile = opt.release ? "release" : "dev";
                auto dest =
                    local(stage, "bin/" + other.alias + "/" + profile + "/" + u8(lib.filename()),
                          "payload library");
                fs::create_directories(dest.parent_path());
                fs::copy_file(lib, dest);
                executable = "bin/" + node.alias + "/" + profile + "/" + name;
                description["bundledLibraries"].push_back(u8(dest.lexically_relative(stage)));
            }
        }
#endif
        auto payload = local(stage, executable, "payload executable");
        fs::create_directories(payload.parent_path());
        fs::copy_file(app, payload);
        if (opt.split_debug)
            split_symbols(stage, executable, opt, description);
        if (web) {
            description["runtimeLibraries"] = Json::array();
            description["execution"] = "wasmtime";
            description["wasm"] = state.at("compiler").at("wasm");
        } else if (pe) {
            description["runtimeLibraries"] = windows_imports(payload);
#ifdef _WIN32
            windows_copy_libraries(app, payload.parent_path());
#else
            for (const auto &dll : windows_libraries(
                     app, {app.parent_path(), opt.target_root / "x86_64-w64-mingw32/bin"}))
                fs::copy_file(dll, payload.parent_path() / dll.filename());
#endif
            for (auto &entry : fs::directory_iterator(payload.parent_path()))
                if (entry.is_regular_file() && entry.path() != payload)
                    description["bundledLibraries"].push_back(
                        u8(entry.path().lexically_relative(stage)));
        } else {
            auto dynamic =
                invoke(tool("readelf"), {"-d", u8(payload)}, stage, "inspect ELF dependencies");
            Strings needed;
            size_t pos = 0;
            while ((pos = dynamic.find("(NEEDED)", pos)) != string::npos) {
                auto a = dynamic.find('[', pos), b = dynamic.find(']', a);
                if (a == string::npos || b == string::npos)
                    break;
                needed.push_back(dynamic.substr(a + 1, b - a - 1));
                pos = b + 1;
            }
            description["runtimeLibraries"] = needed;
        }
        description["staticCompilerRuntime"] = opt.static_runtime;
        description["executable"] = executable;
        description["sha256"] = file_hash(payload);
        if (cfg.contains("resources"))
            for (auto &resource : cfg.at("resources")) {
                string relative = resource;
                auto from = local(node.dir, relative, "resource");
                auto to = local(stage / "resources", relative, "resource");
                if (!fs::is_regular_file(from) || fs::is_symlink(node.dir / path(relative)))
                    fail("pack", "invalid resource " + relative);
                fs::create_directories(to.parent_path());
                fs::copy_file(from, to);
            }
    } else
        prepare_library(plan, opt, node, stage, description);
    if ((!opt.dry || opt.locked) && fs::is_regular_file(plan.root / "cx.lock")) {
        auto lock = Json::parse(read(plan.root / "cx.lock"));
        auto key = request_key(plan.target, plan.roots, opt);
        Json selection = {{"format", 1}, {"requests", {{key, lock.at("requests").at(key)}}}};
        write(stage / "cx.lock", selection.dump(2) + "\n");
    }
    for (auto license : {"LICENSE", "LICENSE.md", "COPYING"}) {
        auto f = node.dir / license;
        if (fs::is_regular_file(f) && !fs::is_symlink(f))
            fs::copy_file(f, stage / license);
    }
    if (opt.api_check) {
        auto &comparison = opt.api_check->at("comparison");
        for (auto &[name, expected] : opt.api_check->at("files").items())
            if (!fs::is_regular_file(path(name)) || file_hash(path(name)) != expected.get<string>())
                fail("stale", "source changed after API preflight");
        description["apiComparison"] = {
            {"baseline", comparison.at("baseline")},     {"candidate", comparison.at("candidate")},
            {"breaking", comparison.at("breaking")},     {"review", comparison.at("review")},
            {"compiler", opt.api_check->at("compiler")}, {"scope", comparison.at("scope")}};
        write(stage / "api-changes.json", comparison.dump(2) + "\n");
    }
    auto sbom = materials(plan);
    for (auto &entry : sbom.at("components"))
        if (!is_app && entry.contains("sourceSha256")) {
            auto key = entry.at("id").get<string>();
            const auto &checked = plan.nodes.at(key);
            auto inner = stage / "sources" / name / checked.dir.lexically_relative(plan.root);
            if (entry.at("sourceSha256") != source_digest(inner))
                fail("stale", "library source changed during downstream verification: " + key);
        }
    write(stage / "sbom.json", sbom.dump(2) + "\n");
    description["materials"] = std::move(sbom);
    description["files"] = inventory(stage);
    write(stage / "package.json", description.dump(2) + "\n");
    if (opt.dry && !opt.smoke) {
        std::cout << description.dump(2) << "\n";
        return 0;
    }
    auto built = temp.dir / "package.tar";
#ifdef _WIN32
    std::unique_ptr<archive, decltype(&archive_write_free)> stream(archive_write_new(),
                                                                   archive_write_free);
    auto tar = stream.get();
    if (!tar || archive_write_set_format_pax_restricted(tar) != ARCHIVE_OK ||
        archive_write_open_filename_w(tar, built.c_str()) != ARCHIVE_OK)
        fail("pack", "cannot open output archive");
    auto table = inventory(stage);
    for (auto &[key, _] : table.items()) {
        std::unique_ptr<archive_entry, decltype(&archive_entry_free)> owner(archive_entry_new(),
                                                                            archive_entry_free);
        auto entry = owner.get();
        auto file = stage / path(key);
        auto bytes = read(file);
        archive_entry_set_pathname_utf8(entry, key.c_str());
        archive_entry_set_size(entry, bytes.size());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, file.extension() == ".exe" ? 0755 : 0644);
        archive_entry_set_mtime(entry, 0, 0);
        archive_entry_set_uid(entry, 0);
        archive_entry_set_gid(entry, 0);
        if (archive_write_header(tar, entry) != ARCHIVE_OK ||
            archive_write_data(tar, bytes.data(), bytes.size()) !=
                static_cast<la_ssize_t>(bytes.size()) ||
            archive_write_finish_entry(tar) != ARCHIVE_OK)
            fail("pack", "failed writing " + key);
    }
    if (archive_write_close(tar) != ARCHIVE_OK)
        fail("pack", "failed finalizing archive");
    stream.reset();
#else
    invoke(tool("tar"),
           {"--sort=name", "--mtime=@0", "--owner=0", "--group=0", "--numeric-owner",
            "--format=gnu", "--mode=go-w", "-cf", u8(built), "."},
           stage, "package archive");
#endif
    if (opt.smoke)
        description["verification"] = smoke_archive(built, temp.dir / "unpacked", description, opt);
    if (opt.dry) {
        std::cout << description.dump(2) << "\n";
        return 0;
    }
    fs::create_directories(out);
    if (fs::is_symlink(file))
        fail("pack", "refusing to replace a symlink");
    write(file, read(built));
    if (opt.json) {
        description["archive"] = {{"path", u8(file)}, {"sha256", file_hash(file)}};
        std::cout << description.dump(2) << "\n";
    } else
        std::cout << u8(file) << "\nsha256:" << file_hash(file) << "\n";
    return 0;
}
} // namespace cx
