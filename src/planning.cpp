#include "output.hpp"
#include "package_action_graph.hpp"
#include "compile_device.hpp"
#include "native_sources.hpp"
#include "native_generator_preview.hpp"
#include "native_workflow.hpp"
#include "native_resource_outputs.hpp"
#include "native_resource_stage.hpp"
#include "cppfront.hpp"
#include "cross.hpp"
#include "wasm.hpp"
#include "sdk.hpp"
#include "upstream.hpp"
#include <algorithm>
#include <functional>

namespace cx {
Json plan_preview(const Plan &p, const Options &opt, ToolDiscovery discovery) {
    auto data = dependency_graph(p, opt);
    data["format"] = "cx-plan/1";
    data["readOnly"] = true;
    data["profile"] = opt.release ? "release" : "dev";
    data["lockScope"] = "package configuration and selected source releases. Compiler identity is "
                        "verified at execution.";
    auto &steps = data["tasks"] = Json::array();
    auto &permissions = data["permissions"] = Json::array();
    auto &inputs = data["inputs"] = Json::array();
    auto &unknown = data["unknown"] = Json::array();
    auto &tools = data["tools"] = Json::object();
    auto &sources = data["sources"] = Json::array();
    auto &blockers = data["blockers"];
    data["downloads"]=Json::array();
    if(data.at("status")=="blocked"){
        for(const auto& [id,release]:p.missing_sources.items()){
            const auto& src=release.at("source");
            Json needed={{"id",id},{"project",src.at("project")},{"sha256",src.at("sha256")},
                         {"version",release.at("version")},{"available",false}};
            sources.push_back(needed);
            data["downloads"].push_back(needed);
            blockers.push_back(id+" selected source unavailable");
        }
        data["scope"]="blocked package resolution; no accepted action plan";
        return data;
    }
    if(package_only_resolution(p)){
        data["packageOnly"]=true;
        data["status"]="planned";
        data["scope"]="resolved package action graph; no compiler or scheduler actions";
        data["requestedCompiler"]=opt.compiler=="native-strict"?"cxc":opt.compiler;
        return data;
    }
    data["resourceOutputs"]=native_resource_outputs(p);
    data["resourceStaging"]=native_resource_stage_requests(p);
    std::set<string> requested;
    auto require_tool = [&](const string &name) {
        if (discovery == ToolDiscovery::deferred || tools.contains(name))
            return;
        try {
            auto location = tool(name);
            tools[name] = {{"path", u8(location)}, {"present", true}, {"executed", false}};
        } catch (const internal::Failure &e) {
            tools[name] = {{"present", false}, {"executed", false}};
            blockers.push_back(e.what());
        }
    };
    string family;
    try {
        family = choose_compiler(p, opt);
    } catch (const internal::Failure &e) {
        blockers.push_back(e.what());
        if (e.code == "compile_device")
            data["compileDevice"] = {{"status", "blocked"}, {"reason", e.what()}, {"evidence", e.evidence}};
    }
    data["requestedCompiler"] = family.empty() ? "auto" : family;
    if (wasm_target(p.target.id)) {
        auto installed = target_installed(p.target.id);
        data["targetPack"] = {{"id", wasm_pack(p.target.id)},
                              {"installed", installed},
                              {"runner", "wasmtime"},
                              {"compiler", "clang"},
                              {"format", "cx-target/1"}};
        for (auto name :
             {"clang++", "clang-scan-deps", "wasm-ld", "llvm-ar", "wasmtime", "wasm-tools"})
            tools[name] = {
                {"present", installed}, {"executed", false}, {"provider", "wasm32-wasi"}};
        if (!installed)
            data["targetPack"]["install"] = Strings{"cx", "toolchain", "target", "add",      "wasm32-wasi",
                                                    "--from", "DIR",    "--sha256", "DIGEST"};
    } else if (windows_cross(p.target.id) ||
               (host().id == "linux-x64" && p.target.id == "linux-arm64")) {
        const auto &id = p.target.id;
        const bool installed = target_installed(id), windows = windows_cross(id);
        if (!windows && family.empty())
            data["requestedCompiler"] = "gcc";
        data["targetPack"] = {{"id", id},
                              {"installed", installed},
                              {"runner", installed ? target_runner(id) : "planning"},
                              {"compiler", windows ? "cxc" : "gcc"},
                              {"format", "cx-target/1"}};
        const auto names = windows ? Strings{"cxc", "cc1plus", "as", "ar", "ld", "objcopy", "strip"}
                                   : Strings{"aarch64-linux-gnu-g++-16", "qemu-aarch64-static"};
        for (const auto &name : names)
            tools[name] = {{"present", installed}, {"executed", false}, {"provider", id}};
        if (!installed)
            data["targetPack"]["install"] =
                Strings{"cx", "toolchain", "target", "add", id, "--from", "DIR", "--sha256", "DIGEST"};
    } else if (p.target.id == host().id && discovery == ToolDiscovery::installed) {
        const auto name = compiler_tool(family);
        require_tool(name);
        if (family.empty() && name == "cxc")
            data["requestedCompiler"] = "cxc";
        if (family == "clang")
            require_tool("clang-scan-deps");
    }
    if (!data.contains("compileDevice")) {
        auto actual = data.value("requestedCompiler", string("auto"));
        if (actual == "auto") actual.clear();
        try {
            const auto selection = select_compile_device(compile_device_request(p, opt, actual));
            if (selection.configured()) data["compileDevice"] = compile_device_data(selection);
        } catch (const internal::Failure& error) {
            blockers.push_back(error.what());
            data["compileDevice"] = {{"status", "blocked"}, {"reason", error.what()}, {"evidence", error.evidence}};
        }
    }
    for (auto &[id, n] : p.nodes)
        for (auto &[label, gen] : n.cfg.at("generate").items())
            requested.insert("host:" + gen.at("tool").get<string>());
    Cppfront frontend;
    Strings cpp2;
    auto input = [&](const string &owner, const Path &base, const string &relative,
                     const string &kind) {
        auto f = local(base, relative, "planned input");
        bool found = fs::is_regular_file(f);
        if (kind == "source" && f.extension() == ".cpp2")
            cpp2.push_back(relative);
        inputs.push_back(
            {{"package", owner}, {"file", relative}, {"kind", kind}, {"present", found}});
        if (!found)
            blockers.push_back(owner + " needs " + relative);
    };
    auto generate = [&](const Node &n, const string &label, const Json &gen, bool header) {
        auto id = "generate/" + n.id + "/" + label;
        auto program =
            header ? gen.at("program").get<string>() : "host:" + gen.at("tool").get<string>();
        auto cache = gen.value("cache", false);
        bool isolated = header || cache || gen.value("sandbox", false);
#ifndef _WIN32
        if (isolated)
            require_tool("bwrap");
#endif
        Strings edges;
        if (header) {
            require_tool(program);
            input(n.id, p.root, gen.at("script").get<string>(), "generator-script");
        } else
            edges.push_back("product/" + program);
        for (auto &file : gen.value("inputs", Strings{}))
            input(n.id, header ? p.root : n.dir, file, "generator-input");
        permissions.push_back({{"step", id},
                               {"flag", "--allow-tools"},
                               {"program", program},
                               {"isolated", isolated},
                               {"network", isolated ? "denied" : "inherited"}});
        steps.push_back({{"id", id},
                         {"kind", header ? "header-generator" : "module-generator"},
                         {"needs", edges},
                         {"program", program},
                         {"output", gen.at("output")},
                         {"provides", gen.value("provides", "")},
                         {"cacheable", cache}});
        if (!cache)
            unknown.push_back(
                {{"step", id}, {"reason", "opaque generator, executes on every build"}});
        return id;
    };
    for (const auto &id : p.order) {
        const auto &n = p.nodes.at(id);
        if (n.registry.is_object()) {
            auto &source = n.registry.at("release").at("source");
            bool cached = inside(p.root / ".cx/store", n.dir);
            sources.push_back({{"id", id},
                               {"sha256", source.at("sha256")},
                               {"project", source.at("project")},
                               {"available", true},
                               {"location", cached ? "cache" : "local checkout"},
                               {"fetchToCache", !cached}});
        }
        auto native = n.cfg.contains("native");
        bool link = false;
        Strings prerequisites;
        cpp2.clear();
        auto translate = [&] {
            if (cpp2.empty())
                return;
            if (discovery == ToolDiscovery::installed)
                try {
                    tools["cppfront"] =
                        frontend.inspect(p.root, n.cfg.value("cppfront", Json::object()), false);
                } catch (const internal::Failure &e) {
                    tools["cppfront"] = {{"present", false}, {"executed", false}};
                    blockers.push_back(e.what());
                }
            auto step = "cppfront/" + id;
            steps.push_back(
                {{"id", step},
                 {"kind", "cppfront"},
                 {"language", cpp2_language},
                 {"minimumSafety", "strict"},
                 {"needs", prerequisites},
                 {"sources", cpp2},
                 {"mode", n.cfg.value("cppfront", Json::object()).value("mode", "mixed")}});
            prerequisites = {step};
        };
        if (imported_source(n)) {
            const auto &api = n.registry.at("interface");
            for (auto &f : api.at("sources"))
                input(id, n.dir / "src", f.get<string>(), "source");
            sources.back()["interface"] = api;
            sources.back()["upstream"] = n.registry.at("upstream");
            if (api.at("sources").empty()) {
                Strings needs;
                for (auto &dep : n.deps)
                    needs.push_back("product/" + dep);
                steps.push_back({{"id", "product/" + id},
                                 {"kind", api.value("kind", "headers")},
                                 {"needs", needs}});
                continue;
            }
        } else if (native) {
            auto &target = n.cfg.at("native");
            if (target.contains("generateHeader"))
                prerequisites.push_back(generate(n, "header", target.at("generateHeader"), true));
            if (const auto *specification = native_generators(target, opt.release)) {
                // Validate exactly the selected declarations; this is read-only
                // planning, not permission to run a generator.
                auto projected = project_native_generator_preview(
                    p.root, id, generator_plan(p.root, *specification));
                for (const auto &f : native_sources(target, opt.release)) {
                    const auto file = f.get<string>();
                    projected.observe(p.root, id, file, "source");
                    if (path(file).extension() == ".cpp2") cpp2.push_back(file);
                }
                for (auto &row : projected.tasks) steps.push_back(std::move(row));
                for (auto &row : projected.permissions) permissions.push_back(std::move(row));
                for (auto &row : projected.inputs) inputs.push_back(std::move(row));
                for (auto &row : projected.blockers) blockers.push_back(std::move(row));
                prerequisites.insert(prerequisites.end(), projected.prerequisites.begin(),
                                     projected.prerequisites.end());
            } else {
                for (auto &f : native_sources(target, opt.release))
                    input(id, p.root, f.get<string>(), "source");
            }
            if (target.contains("precompile")) {
                auto name = "prefix/" + id;
                steps.push_back({{"id", name},
                                 {"kind", "precompiled-headers"},
                                 {"needs", prerequisites},
                                 {"groups", target.at("precompile")}});
                prerequisites.push_back(name);
            }
            translate();
            link = true;
        } else {
            for (auto &[label, gen] : n.cfg.at("generate").items())
                prerequisites.push_back(generate(n, label, gen, false));
            Strings files;
            auto dir = n.dir / "src";
            if (fs::is_symlink(dir))
                fail("path", "symlinked source directory " + id);
            if (fs::is_directory(dir))
                for (auto &e : fs::recursive_directory_iterator(dir)) {
                    if (fs::is_symlink(e.path()))
                        fail("path", "symlink in source tree " + id);
                    static const std::set<Path> code = {".cpp", ".cc",  ".cxx", ".cppm",
                                                        ".ixx", ".mpp", ".cu",  ".cpp2"};
                    if (e.is_regular_file() && code.contains(e.path().extension()))
                        files.push_back(u8(e.path().lexically_relative(n.dir)));
                }
            std::sort(files.begin(), files.end());
            for (auto &f : files)
                input(id, n.dir, f, "source");
            translate();
            link = fs::is_regular_file(dir / "main.cpp") || fs::is_regular_file(dir / "main.cu") ||
                   fs::is_regular_file(dir / "main.cpp2");
            if (files.empty() && prerequisites.empty())
                blockers.push_back(id + " has no C++ sources");
            auto scan = "scan/" + id;
            steps.push_back({{"id", scan}, {"kind", "module-scan"}, {"needs", prerequisites}});
            unknown.push_back(
                {{"step", scan},
                 {"reason",
                  "module providers, imports and header lookups require the compiler scan"}});
            prerequisites = {scan};
        }
        for (auto &dep : n.deps)
            prerequisites.push_back("product/" + dep);
        for (auto &dep : n.dev_deps)
            prerequisites.push_back("product/" + dep);
        steps.push_back({{"id", "compile/" + id},
                         {"kind", "compile-group"},
                         {"needs", prerequisites},
                         {"platform", n.is_host ? host().id : p.target.id},
                         {"cpp", n.cfg.at("cpp")}});
        bool root = std::find(p.roots.begin(), p.roots.end(), id) != p.roots.end();
        if (requested.contains(id) && !link)
            blockers.push_back(id + " requires src/main.cpp or src/main.cpp2 for its generator");
        steps.push_back({{"id", "product/" + id},
                         {"kind", native ? n.cfg.at("native").value("kind", "native")
                                  : link && (root || requested.contains(id)) ? "link"
                                                                             : "library-modules"},
                         {"needs", Strings{"compile/" + id}}});
    }
    data["status"] = !blockers.empty()      ? "blocked"
                     : !permissions.empty() ? "permission-required"
                                            : "planned";
    data["scope"] = "static package and transformation graph before compiler discovery";
    data["downloads"] = Json::array();
    for (auto &[id, release] : p.missing_sources.items()) {
        auto &source = release.at("source");
        Json needed = {
            {"id", id},
            {"project", source.at("project")},
            {"sha256", source.at("sha256")},
            {"version", release.at("version")},
            {"available", false},
            {"transport", release.value("transport", "cx-index checkout or offline bundle")}};
        sources.push_back(needed);
        data["downloads"].push_back(needed);
        unknown.push_back(
            {{"package", id}, {"reason", "source manifest and transitive inputs are unavailable"}});
    }
    return data;
}
} // namespace cx
