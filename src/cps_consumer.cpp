// SPDX-License-Identifier: Apache-2.0
#include "cps_consumer.hpp"
#include "cps_version_expression.hpp"
#include "cps_material.hpp"
#include "cps_lock.hpp"
#include "cps_native_install_profile.hpp"
#include <cstdint>
#include <algorithm>
#include <functional>
#include <set>

namespace cx {
namespace {
[[noreturn]] void cps_failure(const string& code, const string& message, const Path& source = {}) {
    internal::Failure error("cps", message);
    error.evidence = {{"provider", "cps"}, {"code", code}, {"source", u8(source)}};
    throw error;
}
template<class T> T consume(cps::Result<T> value) {
    if (!value) cps_failure(value.error().code, value.error().message, value.error().source);
    return std::move(*value);
}
Json platform(const Machine& target) {
    return {{"isa",target.arch=="x64"?string("x86_64"):target.arch},
            {"kernel",target.os=="macos"?"darwin":target.os}};
}
bool beneath(const Path& root,const Path& file) {
    if(!file.is_absolute())return false;
    const auto normal=file.lexically_normal();
    auto a=root.begin(),b=normal.begin();
    for(;a!=root.end();++a,++b)if(b==normal.end()||*a!=*b)return false;
    return b!=normal.end();
}
bool ordinary_definition(const string& value) {
    const auto eq=value.find('=');
    const auto name=std::string_view(value).substr(0,eq);
    if(name.empty()||value.size()>4096||value.find_first_of("\r\n")!=string::npos||
       value.find('\0')!=string::npos)return false;
    auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(!alpha(name.front()))return false;
    for(char c:name)if(!alpha(c)&&!(c>='0'&&c<='9'))return false;
    return true;
}
bool ordinary_path(const Path& p) {
    const auto text=u8(p);
    return p.is_absolute()&&p==p.lexically_normal()&&text.size()<=4096&&
        text.find('\0')==string::npos&&text.find_first_of("\r\n\\")==string::npos;
}
bool relative_material(const string& spelling) {
    if(spelling.empty()||spelling.size()>4096||spelling.find('\0')!=string::npos||
       spelling.find_first_of("\r\n\\:")!=string::npos)return false;
    auto relative=path(spelling);
    if(relative.is_absolute()||relative.has_root_path()||relative!=relative.lexically_normal())return false;
    for(const auto& part:relative)if(part.empty()||part=="."||part=="..")return false;
    return true;
}
std::uint64_t physical_size(const Path& root,const Path& relative,bool allow_empty=false) {
    const auto file=root/relative;
    std::error_code ec;
    if(!ordinary_path(root)||!relative_material(u8(relative))||
       fs::weakly_canonical(file,ec)!=file||ec||
       fs::symlink_status(file,ec).type()!=fs::file_type::regular||ec)
        cps_failure("installed-material","CPS selected installed file is missing, linked or not a regular file",file);
    const auto bytes=fs::file_size(file,ec);
    if(ec||(!allow_empty&&bytes==0)||bytes>native_cps_file_limit)
        cps_failure("installed-material","CPS selected installed file extent is invalid",file);
    return bytes;
}
cps::Usage usage(const Json& data) {
    cps::Usage result;
    result.includes = data.value("includes", Strings{});
    result.embeds = data.value("embeds", Strings{});
    result.definitions = data.value("definitions", Strings{});
    result.compile_flags = data.value("compile_flags", Strings{});
    result.compile_features = data.value("compile_features", Strings{});
    result.link_libraries = data.value("link_libraries", Strings{});
    result.link_flags = data.value("link_flags", Strings{});
    result.link_features = data.value("link_features", Strings{});
    result.link_languages = data.value("link_languages", Strings{});
    result.runtime_files = data.value("runtime_files", Strings{});
    result.tools = data.value("tools", Strings{});
    result.module_metadata = data.value("module_metadata", Strings{});
    return result;
}
void append(Strings& target, const Json& values) {
    for (const auto& value : values) target.push_back(value.get<string>());
}
string backend_name(const string& backend) {
    if (backend == "gcc" || backend.empty()) return "gnu";
    return backend;
}
void standard_features(cps::Usage& use, int standard) {
    Strings remaining;
    for (const auto& feature : use.compile_features) {
        const auto start = feature.starts_with("cxx_std_") ? 8u : feature.starts_with("cxx") ? 3u : 0u;
        if (start && feature.size() == start + 2 && feature[start] >= '0' && feature[start] <= '9' &&
            feature[start+1] >= '0' && feature[start+1] <= '9') {
            const auto required = (feature[start]-'0')*10 + feature[start+1]-'0';
            if (standard < required) cps_failure("language-mode", "CPS component requires C++" + std::to_string(required));
        } else remaining.push_back(feature);
    }
    use.compile_features = std::move(remaining);
}
template<class Visit> void selected_nodes(const Plan& plan, const Node& node, bool tests, bool public_only, Visit visit) {
    std::set<string> seen;
    std::function<void(const Node&)> walk = [&](const Node& current) {
        if (!seen.insert(current.id).second) return;
        if (installed_cps(current)) visit(current);
        for (const auto& id : current.deps)
            if (!public_only || current.id == node.id || std::ranges::find(current.private_deps, id) == current.private_deps.end())
                walk(plan.nodes.at(id));
    };
    walk(node);
    if (tests) for (const auto& id : node.dev_deps) walk(plan.nodes.at(id));
}
}

bool installed_cps(const Node& node) { return node.cfg.contains("installedCps"); }

Json native_cps_installed_material(const cps::Package& package,const cps::Resolution& resolution,
                                  const Strings& requested) {
    const auto plan=native_cps_material_plan(package,resolution,requested);
    const auto& root=package.prefix;
    const auto receipt_path=root/".cx-cps-install.json";
    const auto receipt_bytes=physical_size(root,Path(".cx-cps-install.json"));
    if(receipt_bytes>1024*1024)
        cps_failure("installed-receipt","CPS installed receipt exceeds its bound",receipt_path);
    auto receipt=consume(cps::load_document(receipt_path));
    try {
        if(!receipt.is_object()||receipt.size()!=11||
           receipt.at("format")!="cx-native-cps-install/1"||
           receipt.at("materialScope")!="native-cps-installed-v1"||receipt.at("target")!="linux-x64"||
           receipt.at("materialized")!=true||receipt.at("consumptionAllowed")!=true||receipt.at("bodySafety")!="unproved"||
           receipt.at("package")!=package.name||receipt.at("version")!=package.version||
           receipt.at("descriptor")!=u8(plan.descriptor_path)||
           root/plan.descriptor_path!=package.descriptor||
           !receipt.at("selected").is_array()||receipt.at("selected").size()>4096||
           !receipt.at("files").is_array()||receipt.at("files").size()>native_cps_files_limit+1)
            cps_failure("installed-receipt","CPS installed receipt identity/target/shape does not match the actual descriptor",receipt_path);
        std::set<std::pair<string,string>> coverage;
        for(const auto& row:receipt.at("selected")) {
            if(!row.is_object()||row.size()!=2||!row.at("component").is_string()||
               !row.at("configuration").is_string()||
               !coverage.emplace(row.at("component").get<string>(),row.at("configuration").get<string>()).second)
                cps_failure("installed-receipt","CPS installed receipt has invalid repeated selected coordinates",receipt_path);
        }
        for(const auto& row:plan.selected)
            if(!coverage.contains({row.at("component").get<string>(),row.at("configuration").get<string>()}))
                cps_failure("installed-selection","CPS selected component or configuration is not installed",receipt_path);
        std::map<string,Json> recorded;
        for(const auto& row:receipt.at("files")) {
            if(!row.is_object()||row.size()!=3||!row.at("path").is_string()||
               !relative_material(row.at("path").get<string>())||
               !row.at("kind").is_string()||!row.at("bytes").is_number_unsigned()||
               (row.at("bytes").get<std::uint64_t>()==0&&row.at("kind")!="header")||
               row.at("bytes").get<std::uint64_t>()>native_cps_file_limit||
               (row.at("kind")!="descriptor"&&row.at("kind")!="header"&&row.at("kind")!="archive")||
               !recorded.emplace(row.at("path").get<string>(),row).second)
                cps_failure("installed-receipt","CPS installed receipt has invalid repeated material rows",receipt_path);
        }
        auto expected=plan.materials;
        if(!expected.emplace(u8(plan.descriptor_path),"descriptor").second||expected.size()>native_cps_files_limit+1)
            cps_failure("installed-receipt","CPS selected material collides with its descriptor",receipt_path);
        Json files=Json::array();Strings headers;
        std::uint64_t bytes=0, archive_bytes=0;
        for(const auto& [name,kind]:expected) {
            auto found=recorded.find(name);
            if(found==recorded.end()||found->second.at("kind")!=kind)
                cps_failure("installed-receipt","CPS selected material is absent or has the wrong receipt kind",root/path(name));
            const auto extent=physical_size(root,path(name),kind=="header");
            if(extent!=found->second.at("bytes").get<std::uint64_t>()||extent>128ull*1024*1024-bytes)
                cps_failure("installed-material","CPS selected installed material extent changed or exceeds its budget",root/path(name));
            // The archive shape is a bounded preflight, not body safety or
            // a substitute for the real internal linker validation.
            if(kind=="archive") {
                const auto image=native_cps_read_regular(root,path(name),native_cps_file_limit);
                if(image.size()!=extent||!native_cps_archive_valid(image))
                    cps_failure("installed-archive","CPS selected archive is not a bounded Native x86-64 object archive",root/path(name));
                archive_bytes+=extent;
            }
            if(kind=="header")headers.push_back(u8(root/path(name)));
            bytes+=extent;
            files.push_back({{"path",name},{"kind",kind},{"bytes",extent}});
        }
        for(const auto& def:resolution.usage.definitions)
            if(!ordinary_definition(def))
                cps_failure("installed-definition","CPS selected macro definition is unsupported",package.descriptor);
        return {{"scope","native-cps-installed-v1"},{"target","linux-x64"},{"package",package.name},
                {"version",package.version},{"descriptor",u8(package.descriptor)},{"prefix",u8(root)},
                {"selected",plan.selected},{"files",files},{"includeDirectories",resolution.usage.includes},
                {"archives",resolution.usage.link_libraries},{"headers",headers},{"definitions",resolution.usage.definitions},
                {"materialFiles",files.size()},{"materialBytes",bytes},{"archiveBytesRead",archive_bytes},
                {"bodySafety","unproved"},{"materialized",true},{"consumptionAllowed",true}};
    } catch(const Json::exception&) {
        cps_failure("installed-receipt","CPS installed receipt is malformed",receipt_path);
    }
}
void native_cps_require_current(const Node& node) {
    if(!installed_cps(node))return;
    const auto& material=node.cfg.at("installedCps").at("nativeMaterial");
    const auto root=path(material.at("prefix").get<string>());
    if(material.at("scope")!="native-cps-installed-v1"||material.at("target")!="linux-x64"||
       material.at("bodySafety")!="unproved"||root!=node.dir)
        cps_failure("installed-receipt","invalid selected Native installed material identity",root);
    for(const auto& row:material.at("files")) {
        const auto file=path(row.at("path").get<string>());
        if(physical_size(root,file,row.at("kind")=="header")!=row.at("bytes").get<std::uint64_t>())
            cps_failure("installed-material","CPS selected installed file changed during the build",root/file);
    }
}
Strings native_cps_archive_inputs(const Plan& plan) {
    Strings result;std::set<string> seen;
    for(const auto& id:plan.order) {
        const auto& node=plan.nodes.at(id);
        if(!installed_cps(node))continue;
        for(const auto& file:node.cfg.at("installedCps").at("nativeMaterial").at("archives"))
            if(seen.insert(file.get<string>()).second)result.push_back(file.get<string>());
    }
    return result;
}
void native_cps_compile_arguments(Strings& args,const Plan& plan,const Node& node,bool tests) {
    std::set<string> dirs,defs;
    selected_nodes(plan,node,tests,true,[&](const Node& dependency) {
        const auto& material=dependency.cfg.at("installedCps").at("nativeMaterial");
        for(const auto& dir:material.at("includeDirectories")) {
            const auto value=dir.get<string>();
            if(dirs.insert(value).second)args.insert(args.end(),{"-I",value});
        }
        for(const auto& def:material.at("definitions")) {
            const auto value=def.get<string>();
            if(defs.insert(value).second)args.push_back("-D"+value);
        }
    });
}
void native_cps_validate_tu_inputs(const Plan& plan,const Node& node,const Json& facts,bool tests) {
    std::set<Path> prefixes;std::set<string> allowed_headers;
    for(const auto& [id,dependency]:plan.nodes)if(installed_cps(dependency))
        prefixes.insert(dependency.dir);
    if(prefixes.empty())return;
    selected_nodes(plan,node,tests,true,[&](const Node& dependency) {
        for(const auto& header:dependency.cfg.at("installedCps").at("nativeMaterial").at("headers"))
            allowed_headers.insert(header.get<string>());
    });
    if(facts.at("complete")!=true||facts.at("cacheable")!=true)
        cps_failure("installed-inputs","CPS consumption requires complete current Native include dependency evidence",node.dir);
    for(const auto& row:facts.at("inputs")) {
        const auto name=row.at("path").get<string>();
        const auto input=path(name);
        for(const auto& prefix:prefixes) {
            // A normalized or lexical traversal starting under an installed
            // prefix is not allowed to read an undeclared file.
            auto a=prefix.begin(),b=input.begin();
            for(;a!=prefix.end()&&b!=input.end()&&*a==*b;++a,++b){}
            if((a==prefix.end()||beneath(prefix,input))&&!allowed_headers.contains(name))
                cps_failure("installed-inputs","Native compiler consumed an undeclared CPS header",input);
        }
    }
}
Json native_cps_materials(const Plan& plan) {
    Json result=Json::array();
    for(const auto& id:plan.order) {
        const auto& node=plan.nodes.at(id);
        if(installed_cps(node))result.push_back(node.cfg.at("installedCps").at("nativeMaterial"));
    }
    return result;
}

Node cps_dependency_node(const string& id, const Json& request, const Path& declaring_directory,
                         const Machine& target, const Json& consumer, const Options& options, const Json& retained) {
    const auto execution=options.command=="build"||options.command=="check"||
        options.command=="run"||options.command=="test";
    if(execution && options.execution_mode!="ordinary-native")
        cps_failure("unproved-bodies","installed CPS body safety is unproved; use explicit --mode ordinary-native");
    if(!options.offline || target.id!="linux-x64" || id.starts_with("host:"))
        cps_failure("installed-target","installed Native CPS requires an offline Linux x64 target");
    auto dependency=consume(cps::project::parse_dependency(request,declaring_directory));
    if(!dependency.descriptor || !dependency.search.environment_paths.empty() || !dependency.search.prefixes.empty())
        cps_failure("installed-descriptor","installed Native CPS requires one explicit local managed descriptor; no ambient search");
    const auto descriptor=*dependency.descriptor;
    std::error_code ec;
    if(!ordinary_path(descriptor)||fs::weakly_canonical(descriptor,ec)!=descriptor||ec)
        cps_failure("installed-descriptor","installed CPS descriptor path must be normalized and nonlinked",descriptor);
    // Managed install publishes one projected base descriptor; a sibling
    // appendix cannot silently become part of this selected installation.
    auto package=consume(cps::parse_package(consume(cps::load_document(descriptor)),descriptor));
    if(package.name!=dependency.package)
        cps_failure("package-name","CPS descriptor declares a different package",descriptor);
    if(!dependency.version.empty()&&!consume(cps::version_requirement_matches(package,dependency.version,dependency.exact)))
        cps_failure("missing-package","installed CPS version does not satisfy the explicit request",descriptor);
    const auto target_platform=platform(target);
    if(!consume(cps::platform_matches(package.platform,target_platform)))
        cps_failure("installed-target","installed CPS target does not match the Native consumer",descriptor);
    if(!package.requirements.empty()||package.raw.contains("abi")||
       (package.raw.contains("generated_free")&&package.raw.at("generated_free")!=true))
        cps_failure("installed-scope","CPS external package dependencies or custom ABI/generation requirements are unavailable",descriptor);
    cps::ResolveOptions resolution_options;
    resolution_options.target=target_platform;
    resolution_options.preferences=dependency.preferred_configuration.empty()
        ? Strings{options.release?"Release":"Debug"}:Strings{dependency.preferred_configuration};
    Strings requested;
    if(dependency.components.empty())requested.push_back(dependency.package);
    else for(const auto& component:dependency.components)
        requested.push_back(component.starts_with(dependency.package+":")?component:dependency.package+":"+component);
    if(!dependency.preferred_configuration.empty())
        for(auto& component:requested) {
            if(component.contains('@'))cps_failure("installed-configuration","CPS component and configuration must not conflict",descriptor);
            component+="@"+dependency.preferred_configuration;
        }
    std::vector<cps::Package> packages{std::move(package)};
    auto resolution=consume(cps::resolve(packages,requested,resolution_options));
    const auto material=consume(cps::material_record(resolution,packages,"cxc"));
    auto selected_material=native_cps_installed_material(packages.front(),resolution,requested);
    auto locks = cps::make_lock_records(packages, resolution);
    if (!locks) cps_failure("lock-record", locks.error().message);
    Json records = Json::array();
    for (const auto& record : *locks) records.push_back(cps::lock_record_json(record));
    Json identity = {{"request", request}, {"descriptor", u8(packages.front().descriptor)},
        {"prefix", u8(packages.front().prefix)}, {"selected", resolution.selected},
        {"usage", cps::usage_json(resolution.usage)}, {"material", material}, {"locks", records},
        {"target", target_platform}, {"installed", true},{"nativeMaterial",std::move(selected_material)}};
    if (options.locked) {
        if (!retained.is_object() || retained.value("config", Json::object()).value("installedCps", Json{}) != identity)
            cps_failure("locked", "the explicit CPS selection differs from the retained package lock", packages.front().descriptor);
        for (const auto& row : records) {
            auto record = cps::lock_record_from_json(row);
            if (!record) cps_failure("lock-record", record.error().message);
            auto restored = cps::restore_lock_record(*record, packages);
            if (!restored) cps_failure("locked", restored.error().message);
        }
    }
    Json cfg = {{"name", packages.front().name}, {"version", packages.front().version}, {"cpp", consumer.value("cpp", 23)},
        {"requires", consumer.value("requires", Json::object())}, {"dependencies", Json::object()},
        {"buildDependencies", Json::object()}, {"generate", Json::object()}, {"installedCps", std::move(identity)}};
    return Node{id, id, packages.front().prefix, id.starts_with("host:"), std::move(cfg), {}, {}};
}

Json cps_backend_arguments(const Plan& plan, const Node& node, const string& backend, bool tests, bool installed_module_adapter) {
    Json result = {{"compile", Json::array()}, {"link", Json::array()}, {"runtimeFiles", Json::array()}, {"materials", Json::array()}};
    const auto selected_backend = backend_name(backend);
    const auto collect = [&](const Node& dependency, bool compile) {
        auto use = usage(dependency.cfg.at("installedCps").at("usage"));
        if (!use.module_metadata.empty() && !(selected_backend == "msvc" && installed_module_adapter))
            cps_failure("unsupported-module-metadata", "CPS module material requires the connected MSVC installed-IFC adapter; this backend does not consume it", dependency.dir);
        standard_features(use, node.cfg.value("cpp", 23));
        if (selected_backend != "msvc") {
            for (const auto& flag : use.compile_flags) validate_native_option(flag, false);
            for (const auto& flag : use.link_flags) validate_native_option(flag, true);
        } else if (!use.compile_flags.empty() || !use.link_flags.empty()) {
            cps_failure("msvc-flags", "raw CPS flags require an explicit supported MSVC flag translation", dependency.dir);
        }
        auto arguments = consume(cps::native_arguments(use, selected_backend));
        for (const char* field : {"compile", "link", "runtimeFiles"}) {
            if (compile != (string(field) == "compile")) continue;
            for (const auto& item : arguments.at(field)) result[field].push_back(item);
        }
        if (!compile) {
            auto material = dependency.cfg.at("installedCps").at("material");
            material["backend"] = selected_backend;
            material["native_arguments"] = arguments;
            result["materials"].push_back(std::move(material));
        }
    };
    selected_nodes(plan, node, tests, false, [&](const Node& dependency) { collect(dependency, false); });
    selected_nodes(plan, node, tests, true, [&](const Node& dependency) { collect(dependency, true); });
    return result;
}
void cps_compile_arguments(Strings& args, const Plan& plan, const Node& node, const string& backend, bool tests) {
    append(args, cps_backend_arguments(plan, node, backend, tests).at("compile"));
}
bool cps_link_arguments(Strings& args, const Plan& plan, const Node& node, const string& backend, bool tests) {
    const auto data = cps_backend_arguments(plan, node, backend, tests);
    append(args, data.at("link"));
    if (plan.target.os != "windows") {
        std::set<Path> directories;
        for (const auto& file : data.at("runtimeFiles")) directories.insert(path(file.get<string>()).parent_path());
        for (const auto& directory : directories)
            args.insert(args.end(), {"-Xlinker", "-rpath", "-Xlinker", u8(directory)});
    }
    return !data.at("materials").empty();
}
void stage_cps_runtime(const Plan& plan, const Node& node, const Path& executable, bool tests) {
    if (plan.target.os != "windows") return;
    const auto data = cps_backend_arguments(plan, node, "gnu", tests);
    if (data.at("runtimeFiles").empty()) return;
    const auto directory = executable.parent_path();
    const auto receipt = directory / (u8(executable.filename()) + ".cps-runtime.json");
    if (fs::is_symlink(receipt)) cps_failure("runtime-path", "CPS runtime receipt is a symbolic link", receipt);
    Json previous = fs::is_regular_file(receipt) ? Json::parse(read(receipt)) : Json::object();
    Json copied = Json::object();
    for (const auto& value : data.at("runtimeFiles")) {
        const auto source = path(value.get<string>());
        const auto name = u8(source.filename());
        const auto destination = directory / source.filename();
        if (source == destination) continue;
        if (fs::is_symlink(destination) || (fs::exists(destination) && previous.value(name, string{}) != u8(source)))
            cps_failure("runtime-conflict", "CPS runtime would overwrite an unrelated output", destination);
        if (copied.contains(name) && copied.at(name) != u8(source))
            cps_failure("runtime-conflict", "different CPS runtime files have the same output name", destination);
        fs::copy_file(source, destination, fs::copy_options::overwrite_existing);
        copied[name] = u8(source);
    }
    write(receipt, copied.dump(2) + "\n");
}
}

