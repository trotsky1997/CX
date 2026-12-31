// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <iostream>
#include "cps_model_cli.hpp"
#include "cps_native_install_profile.hpp"
#include "cps_search_work.hpp"
#include "output.hpp"
#include "cps_catalog.hpp"
#include "cps_appendix_export.hpp"
#include "cps_public_components.hpp"
#include "cps_workspace_export.hpp"
#include "cps_runtime_plan.hpp"
#include "cps_runtime_stage.hpp"
#include "cps_dependency_graph.hpp"
#include "cps_cmake_consumer.hpp"
#include "cps_pkgconfig_export.hpp"
#include "cps_project_export_files.hpp"
#include "cps_cmake_target_import.hpp"
#include "cps_relocatable_install_paths.hpp"
#include "cps_component_tree.hpp"
#include "cps_native_component_dependency_usage.hpp"
#include "cps_version_expression.hpp"
#include "cps_install_manifest.hpp"
#include "cps_install_delivery.hpp"
#include "cps_native_install_runtime.hpp"
#include "cps_installed_component_query.hpp"
#include "cps_installed_resource_query.hpp"
#include "cps_tool_runtime_closure.hpp"
#include "cps_dependency_component_selection.hpp"
#include "cps_offline_package_usage.hpp"
#include "cps_link_usage_split.hpp"
#include "catalog_cps_usage.hpp"
#include "cps_pkgconfig_import.hpp"
#include "manifest.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace cx {
namespace cps {
inline Json search_work_json(const SearchWork& w) {
    return {{"roots",w.roots},{"directoryProbes",w.directory_probes},{"directoryEntries",w.directory_entries},
            {"candidateProbes",w.candidate_probes},{"candidates",w.candidates}};
}
}

