#include "native_sdk_discovery.hpp"
#include <iostream>
#include "manifest.hpp"
#include "cxlib_wait.hpp"
#include "programs.hpp"
#include "cross.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include "wasm.hpp"
#include "parallel.hpp"
#include <algorithm>

namespace cx {
// Show is a discovery-only action, not a build identity request. A single
// real producer query validates exactly the selected component closure; no
// whole driver digest or external SDK search is needed here.
int native_sdk_show(const Options& opt,const Strings& components) {
    const auto selected=native_sdk_components(components);
    if(host().id!="linux-x64" || (!opt.target.empty() && opt.target!="linux-x64"))
        fail("compiler","the Native SDK assembly supports only the local Linux x64 target");
    const auto driver=tool("cxc");
    const auto selection=discover_native_sdk(driver,opt.target,selected);
    Json info={{"family","cxc"},{"version",selection.identity.version},{"triple",selection.report.at("triple")},
        {"engine","native"},{"engineVersion",nullptr},{"frontend","CXCfronted"},
        {"frontendIdentityScope","native-cxc-in-process"},{"nativeSdk",selection.report},
        {"driver",u8(driver)},{"execution",target_runner(opt.target)},{"scanner",nullptr},{"std",nullptr},
        {"manifest","TOML 1.0"},{"parser",manifest_parser_name}};
    if(opt.json)std::cout<<info.dump(2)<<"\n";
    else for(const auto& [key,value]:info.items())
        std::cout<<key<<"  "<<(value.is_string()?value.get<string>():value.dump())<<"\n";
    return 0;
}
int environment(const Options &opt) {
    if ((opt.command == "toolchain" && !opt.action.empty()) ||
        (opt.command == "target" && (opt.action == "add" || opt.action == "verify")))
        return manage_sdk(opt);
    if (opt.command == "target") {
        Json list = Json::array();
        for (auto info : target_catalog()) {
            const auto id = info.at("id").get<string>();
            bool here = id == host().id;
            info["native"] = here;
            auto installed = target_installed(id);
            info["installed"] = installed;
            info["execution"] = installed ? target_runner(id) : "planning";
            list.push_back(info);
            if (!opt.json)
                std::cout << (here ? "* " : "  ") << id
                     << (here                             ? "  native host"
                         : installed && wasm_target(id)   ? "  cross compile + Wasmtime"
                         : installed && windows_cross(id) ? "  cross compile, " + target_runner(id)
                         : installed                      ? "  cross compile + QEMU"
                                                          : "  planning only")
                     << "\n";
        }
        if (opt.json)
            std::cout << list.dump(2) << "\n";
        return 0;
    }
    if(opt.command=="toolchain")return native_sdk_show(opt,{});
    auto name = opt.command == "pin" && !opt.arg.empty() ? opt.arg : opt.compiler;
    Compiler compiler(name, {}, opt.command == "pin" ? opt.target : "");
    if (opt.command == "pin") {
        Project p(fs::current_path());
        auto file = p.root / "cx.toolchain.toml";
        string prefix = "# Managed by cx pin. SHA-256 ";
        auto cache = local(p.root, ".cx", "cache");
        fs::create_directories(cache);
        Lock lock(cache / "build.lock");
        auto sdk = opt.lib ? active_sdk() : "";
        if (opt.lib && sdk.empty())
            fail("pin", "run cx +<installed-id> pin --sdk to pin a bundle");
        Json fields = {
            {"toolchain", {{"compiler", compiler.family}, {"version", compiler.version}}}};
        if (!sdk.empty())
            fields["toolchain"]["sdk"] = sdk;
        const string target = opt.target.empty() ? host().id : opt.target;
        if (!compiler.target_id.empty())
            fields["toolchain"]["target-sdk"] = compiler.target_id;
        if (fs::is_symlink(file))
            fail("pin", "refusing to follow a symlink");
        bool exists = fs::exists(file);
        string old = exists ? read(file) : "";
        string normalized;
        for (size_t i = 0; i < old.size(); ++i) {
            if (old[i] == '\r' && i + 1 < old.size() && old[i + 1] == '\n')
                continue;
            normalized += old[i];
        }
        if (exists &&
            (!normalized.starts_with(prefix) || normalized.size() < prefix.size() + 65 ||
             normalized[prefix.size() + 64] != '\n' ||
             normalized.substr(prefix.size(), 64) != hash(normalized.substr(prefix.size() + 65))))
            fail("pin", "refusing to replace authored configuration");
        Json previous = Json::object();
        if (exists) {
            auto doc = parse_toml(old, u8(file));
            previous = p.multi ? doc.at("policy") : doc;
            if (previous.contains("toolchain")) {
                previous["target"][host().id]["toolchain"] = previous.at("toolchain");
                previous.erase("toolchain");
            }
        }
        previous["target"][target] = fields;
        auto body = emit_toml(p.multi ? Json{{"policy", previous}} : previous);
        string content = prefix + hash(body) + "\n" + body;
        if (content != old)
            write(file, content);
        try {
            Project next(p.root);
            Options select;
            select.command = "lock";
            select.target = target;
            auto plan = plans(next, select).at(0);
            if (!plan.issues.empty())
                fail("pin", join(plan.issues, "\n"));
            auto effective = compiler_for(plan, select);
            // The resolved plan additionally identifies the selected runtime,
            // extension modules and optional device toolchain. Match every
            // requested driver field, then lock and report the complete plan.
            auto requested = compiler.data();
            // Wasm exports, stack and linear memory are project settings.
            // Only the compiler, triple and pinned pack select the driver.
            requested.erase("wasm");
            const auto resolved = effective.data();
            for (const auto &[key, value] : requested.items())
                if (!resolved.contains(key) || resolved.at(key) != value)
                    fail("pin", "resolved compiler differs from the request at " + key);
            enforce_features(plan, effective, select);
            update_lock(plan, effective, select);
            compiler = std::move(effective);
        } catch (...) {
            if (exists)
                write(file, old);
            else
                fs::remove(file);
            throw;
        }
        if (opt.json)
            std::cout << json_text({{"format", "cx-pin/1"},
                               {"schema", 1},
                               {"target", target},
                               {"compiler", compiler.data()},
                               {"changed", content != old},
                               {"selection", fields.at("toolchain")},
                               {"manifest", u8(file.filename())},
                               {"lockSha256", file_hash(p.root / "cx.lock")}});
        else
            std::cout << "Pinned " << target << " " << compiler.family << " " << compiler.version
                 << " in " << u8(file) << "\n";
        return 0;
    }
    fail("environment", "unsupported toolchain command");
}

} // namespace cx