inline Json native_cps_install(const cps::Package& package,const cps::Resolution& resolved,
                              const Strings& requested,const Path& destination) {
#if !defined(__linux__)
    (void)package;(void)resolved;(void)requested;(void)destination;
    fail("cps-material","Native installed CPS requires Linux");
#else
    auto plan=native_cps_material_plan(package,resolved,requested);
    native_cps_regular_directory(package.prefix);
    native_cps_regular_directory(destination.parent_path());
    if(!destination.is_absolute()||destination==destination.root_path()||
       native_cps_under(package.prefix,destination)||native_cps_under(destination,package.prefix))
        fail("cps-material","installation source and managed prefix must be disjoint");
    NativeCpsFd parent(native_cps_open_dir(destination.parent_path()));
    if(::flock(parent.fd,LOCK_EX|LOCK_NB))fail("cps-material","another Native installation owns the destination parent");
    const auto descriptor_text=plan.descriptor.dump(2)+"\n";
    struct Material {string kind,bytes;bool reused=false;};
    std::map<string,Material> material;
    std::uint64_t bytes=0,compared_files=0,compared_bytes=0,copied_files=0,copied_bytes=0,reused_files=0;
    std::uint64_t metadata_files_written=0,metadata_bytes_written=0,metadata_files_reused=0;
    std::map<string,std::pair<string,std::uint64_t>> files;
    files.emplace(plan.descriptor_path.generic_string(),std::pair{string("descriptor"),std::uint64_t(descriptor_text.size())});
    for(const auto& [name,kind]:plan.materials){
        auto content=native_cps_read_regular(package.prefix,Path(name),std::min(native_cps_file_limit,native_cps_total_limit-bytes));
        if(content.empty())fail("cps-material","empty selected installed material: "+name);
        if(kind=="archive"&&!native_cps_archive_valid(content))
            fail("cps-material","declared static library is not a bounded Native x86-64 ELF object archive: "+name);
        bytes+=content.size();
        files.emplace(name,std::pair{kind,std::uint64_t(content.size())});
        material.emplace(name,Material{kind,std::move(content),false});
    }
    Json receipt_files=Json::array();
    for(const auto& [name,row]:files)receipt_files.push_back({{"path",name},{"kind",row.first},{"bytes",row.second}});
    Json receipt{{"format","cx-native-cps-install/1"},{"materialScope","native-cps-installed-v1"},
        {"target","linux-x64"},{"package",package.name},{"version",package.version},
        {"descriptor",plan.descriptor_path.generic_string()},{"selected",plan.selected},{"files",receipt_files},
        {"materialized",true},{"consumptionAllowed",true},{"bodySafety","unproved"}};
    const string receipt_text=receipt.dump(2)+"\n",receipt_name(native_cps_receipt_name);
    std::error_code ec;
    const auto destination_status=fs::symlink_status(destination,ec);
    const bool existed=fs::exists(destination_status)||fs::is_symlink(destination_status);
    if(ec&&ec!=std::errc::no_such_file_or_directory)fail("cps-material","cannot inspect destination prefix");
    std::map<string,std::pair<string,std::uint64_t>> prior_files;
    std::set<Path> prior_dirs;
    string prior_receipt_text,prior_descriptor_text,prior_descriptor_name;
    struct stat prior_root{};
    std::map<string,struct stat> compared_stats;
    auto stat_regular=[&](const Path& root,const Path& relative) {
        NativeCpsFd dir(native_cps_open_dir(relative.has_parent_path()?root/relative.parent_path():root));
        NativeCpsFd fd(::openat(dir.fd,relative.filename().c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
        struct stat value{};
        if(fd.fd<0||::fstat(fd.fd,&value)||!S_ISREG(value.st_mode)||value.st_nlink!=1)
            fail("cps-material","managed prefix requires individual ordinary files");
        return value;
    };
    if(existed){
        native_cps_regular_directory(destination);
        if(::fstatat(parent.fd,destination.filename().c_str(),&prior_root,AT_SYMLINK_NOFOLLOW)||!S_ISDIR(prior_root.st_mode))
            fail("cps-material","cannot identify prior managed prefix");
        prior_receipt_text=native_cps_read_regular(destination,Path(receipt_name),cps::Limits{}.max_bytes);
        const auto prior=native_cps_parse_snapshot(prior_receipt_text);
        if(!prior.is_object()||prior.size()!=11||prior.value("materialized",false)!=true||
           prior.value("consumptionAllowed",false)!=true||prior.value("bodySafety",string{})!="unproved")
            fail("cps-material","invalid prior managed installation receipt");
        if(prior.value("format",string{})!="cx-native-cps-install/1"||
           prior.value("materialScope",string{})!="native-cps-installed-v1"||
           prior.value("target",string{})!="linux-x64"||prior.value("package",string{})!=package.name||
           !prior.contains("files")||!prior.at("files").is_array()||
           prior.at("files").size()>native_cps_files_limit+1)
            fail("cps-material","destination is not a managed Native CPS prefix for this package");
        prior_descriptor_name=prior.value("descriptor",string{});
        if(!native_cps_relative(Path(prior_descriptor_name)))fail("cps-material","unsafe prior managed descriptor");
        prior_descriptor_text=native_cps_read_regular(destination,Path(prior_descriptor_name),cps::Limits{}.max_bytes);
        auto prior_package=cps::parse_package(native_cps_parse_snapshot(prior_descriptor_text),destination/prior_descriptor_name);
        if(!prior_package||prior_package->name!=package.name||prior_package->prefix!=destination||
           prior.value("version",string{})!=prior_package->version)
            fail("cps-material","prior installed descriptor does not match managed prefix");
        cps::ResolveOptions context;context.target={{"kernel","linux"},{"isa","x86_64"}};
        const Strings roots{prior_package->name};
        auto prior_resolved=cps::resolve({*prior_package},roots,context);
        if(!prior_resolved)fail("cps-material","prior installed selected graph is invalid");
        auto prior_plan=native_cps_material_plan(*prior_package,*prior_resolved,roots);
        if(prior_plan.descriptor_path.generic_string()!=prior_descriptor_name||
           prior_plan.selected!=prior.value("selected",Json::array()))
            fail("cps-material","prior receipt is not the actual projected selected graph");
        for(const auto& row:prior.at("files")){
            if(!row.is_object()||row.size()!=3||!row.contains("bytes")||!row.at("bytes").is_number_unsigned()||
               !row.contains("kind")||!row.at("kind").is_string()||
               !row.contains("path")||!row.at("path").is_string())
                fail("cps-material","invalid prior material row");
            const auto name=row.at("path").get<string>(),kind=row.at("kind").get<string>();
            const auto size=row.at("bytes").get<std::uint64_t>();
            if(!native_cps_relative(Path(name))||size>native_cps_file_limit||
               !prior_files.emplace(name,std::pair{kind,size}).second)
                fail("cps-material","unsafe or duplicate prior material row");
            if(name==prior_descriptor_name){
                if(kind!="descriptor"||size!=prior_descriptor_text.size())
                    fail("cps-material","prior descriptor material row mismatch");
            }else{
                const auto match=prior_plan.materials.find(name);
                if(match==prior_plan.materials.end()||match->second!=kind)
                    fail("cps-material","prior receipt contains undeclared material");
            }
            const auto stat=stat_regular(destination,Path(name));
            if(name==prior_descriptor_name)compared_stats.emplace(name,stat);
            if(static_cast<std::uint64_t>(stat.st_size)!=size)
                fail("cps-material","prior installed material extent changed: "+name);
            for(auto dir=Path(name).parent_path();!dir.empty();dir=dir.parent_path())prior_dirs.insert(dir);
        }
        if(prior_files.size()!=prior_plan.materials.size()+1||!prior_files.contains(prior_descriptor_name))
            fail("cps-material","prior receipt omits declared material");
        compared_stats.emplace(receipt_name,stat_regular(destination,Path(receipt_name)));
        // Verify the entire dedicated managed tree before making any change.
        // A receipt cannot authorize removing foreign files or directories.
        std::size_t seen=0;
        for(const auto& entry:fs::recursive_directory_iterator(destination)){
            if(++seen>native_cps_files_limit*4)fail("cps-material","managed prefix tree exceeds verification budget");
            const auto relative=entry.path().lexically_relative(destination);
            const auto status=entry.symlink_status();
            if(fs::is_directory(status)){
                if(!prior_dirs.contains(relative))fail("cps-material","foreign directory in managed install prefix");
            }else if(!fs::is_regular_file(status)||
                     (relative!=Path(receipt_name)&&!prior_files.contains(relative.generic_string())))
                fail("cps-material","foreign or nonregular entry in managed install prefix");
        }
        for(auto& [name,row]:material){
            const auto old=prior_files.find(name);
            if(old==prior_files.end()||old->second.first!=row.kind)continue;
            auto before=stat_regular(destination,Path(name));
            auto prior_bytes=native_cps_read_regular(destination,Path(name));
            auto after=stat_regular(destination,Path(name));
            if(!native_cps_same_stat(before,after))fail("cps-material","prior material changed during comparison");
            ++compared_files;compared_bytes+=prior_bytes.size();
            if(row.bytes==prior_bytes){row.reused=true;++reused_files;compared_stats.emplace(name,after);}
        }
    }
    const bool same=existed&&reused_files==material.size()&&prior_receipt_text==receipt_text&&
                    prior_descriptor_name==plan.descriptor_path.generic_string()&&prior_descriptor_text==descriptor_text;
    auto report=[&](string status,std::uint64_t publications){
        auto out=receipt;
        out["status"]=std::move(status);out["prefix"]=u8(destination);
        out["materialized"]=true;out["consumptionAllowed"]=true;out["bodySafety"]="unproved";
        out["work"]={{"materialFiles",material.size()},{"materialBytes",bytes},
                     {"comparedFiles",compared_files},{"comparedBytes",compared_bytes},
                     {"copiedFiles",copied_files},{"copiedBytes",copied_bytes},
                     {"reusedFiles",reused_files},{"publicationCount",publications},
                     {"metadataFilesWritten",metadata_files_written},{"metadataBytesWritten",metadata_bytes_written},
                     {"metadataFilesReused",metadata_files_reused}};
        return out;
    };
    if(same)return report("unchanged",0);
    const auto stage=destination.parent_path()/("."+destination.filename().string()+".pending-"+nonce());
    if(!fs::create_directory(stage))fail("cps-material","cannot reserve private Native CPS generation");
    bool published=false;
    try{
        fs::permissions(stage,fs::perms::owner_all,fs::perm_options::replace);
        auto put=[&](const Path& relative,const string& content){
            fs::create_directories((stage/relative).parent_path());
            std::ofstream output(stage/relative,std::ios::binary|std::ios::trunc);
            output.write(content.data(),static_cast<std::streamsize>(content.size()));
            output.close();
            if(!output)fail("cps-material","cannot write complete staged installed material");
        };
        auto reuse=[&](const Path& relative){
            fs::create_directories((stage/relative).parent_path());
            fs::create_hard_link(destination/relative,stage/relative);
            struct stat current{};
            if(::lstat((stage/relative).c_str(),&current)||!S_ISREG(current.st_mode)||
               !native_cps_same_stat(compared_stats.at(relative.generic_string()),current))
                fail("cps-material","prior material changed before reuse");
        };
        auto metadata=[&](const Path& relative,const string& content,bool unchanged){
            if(unchanged){reuse(relative);++metadata_files_reused;}
            else{put(relative,content);++metadata_files_written;metadata_bytes_written+=content.size();}
        };
        metadata(plan.descriptor_path,descriptor_text,existed&&prior_descriptor_name==plan.descriptor_path.generic_string()&&prior_descriptor_text==descriptor_text);
        metadata(Path(receipt_name),receipt_text,existed&&prior_receipt_text==receipt_text);
        for(const auto& [name,row]:material){
            if(!row.reused){put(Path(name),row.bytes);++copied_files;copied_bytes+=row.bytes.size();continue;}
            reuse(Path(name));
        }
        struct stat current{};
        if(existed){
            if(::fstatat(parent.fd,destination.filename().c_str(),&current,AT_SYMLINK_NOFOLLOW)||
               current.st_dev!=prior_root.st_dev||current.st_ino!=prior_root.st_ino)
                fail("cps-material","managed install destination changed before publication");
        }
        // RENAME_NOREPLACE for a new prefix, RENAME_EXCHANGE for an update.
        // Neither fallback to a non-atomic replacement nor a partial install
        // is authorized if this filesystem does not implement the operation.
        constexpr unsigned no_replace=1,exchange=2;
        if(::syscall(SYS_renameat2,parent.fd,stage.filename().c_str(),parent.fd,destination.filename().c_str(),
                     existed?exchange:no_replace)!=0)
            fail("cps-material","cannot atomically publish managed Native CPS prefix");
        published=true;
    }catch(...){
        if(!published){std::error_code ignored;fs::remove_all(stage,ignored);}
        throw;
    }
    auto out=report(existed?"updated":"installed",1);
    if(existed){
        // Only remove the previously verified managed files and empty dirs.
        // Never recursively delete an exchanged directory containing anything
        // unexpected, even after publication.
        bool cleaned=true;
        auto remove_owned=[&](const Path& relative,int flags){
            try{
                NativeCpsFd dir(native_cps_open_dir(relative.has_parent_path()?stage/relative.parent_path():stage));
                if(::unlinkat(dir.fd,relative.filename().c_str(),flags))cleaned=false;
            }catch(const internal::Failure&){cleaned=false;}
        };
        struct stat old{};
        if(::fstatat(parent.fd,stage.filename().c_str(),&old,AT_SYMLINK_NOFOLLOW)||
           old.st_dev!=prior_root.st_dev||old.st_ino!=prior_root.st_ino)cleaned=false;
        else{
            for(const auto& [name,row]:prior_files)remove_owned(Path(name),0);
            remove_owned(Path(receipt_name),0);
            std::vector<Path> dirs(prior_dirs.begin(),prior_dirs.end());
            std::sort(dirs.begin(),dirs.end(),[](const Path& a,const Path& b){return a.generic_string().size()>b.generic_string().size();});
            for(const auto& dir:dirs)remove_owned(dir,AT_REMOVEDIR);
            if(::unlinkat(parent.fd,stage.filename().c_str(),AT_REMOVEDIR))cleaned=false;
        }
        if(!cleaned)out["cleanupPending"]=u8(stage);
    }
    return out;
#endif
}

namespace {
template<class T> T take(cps::Result<T> result) {
    if (!result) {
        const auto& error = result.error();
        fail(error.code, error.message + (error.source.empty() ? "" : " (" + u8(error.source) + ")"));
    }
    return std::move(*result);
}

Json local_json(const string& name) {
    if (name.empty()) fail("cps-input", "an explicit local JSON input file is required");
    const auto file = path(name);
    if (!fs::is_regular_file(file) || fs::file_size(file) > cps::Limits{}.max_bytes)
        fail("cps-input", "expected a bounded local JSON file");
    auto value = Json::parse(read(file), nullptr, false);
    if (!value.is_object()) fail("cps-input", "expected a JSON object");
    return value;
}

void append_env(std::vector<Path>& out, const char* variable) {
    const auto value = env(variable);
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    for (std::size_t start = 0; start < value.size();) {
        auto end = value.find(separator, start);
        if (end == string::npos) end = value.size();
        if (end > start) out.push_back(fs::absolute(path(value.substr(start, end - start))).lexically_normal());
        start = end + 1;
    }
}

Json target_platform(const Options& options) {
    if (!options.cps_platform.empty()) return local_json(options.cps_platform);
    const auto target = options.target.empty() ? host() : machine(options.target);
    string arch = target.arch;
    if (arch == "x64" || arch == "amd64") arch = "x86_64";
    if (arch == "arm64") arch = "aarch64";
    Json result{{"isa", arch}, {"kernel", target.os}};
    if (target.os == "windows") {
        const bool msvc = options.cps_backend == "msvc" || target.abi == "msvc";
        result["c_runtime_vendor"] = msvc ? "microsoft" : "mingw";
        result["cpp_runtime_vendor"] = msvc ? "microsoft" : "gnu";
    } else if (target.os == "linux") {
        result["c_runtime_vendor"] = "gnu";
        result["cpp_runtime_vendor"] = "gnu";
    }
    return result;
}

std::vector<cps::Package> load_packages(const Options& options, const Json& platform) {
    cps::SearchOptions search;
    search.windows = platform.value("kernel", string{}) == "windows";
    for (const auto& item : options.cps_paths) search.environment_paths.push_back(fs::absolute(path(item)));
    for (const auto& item : options.cps_prefixes) search.prefixes.push_back(fs::absolute(path(item)));
    append_env(search.environment_paths, "CPS_PATH");
    append_env(search.prefixes, "CPS_PREFIX_PATH");
    if (!search.windows) {
        search.prefixes.push_back(path("/usr/local"));
        search.prefixes.push_back(path("/usr"));
    }
    cps::Limits limits;
    std::vector<cps::Package> packages;
    std::set<Path> loaded;
    std::set<string> searched;
    auto add = [&](const Path& file) {
        const auto absolute = fs::absolute(file).lexically_normal();
        if (!loaded.insert(absolute).second) return;
        if (packages.size() >= limits.max_packages) fail("cps-limit", "CPS package count exceeds limit");
        packages.push_back(take(cps::load_package(absolute)));
    };
    if (!options.cps_input.empty()) add(path(options.cps_input));
    for (const auto& file : options.cps_files) add(path(file));
    if (packages.empty()) {
        if (options.cps_name.empty()) fail("cps-input", "resolve requires --from or --name");
        searched.insert(options.cps_name);
        for (const auto& file : take(cps::find_candidates(options.cps_name, search))) add(file);
    }
    if (packages.empty()) fail("cps-package", "no CPS package was located");
    for (std::size_t index = 0; index < packages.size(); ++index) {
        const Json requirements = packages[index].requirements;
        for (auto entry = requirements.begin(); entry != requirements.end(); ++entry) {
            const auto name = entry.key();
            if (!searched.insert(name).second) continue;
            if (std::any_of(packages.begin(), packages.end(), [&](const auto& p) { return p.name == name; }))
                continue;
            for (const auto& file : take(cps::find_candidates(name, search))) add(file);
        }
    }
    return packages;
}

Json install_manifest_input(const Options& options) {
    const auto input = local_json(options.cps_input);
    const auto base = fs::absolute(path(options.cps_input)).parent_path();
    const auto text = [&](const Json& object, const char* field, bool optional = false) {
        if (optional && !object.contains(field)) return string{};
        if (!object.contains(field) || !object.at(field).is_string() || (!optional && object.at(field).get_ref<const string&>().empty()))
            fail("cps-install-input", string("installation mapping requires text field ") + field);
        const auto value = object.at(field).get<string>();
        if (value.find('\0') != string::npos) fail("cps-install-input", string(field) + " contains NUL");
        return value;
    };
    const auto absolute = [&](const string& value) {
        if (value.find("://") != string::npos || value.starts_with("//") || value.starts_with("\\\\")) fail("cps-install-input", "installation mapping paths must be explicit local paths");
        const auto file = path(value);
        if (file.has_root_name() && !file.is_absolute()) fail("cps-install-input", "drive-relative installation mapping paths are unavailable");
        return (file.is_absolute() ? file : base / file).lexically_normal();
    };
    cps::InstallManifestOptions selected;
    selected.package = text(input, "package"); selected.version = text(input, "version", true);
    selected.prefix = absolute(text(input, "prefix"));
    const auto descriptor = text(input, "descriptor", true);
    if (!descriptor.empty()) selected.descriptor = path(descriptor);
    if (!input.contains("artifacts") || !input.at("artifacts").is_array() || input.at("artifacts").size() > 100000)
        fail("cps-install-input", "installation mapping requires a bounded artifacts array");
    for (const auto& artifact : input.at("artifacts")) {
        if (!artifact.is_object()) fail("cps-install-input", "installation artifact must be an object");
        selected.artifacts.push_back({absolute(text(artifact, "source")), path(text(artifact, "destination")),
            text(artifact, "kind"), text(artifact, "component", true)});
    }
    auto manifest = take(cps::owning_manifest(take(cps::installation_plan(selected))));
    manifest["format"] = "cx-cps-install-manifest/1";
    manifest["materialized"] = false;
    return manifest;
}

Json catalog_usage_input(const Options& options) {
    if (options.catalog_registry.empty() || options.catalog_snapshot.empty()) fail("cps-input", "catalog-usage requires --registry and --snapshot");
    const auto platform = target_platform(options);
    auto packages = load_packages(options, platform);
    const auto records = take(cps::collect_catalog(packages, options.catalog_registry, options.catalog_snapshot));
    const auto name = options.cps_name.empty() ? packages.front().name : options.cps_name;
    Json rows = Json::array();
    for (const auto& record : records) {
        if (record.value("name", string{}) != name) continue;
        const auto& variant = record.at("variant");
        const auto component = variant.value("component", string{}), configuration = variant.value("configuration", string{});
        const auto package = std::find_if(packages.begin(), packages.end(), [&](const auto& value) {
            return value.name == name && value.version == record.value("version", string{}) && u8(value.descriptor) == variant.value("descriptor", string{});
        });
        if (package == packages.end()) fail("cps-catalog", "catalog record lost its loaded descriptor identity");
        if (!options.cps_configuration.empty() && configuration != options.cps_configuration) continue;
        if (!options.cps_components.empty()) {
            bool wanted = false;
            for (auto spelling : options.cps_components) {
                if (spelling.starts_with(':')) spelling = name + spelling;
                else if (spelling.find(':') == string::npos && spelling != name) spelling = name + ":" + spelling;
                const auto parsed = take(cps::parse_component(spelling, name, options.cps_configuration));
                const bool selected = parsed.component.empty() ? std::find(package->default_components.begin(), package->default_components.end(), component) != package->default_components.end() : parsed.component == component;
                if (parsed.package == name && selected && (parsed.configuration.empty() || parsed.configuration == configuration)) wanted = true;
            }
            if (!wanted) continue;
        }
        if (!options.cps_version.empty() && !take(cps::version_requirement_matches(*package, options.cps_version, options.cps_exact))) continue;
        const auto& registry = record.at("metadata").at("registry_package");
        Json metadata = record;
        // This is the collector's explicit metadata-only declaration, copied
        // without upgrading it into an installed/native consumable permission.
        if (registry.contains("provenance") && registry.at("provenance").contains("material")) metadata["material"] = registry.at("provenance").at("material");
        CatalogCpsUsageOptions selected;
        selected.component = component; selected.configuration = configuration;
        selected.language = options.cps_language; selected.windows = platform.value("kernel", string{}) == "windows";
        selected.target = platform;
        auto usage = take(catalog_cps_usage(*package, registry, metadata, selected));
        usage["id"] = record.at("id"); usage["provider"] = "cps"; usage["registryIdentity"] = options.catalog_registry;
        usage["snapshot"] = options.catalog_snapshot; usage["version"] = package->version;
        rows.push_back(std::move(usage));
    }
    if (rows.empty()) fail("cps-catalog", "no explicit CPS catalog component/configuration matched the request");
    return {{"format", "cx-cps-catalog-usage/1"}, {"records", rows}, {"consumptionAllowed", false}};
}

// The current scoped model is declarative and entirely local. It never
// consults ambient search roots, fetches a package, probes an artifact or
// runs a compiler. Legacy material operations are separate later work.
Path model_local_path(const string& value,const char* role) {
    if(value.empty() || value.find("://")!=string::npos || value.starts_with("//") ||
       value.starts_with("\\\\") || value.find('\0')!=string::npos)
        fail("cps-input",string(role)+" requires an explicit local path");
    const auto p=path(value);
    if(p.has_root_name() && !p.is_absolute())fail("cps-input","drive-relative CPS paths are unsupported");
    return fs::absolute(p).lexically_normal();
}
Json model_target_platform(const Options& options) {
    if(!options.cps_platform.empty())return take(cps::load_document(model_local_path(options.cps_platform,"platform")));
    const auto target=options.target.empty()?host():machine(options.target);
    auto arch=target.arch;
    if(arch=="x64" || arch=="amd64")arch="x86_64";
    if(arch=="arm64")arch="aarch64";
    // Identity metadata is not evidence for a particular C or C++ runtime.
    return {{"isa",arch},{"kernel",target.os}};
}
std::vector<cps::Package> load_model_packages(const Options& options,const Json& platform,cps::SearchWork& search_work) {
    cps::SearchOptions search;
    search.windows=platform.value("kernel",string{})=="windows";
    for(const auto& root:options.cps_paths)search.environment_paths.push_back(model_local_path(root,"search directory"));
    for(const auto& root:options.cps_prefixes)search.prefixes.push_back(model_local_path(root,"search prefix"));
    const cps::Limits limits;
    std::vector<cps::Package> packages;
    std::set<Path> loaded;
    std::size_t bytes=0,files=0,nodes=0,entries=0;
    auto add=[&](const Path& input) {
        const auto descriptor=fs::absolute(input).lexically_normal();
        if(!loaded.insert(descriptor).second)return;
        if(packages.size()>=limits.max_packages)fail("cps-limit","explicit CPS candidate count exceeds budget");
        if(bytes>=limits.max_bytes || files>=limits.max_packages || nodes>=limits.max_nodes || entries>=limits.max_directory_entries)
            fail("cps-limit","aggregate explicit CPS model input exceeds budget");
        auto remaining=limits;
        remaining.max_bytes-=bytes;remaining.max_packages-=files;remaining.max_nodes-=nodes;
        remaining.max_directory_entries-=entries;
        auto package=take(cps::load_package(descriptor,remaining));
        const auto& work=package.work;
        if(work.descriptor_bytes>limits.max_bytes-bytes ||
           work.descriptor_files>limits.max_packages-files ||
           work.json_nodes>limits.max_nodes-nodes || work.directory_entries>limits.max_directory_entries-entries)
            fail("cps-limit","aggregate explicit CPS model input exceeds budget");
        bytes+=work.descriptor_bytes;files+=work.descriptor_files;nodes+=work.json_nodes;entries+=work.directory_entries;
        packages.push_back(std::move(package));
    };
    if(!options.cps_input.empty())add(model_local_path(options.cps_input,"descriptor"));
    // A named search is explicitly ordered and only locates the named root.
    // Dependencies must be supplied as local package-file candidates; an
    // unused requirement never causes a filesystem search.
    if(!options.cps_paths.empty() || !options.cps_prefixes.empty())
        for(const auto& file:take(cps::find_candidates(options.cps_name,search,limits,search_work)))add(file);
    for(const auto& file:options.cps_files)add(model_local_path(file,"candidate descriptor"));
    if(packages.empty())fail("cps-package","no explicitly supplied CPS package was located");
    if(!options.cps_input.empty() && !options.cps_name.empty() && packages.front().name!=options.cps_name)
        fail("cps-input","--name differs from the explicit root descriptor");
    if(!options.cps_name.empty() && std::none_of(packages.begin(),packages.end(),[&](const auto& p){return p.name==options.cps_name;}))
        fail("cps-missing-package","named CPS root was not supplied: "+options.cps_name);
    return packages;
}
Json model_only(Json result) {
    result["modelScope"]="native-cps-model-v1";
    result["metadataOnly"]=true;
    result["materialized"]=false;
    result["consumptionAllowed"]=false;
    return result;
}
Json execute_cps_model(const Options& options) {
    validate_cps_model_options(options);
    const auto& operation=options.cps_operation;
    if(operation=="capabilities")
        return model_only({{"format","cx-cps-capabilities/1"},{"schema","0.15"},
            {"operations",{"inspect","resolve","import","export","export-split","capabilities"}},
            {"componentTypes",{"interface","symbolic","archive","dylib","module","executable","jar"}},
            {"search",{{"explicitDescriptors",true},{"explicitNamedPaths",true},{"ambientSearch",false},
                       {"dependencies","explicit-package-file"}}},
            {"artifactProbing",false},{"installation",true},{"execution",false},
            {"nativeInstallation",{{"scope","native-cps-installed-v1"},{"operation","install"},
                {"target","linux-x64"},{"componentTypes",{"interface","archive"}},
                {"consumptionMode","ordinary-native"},{"bodySafety","unproved"}}}});
    if(operation=="export" || operation=="export-split") {
        auto description=take(cps::load_document(model_local_path(options.cps_input,"export description")));
        if(operation=="export")return take(cps::export_package(description));
        auto documents=take(cps::export_split_documents(description));
        Json files=Json::object();
        for(auto& [name,content]:documents)files[name]=std::move(content);
        return model_only({{"format","cx-cps-documents/1"},{"files",files}});
    }
    if(operation=="inspect" || operation=="import") {
        auto package=take(cps::load_package(model_local_path(options.cps_input,"descriptor")));
        if(operation=="inspect")return model_only(cps::package_json(package));
        string name,configuration=options.cps_configuration;
        if(!options.cps_components.empty()) {
            auto requested=cps_model_requested_components(options,package.name);
            const auto ref=take(cps::parse_component(requested.front()));
            if(ref.package!=package.name || ref.component.empty() || ref.same_configuration)
                fail("cps-input","import component must identify one component of the actual local descriptor");
            name=ref.component;configuration=ref.configuration;
        }
        auto result=take(cps::registry_package(package,name,configuration));
        auto work=package.work;if(!name.empty())++work.component_selections;
        result["work"]=cps::model_work_json(work);
        return model_only(std::move(result));
    }
    const auto platform=model_target_platform(options);
    (void)take(cps::platform_matches(Json::object(),platform));
    cps::SearchWork search_work;
    auto packages=load_model_packages(options,platform,search_work);
    const auto name=options.cps_name.empty()?packages.front().name:options.cps_name;
    Json inputs=Json::array();
    cps::ModelWork input_work;
    for(const auto& p:packages){
        inputs.push_back({{"name",p.name},{"version",p.version},{"descriptor",u8(p.descriptor)},
                          {"work",cps::model_work_json(p.work)}});
        const auto& w=p.work;
        input_work.descriptor_files+=w.descriptor_files;input_work.descriptor_bytes+=w.descriptor_bytes;
        input_work.json_nodes+=w.json_nodes;input_work.max_json_depth=std::max(input_work.max_json_depth,w.max_json_depth);
        input_work.directory_entries+=w.directory_entries;input_work.components+=w.components;
        input_work.configurations+=w.configurations;input_work.requirements+=w.requirements;
        input_work.ignored_components+=w.ignored_components;
    }
    if(!options.cps_version.empty()) {
        for(auto it=packages.begin();it!=packages.end();) {
            if(it->name==name && !take(cps::version_requirement_matches(*it,options.cps_version,options.cps_exact)))
                it=packages.erase(it);
            else ++it;
        }
        if(std::none_of(packages.begin(),packages.end(),[&](const auto& p){return p.name==name;}))
            fail("cps-missing-package","no explicitly supplied CPS package satisfies requested version: "+name);
    }
    const auto requested=cps_model_requested_components(options,name);
    cps::ResolveOptions context;
    context.language=options.cps_language;context.target=platform;
    if(!options.cps_configuration.empty())context.preferences.push_back(options.cps_configuration);
    const auto selected=take(cps::resolve(packages,requested,context));
    return model_only({{"format","cx-cps-resolution/1"},{"target",platform},{"requested",requested},
        {"selected",selected.selected},{"usage",cps::usage_json(selected.usage)},
        {"modelInputs",inputs},{"modelInputWork",cps::model_work_json(input_work)},
        {"searchWork",cps::search_work_json(search_work)},{"work",cps::model_work_json(selected.work)}});
}
void write_cps_model_output(const Options& options,const Json& value) {
    if(options.out.empty())return;
    const auto output=model_local_path(options.out,"output");
    const auto parent=output.parent_path();
    std::error_code ec;
    if(!fs::is_directory(fs::symlink_status(parent,ec)) || ec ||
       fs::weakly_canonical(parent,ec)!=parent || ec)
        fail("cps-output","CPS output requires an existing ordinary parent directory");
    const auto status=fs::symlink_status(output,ec);
    if(ec && ec!=std::errc::no_such_file_or_directory)
        fail("cps-output","cannot inspect CPS output");
    if(options.cps_operation=="export-split") {
        if(fs::exists(status) || fs::is_symlink(status))
            fail("cps-output","split CPS output requires a new local directory");
        const auto& files=value.at("files");
        const Json* base=nullptr;
        for(const auto& [name,doc]:files.items()) {
            if(Path(name).filename()!=Path(name) || Path(name).extension()!=".cps" ||
               name.find_first_of("/\\\\:\r\n")!=string::npos)
                fail("cps-output","invalid split CPS filename");
            if(!doc.contains("configuration")) {
                if(base)fail("cps-output","split CPS model requires one base descriptor");
                base=&doc;
                (void)take(cps::package_prefix(output/path(name),doc));
            }
        }
        if(!base)fail("cps-output","split CPS model has no base descriptor");
        const auto staged=parent/("."+output.filename().string()+".pending-"+nonce());
        if(!fs::create_directory(staged))fail("cps-output","cannot reserve split CPS output directory");
        try {
            for(const auto& [name,doc]:files.items())write(staged/path(name),doc.dump(2)+"\n");
            if(fs::exists(output) || fs::is_symlink(output))fail("cps-output","split CPS output already exists");
            fs::rename(staged,output);
        }catch(...) {
            std::error_code ignored;fs::remove_all(staged,ignored);throw;
        }
        return;
    }
    if(fs::exists(status) && !fs::is_regular_file(status))
        fail("cps-output","expected a regular local CPS output");
    if(!options.cps_input.empty() && output==model_local_path(options.cps_input,"input"))
        fail("cps-output","CPS output cannot replace its input");
    for(const auto& input:options.cps_files)
        if(output==model_local_path(input,"candidate"))fail("cps-output","CPS output cannot replace an input candidate");
    if(!options.cps_platform.empty() && output==model_local_path(options.cps_platform,"platform"))
        fail("cps-output","CPS output cannot replace its platform input");
    if(options.cps_operation=="export") {
        if(output.extension()!=".cps")fail("cps-output","CPS export output must be a .cps descriptor");
        const auto name=value.at("name").get<string>();
        auto lower=name;std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(output.stem()!=Path(name) && output.stem()!=Path(lower))
            fail("cps-output","CPS export filename must match the actual package name");
        (void)take(cps::package_prefix(output,value));
    }else if(output.extension()!=".json")fail("cps-output","CPS model report output must be a .json file");
    write(output,value.dump(2)+"\n");
}
Json execute_cps_install(const Options& opt) {
    if(opt.cps_input.empty()||opt.cps_prefixes.size()!=1||opt.target!="linux-x64"||
       !opt.cps_name.empty()||!opt.cps_version.empty()||opt.cps_exact||
       !opt.cps_files.empty()||!opt.cps_paths.empty()||!opt.cps_platform.empty()||
       !opt.cps_artifacts.empty()||!opt.cps_installation.empty()||!opt.cps_runtime_destination.empty()||
       !opt.cps_cmake_target.empty()||!opt.cps_cmake_prefix.empty()||opt.cps_cmake_prefix_from_include!="."||
       !opt.catalog_snapshot.empty()||(opt.catalog_registry!="all"&&!opt.catalog_registry.empty())||
       opt.force||opt.cps_language!="cpp"||opt.cps_backend!="cxc"||!opt.out.empty())
        fail("cps-input","install requires explicit --from local CPS, one --prefix managed destination, --target linux-x64 and optional component/configuration");
    const auto descriptor=model_local_path(opt.cps_input,"source descriptor");
    if(descriptor.extension()!=".cps")fail("cps-input","install source must be a CPS descriptor");
    native_cps_regular_directory(descriptor.parent_path());
    native_cps_validate_file_path(descriptor.parent_path(),descriptor.filename());
    const auto package=take(cps::load_package(descriptor));
    const auto requested=cps_model_requested_components(opt,package.name);
    cps::ResolveOptions context;context.target={{"kernel","linux"},{"isa","x86_64"}};
    if(!opt.cps_configuration.empty())context.preferences.push_back(opt.cps_configuration);
    const auto resolved=take(cps::resolve({package},requested,context));
    return native_cps_install(package,resolved,requested,model_local_path(opt.cps_prefixes.front(),"managed destination"));
}
Json execute_cps(const Options& options) {
    if(cps_model_operation(borrow_cps_model_operation(options.cps_operation)))return execute_cps_model(options);
    if(options.cps_operation=="install")return execute_cps_install(options);
    if(options.cps_operation=="tool-runtime-closure") {
        const auto input=local_json(options.cps_input);
        cps::Usage usage; usage.tools=input.at("tools").get<Strings>();
        std::vector<cps::ResolvedToolIdentity> identities;
        for(const auto& row:input.at("identities"))
            identities.push_back({row.at("tool").get<string>(),{row.at("package").get<string>(),
                row.at("component").get<string>(),row.value("configuration",string{}),row.value("target",string{})}});
        return take(cps::tool_runtime_closure(usage,input.at("manifest"),identities));
    }
    if(options.cps_operation=="component-selection") {
        const auto input=local_json(options.cps_input);
        std::vector<cps::Package> packages;
        for(const auto& file:options.cps_files)packages.push_back(take(cps::load_package(fs::absolute(path(file)))));
        std::vector<cps::DependencyComponentCandidate> candidates;
        for(const auto& row:input.at("candidates"))candidates.push_back({row.at("package").get<string>(),
            row.at("component").get<string>(),row.value("configuration",string{}),row.at("request").get<string>()});
        cps::ResolveOptions resolve;
        resolve.language=options.cps_language;
        resolve.target=input.at("target");
        const auto selected=cps::select_dependency_component(packages,candidates,input.at("target"),resolve);
        const auto status=[](cps::NativeAbiStatus value) {
            return value==cps::NativeAbiStatus::compatible?"compatible":
                value==cps::NativeAbiStatus::incompatible?"incompatible":"unknown";
        };
        Json evidence=Json::array();
        for(const auto& row:selected.candidates) {
            Json item{{"package",row.candidate.package},{"component",row.candidate.component},
                {"configuration",row.candidate.configuration},{"status",status(row.abi.status)},{"reasons",row.abi.reasons}};
            if(row.resolution_error)item["resolutionError"]=row.resolution_error->message;
            if(row.resolution)item["usage"]=cps::usage_json(row.resolution->usage);
            evidence.push_back(std::move(item));
        }
        return Json{{"status",status(selected.status)},{"selected",selected.index?Json(*selected.index):Json(nullptr)},
            {"candidates",std::move(evidence)}};
    }
    if(options.cps_operation=="installed-resource") {
        if(options.cps_input.empty() || options.cps_components.size()>1)
            fail("cps-input","installed-resource requires --from local.install.json; at most one --component");
        cps::InstalledResourceQuery query{options.cps_name,
            options.cps_components.empty()?string{}:options.cps_components.front(),{},
            options.cps_configuration,"resource"};
        return take(cps::installed_resource_query(local_json(options.cps_input),query));
    }
    if(options.cps_operation=="installed-component") {
        if(options.cps_input.empty() || options.cps_runtime_destination.empty() || options.cps_components.size()>1)
            fail("cps-input","installed-component requires --from prefix-relative.install.json and --destination PREFIX; at most one --component");
        cps::InstalledComponentQuery query{options.cps_name,options.cps_configuration,
            options.cps_components.empty()?string{}:options.cps_components.front()};
        return take(cps::installed_component_query(fs::absolute(path(options.cps_runtime_destination)),
            path(options.cps_input),query));
    }
    if(options.cps_operation=="offline-usage") {
        if(options.cps_input.empty() || options.cps_name.empty())
            fail("cps-input","offline-usage requires --from explicit.cps and --name; supply every dependency using --file");
        std::vector<Path> descriptors{fs::absolute(path(options.cps_input))};
        for(const auto& file:options.cps_files) descriptors.push_back(fs::absolute(path(file)));
        auto requested=options.cps_components.empty()?Strings{options.cps_name}:options.cps_components;
        for(auto& component:requested) {
            if(component.starts_with(':')) component=options.cps_name+component;
            else if(component.find(':')==string::npos && component!=options.cps_name) component=options.cps_name+":"+component;
            if(!options.cps_configuration.empty() && component.find('@')==string::npos) component+="@"+options.cps_configuration;
        }
        cps::ResolveOptions selected; selected.language=options.cps_language; selected.target=target_platform(options);
        if(!options.cps_configuration.empty()) selected.preferences={options.cps_configuration};
        auto usage=take(cps::offline_package_usage(descriptors,requested,selected));
        return {{"format","cx-cps-offline-usage/1"},{"selected",usage.selected},{"dependencySearchPerformed",false},{"fetched",false},
            {"usage",{{"includes",usage.usage.includes},{"embeds",usage.usage.embeds},{"definitions",usage.usage.definitions},
                {"compileFlags",usage.usage.compile_flags},{"compileFeatures",usage.usage.compile_features},
                {"linkLibraries",usage.usage.link_libraries},{"linkFlags",usage.usage.link_flags},
                {"runtimeFiles",usage.usage.runtime_files},{"tools",usage.usage.tools},{"moduleMetadata",usage.usage.module_metadata}}}};
    }
    if (options.cps_operation == "pkg-config-import") {
        if (options.cps_input.empty()) fail("cps-input", "pkg-config-import requires --from <local .pc file>");
        const auto file = path(options.cps_input);
        const auto spelling = u8(file);
        cps::PkgConfigImportOptions selected;
        if (spelling.find("://") != string::npos || spelling.starts_with("//") || spelling.starts_with("\\\\") ||
            !fs::is_regular_file(file) || fs::file_size(file) > selected.max_bytes) fail("cps-input", "pkg-config-import requires a bounded explicit local .pc file");
        selected.name = options.cps_name; selected.language = options.cps_language;
        if (options.cps_components.size() > 1) fail("cps-input", "pkg-config-import accepts one component name");
        if (!options.cps_components.empty()) selected.component = options.cps_components.front();
        auto imported = take(cps::pkgconfig_import(read(file), fs::absolute(file).lexically_normal(), selected));
        return {{"format", "cx-cps-pkg-config-import/1"}, {"descriptor", std::move(imported.descriptor)}, {"metadata", std::move(imported.metadata)}};
    }
    if (options.cps_operation == "export-workspace") {
        if (options.cps_input.empty() || options.cps_installation.empty())
            fail("cps-input", "export-workspace requires --from workspace and --installation mapping.json");
        const auto mapping=local_json(options.cps_installation);
        const auto exported=take(cps::export_workspace_installation(path(options.cps_input),mapping));
        if(!options.cps_artifacts.empty() || mapping.contains("nativeLayout")) {
            if(options.cps_runtime_destination.empty())
                fail("cps-input","observed export-workspace requires --destination for the explicit installation prefix");
            return take(cps::observe_workspace_installation(exported,mapping,
                options.cps_artifacts.empty()?Json::object():local_json(options.cps_artifacts),path(options.cps_runtime_destination)));
        }
        return exported;
    }
    if (options.cps_operation == "export-project") {
        if (options.cps_input.empty() || options.cps_installation.empty())
            fail("cps-input", "export-project requires --from cx.toml and --installation");
        const auto file = path(options.cps_input);
        Json manifest = file.extension() == ".toml" ? parse_toml(read(file), u8(file))
                                                    : local_json(options.cps_input);
        const auto installation = local_json(options.cps_installation);
        if (!options.cps_artifacts.empty()) {
            if (!installation.contains("artifactDescription")) fail("cps-input", "export-project with --artifacts requires installation.artifactDescription with explicit mappings");
            const auto records = take(cps::project_export_files(manifest, installation, local_json(options.cps_artifacts), installation.at("artifactDescription")));
            Json files = Json::object();
            for (const auto& record : records) files[record.at("path").get<string>()] = Json::parse(record.at("content").get<string>());
            return {{"format", "cx-cps-project-files/1"}, {"files", std::move(files)}, {"materialized", false}};
        }
        return take(cps::public_components(manifest, installation));
    }
    if (options.cps_operation == "install-manifest") return install_manifest_input(options);
    if (options.cps_operation == "catalog-usage") return catalog_usage_input(options);
    if (options.cps_operation == "catalog") {
        if (options.catalog_registry.empty() || options.catalog_snapshot.empty())
            fail("cps-input", "catalog requires --registry and --snapshot");
        auto packages = load_packages(options, target_platform(options));
        return take(cps::collect_catalog(packages, options.catalog_registry, options.catalog_snapshot));
    }
    if (options.cps_operation != "runtime-plan" &&
        options.cps_operation != "stage" && options.cps_operation != "runtime-stage" &&
        options.cps_operation != "graph" && options.cps_operation != "cmake" &&
        options.cps_operation != "component-tree" && options.cps_operation != "pkg-config" && options.cps_operation != "link-usage" &&
        options.cps_operation != "cmake-target" && options.cps_operation != "relocatable-usage")
        fail("cps-operation", "unknown CPS operation");
    const auto platform = target_platform(options);
    auto packages = load_packages(options, platform);
    const auto name = options.cps_name.empty() ? packages.front().name : options.cps_name;
    if (!options.cps_version.empty()) {
        for (auto it = packages.begin(); it != packages.end();) {
            if (it->name == name && !take(cps::version_requirement_matches(*it, options.cps_version, options.cps_exact)))
                it = packages.erase(it);
            else ++it;
        }
    }
    auto requested = options.cps_components.empty() ? Strings{name} : options.cps_components;
    for (auto& component : requested) {
        if (component.starts_with(':')) component = name + component;
        else if (component.find(':') == string::npos && component != name) component = name + ":" + component;
        if (!options.cps_configuration.empty() && component.find('@') == string::npos)
            component += "@" + options.cps_configuration;
    }
    cps::ResolveOptions context;
    context.language = options.cps_language;
    context.target = platform;
    if (!options.cps_configuration.empty()) context.preferences.push_back(options.cps_configuration);
    if (options.cps_operation == "graph") return take(cps::dependency_graph(packages, requested, context));
    if (options.cps_operation == "component-tree") {
        auto tree=take(cps::component_tree(packages,requested,context));
        auto report=cps::component_tree_json(tree);
        report["componentUsage"]=cps::native_component_dependency_usage_json(
            cps::native_component_dependency_usage(tree,Json::object()));
        return report;
    }
    auto resolved = take(cps::resolve(packages, requested, context));
    if (options.cps_operation == "relocatable-usage") {
        if (options.cps_cmake_prefix.empty()) fail("cps-input", "relocatable-usage requires --install-prefix <explicit installation prefix>");
        return {{"format", "cx-cps-relocatable-usage/1"}, {"selected", resolved.selected},
            {"usage", cps::usage_json(take(cps::relocatable_usage(path(options.cps_cmake_prefix), resolved.usage)))}, {"materialized", false}};
    }
    if (options.cps_operation == "cmake-target") {
        if (options.cps_cmake_target.empty() || requested.size() != 1) fail("cps-input", "cmake-target requires one root component and --cmake-target");
        auto root = take(cps::parse_component(requested.front()));
        const auto requested_component = root.component;
        const cps::Package* package = nullptr;
        for (const auto& row : resolved.selected) {
            if (row.value("package", string{}) != root.package || (!requested_component.empty() && row.value("component", string{}) != requested_component)) continue;
            if (package) fail("cps-input", "cmake-target requires an unambiguous single root component");
            for (const auto& candidate : packages)
                if (candidate.name == root.package && candidate.version == row.value("version", string{}) && u8(candidate.descriptor) == row.value("descriptor", string{})) { package = &candidate; break; }
            root.component = row.at("component").get<string>();
        }
        if (!package || root.component.empty()) fail("cps-input", "cmake-target could not identify the actual selected root descriptor");
        Strings configurations = options.cps_configuration.empty() ? package->configurations : Strings{options.cps_configuration};
        if (configurations.empty()) configurations.push_back(string{});
        std::vector<cps::SelectedComponent> selections;
        std::vector<cps::Resolution> closures;
        for (const auto& configuration : configurations) {
            selections.push_back(take(cps::select_component(*package, root.component, {}, configuration)));
            auto selected = context; selected.preferences.clear();
            if (!configuration.empty()) selected.preferences.push_back(configuration);
            closures.push_back(take(cps::resolve(packages, {root.package + ":" + root.component}, selected)));
        }
        auto target = take(cps::cmake_target_import(*package, selections, options.cps_cmake_target, options.cps_language,
            platform.value("kernel", string{}) == "windows"));
        Json selected = Json::array();
        for (std::size_t i = 0; i < closures.size(); ++i) {
            auto& configuration = target.configurations.at(i);
            configuration.usage = closures[i].usage;
            const auto own = [&](const string& file) { return !file.empty() && (file == configuration.location || file == configuration.implib); };
            std::erase_if(configuration.usage.link_libraries, own);
            std::erase_if(configuration.usage.runtime_files, own);
            std::erase_if(configuration.usage.tools, own);
            selected.push_back({{"configuration", configuration.configuration}, {"components", closures[i].selected}});
        }
        return {{"format", "cx-cps-cmake-target/1"}, {"target", options.cps_cmake_target}, {"selected", selected},
            {"cmake", take(cps::cmake_target_import_file({target}))}, {"relocatable", false}, {"executed", false}};
    }
    if (options.cps_operation == "link-usage") {
        const auto split = take(cps::split_link_usage(packages, resolved, context));
        Json entries = Json::array();
        for (const auto& entry : split.entries) entries.push_back({{"name", entry.name}, {"configuration", entry.configuration},
            {"compile", entry.compile}, {"link", entry.link}, {"runtime", entry.runtime}, {"usage", cps::usage_json(entry.usage)}});
        const auto section = [&](const cps::Usage& usage) { return Json{{"usage", cps::usage_json(usage)}, {"native", take(cps::native_arguments(usage, options.cps_backend))}}; };
        return {{"format", "cx-cps-link-usage/1"}, {"selected", resolved.selected}, {"entries", entries},
            {"public", section(split.public_usage)}, {"private", section(split.private_usage)}, {"ordered", section(split.ordered_usage)}};
    }
    if (options.cps_operation == "runtime-plan" || options.cps_operation == "stage" || options.cps_operation == "runtime-stage") {
        if (options.cps_runtime_destination.empty()) fail("cps-input", "runtime plan/stage requires --destination");
        cps::RuntimePlanOptions selection;
        selection.destination_directory = path(options.cps_runtime_destination);
        selection.configuration = options.cps_configuration;
        selection.target = platform;
        selection.windows = platform.value("kernel", string{}) == "windows";
        auto plan = take(cps::runtime_plan(resolved.usage, selection));
        if (options.cps_operation != "runtime-plan") {
            cps::RuntimeStageOptions delivery;
            delivery.destination_directory = selection.destination_directory;
            delivery.replace = options.force;
            auto result = take(cps::stage_runtime(plan, delivery));
            result["selected"] = resolved.selected;
            return result;
        }
        Json files = Json::array(), directories = Json::array();
        for (const auto& file : plan.files)
            files.push_back({{"source", u8(file.source)}, {"destination", u8(file.destination)}});
        for (const auto& directory : plan.search_directories) directories.push_back(u8(directory));
        return {{"format", "cx-cps-runtime-plan/1"}, {"configuration", plan.configuration},
                {"target", plan.target}, {"selected", resolved.selected}, {"files", std::move(files)},
                {"searchDirectories", std::move(directories)}, {"destinationDirectory", u8(selection.destination_directory)},
                {"copied", false}, {"executed", false}};
    }
    if (options.cps_operation == "pkg-config") {
        const auto selected = std::find_if(packages.begin(), packages.end(),
            [&](const cps::Package& package) { return package.name == name; });
        if (selected == packages.end()) fail("cps-input", "requested package was not found");
        cps::PkgConfigExportOptions config;
        config.name = name;
        config.description = selected->raw.value("description", name);
        config.url = selected->raw.value("website", string{});
        config.version = selected->version;
        for (const auto& component : resolved.selected) {
            if (component.value("package", string{}) == name && component.contains("version") &&
                component.at("version").is_string()) {
                config.version = component.at("version").get<string>();
                break;
            }
        }
        config.installation_prefix = options.cps_cmake_prefix;
        config.prefix_from_pcfile = options.cps_cmake_prefix_from_include;
        const auto split = take(cps::split_link_usage(packages, resolved, context));
        return {{"format", "cx-cps-pkg-config/1"}, {"name", name}, {"selected", resolved.selected},
                {"pkgConfig", take(cps::pkgconfig_export(split.public_usage, split.private_usage, config))}};
    }
    if (options.cps_operation == "cmake") {
        if (options.cps_cmake_target.empty()) fail("cps-input", "cmake requires --cmake-target");
        cps::CMakeConsumerOptions selection;
        selection.target = options.cps_cmake_target;
        selection.installation_prefix = options.cps_cmake_prefix;
        selection.prefix_from_include = options.cps_cmake_prefix_from_include;
        return {{"format", "cx-cps-cmake-consumer/1"}, {"target", selection.target},
                {"selected", resolved.selected}, {"cmake", take(cps::cmake_consumer(resolved.usage, selection))}};
    }
    fail("cps-operation","unknown CPS material operation");
}
} // namespace

int cps_command(const Options& options) {
    auto result = execute_cps(options);
    if(cps_model_operation(borrow_cps_model_operation(options.cps_operation))) {
        write_cps_model_output(options,result);
        std::cout<<json_text(result);
        return 0;
    }
    if (options.cps_operation == "pkg-config-import") {
        const auto text = result.at("descriptor").dump(2) + "\n";
        if (!options.out.empty()) write(path(options.out), text);
        if (options.json) std::cout << json_text(result); else std::cout << text;
        return 0;
    }
    if (options.cps_operation == "cmake" || options.cps_operation == "cmake-target" || options.cps_operation == "pkg-config") {
        const auto content = result.at(options.cps_operation == "pkg-config" ? "pkgConfig" : "cmake").get<string>();
        if (!options.out.empty()) write(path(options.out), content);
        if (options.json) std::cout << json_text(result);
        else std::cout << content;
        return 0;
    }
    if (!options.out.empty()) {
        if (options.cps_operation == "export-split" || options.cps_operation == "export-workspace" || result.value("format", string{}) == "cx-cps-project-files/1") {
            const auto directory = path(options.out);
            fs::create_directories(directory);
            for (const auto& [name, value] : result.at("files").items()) {
                const auto file=directory / path(name);
                fs::create_directories(file.parent_path());
                write(file, value.dump(2) + "\n");
            }
        } else write(path(options.out), result.dump(2) + "\n");
    }
    std::cout << json_text(result);
    return result.is_object() && !result.value("ok", true) ? 1 : 0;
}

} // namespace cx
