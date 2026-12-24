// SPDX-License-Identifier: Apache-2.0
#include "cps_install_delivery.hpp"
#include "cps_header_install_usage.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <set>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cx::cps {
namespace {
Error failure(string text,const Path& source={}) {
    return {"cps-install-package",std::move(text),source};
}
string text(const Json& value,const char* field) {
    if(!value.contains(field) || !value.at(field).is_string() || value.at(field).get_ref<const string&>().empty())
        throw std::invalid_argument(string("Missing nonempty string: ")+field);
    const auto result=value.at(field).get<string>();
    if(result.find('\0')!=string::npos || result.find_first_of("\r\n")!=string::npos)
        throw std::invalid_argument(string("Invalid string: ")+field);
    return result;
}
bool redirected(const Path& value) {
    std::error_code error;
    const auto status=fs::symlink_status(value,error);
    if(error && error!=std::errc::no_such_file_or_directory)
        throw fs::filesystem_error("Could not inspect explicit install path",value,error);
    if(fs::is_symlink(status)) return true;
#ifdef _WIN32
    const auto attributes=GetFileAttributesW(value.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_REPARSE_POINT)) return true;
#endif
    return false;
}
void directory(const Path& value,bool create) {
    Path current=value.root_path();
    if(current.empty()) throw std::invalid_argument("Installation directories must be absolute");
    for(const auto& component:value.relative_path()) {
        current/=component;
        if(redirected(current)) throw std::invalid_argument("Installation crosses a linked directory: "+u8(current));
        if(fs::exists(current)) {
            if(!fs::is_directory(current)) throw std::invalid_argument("Install parent is not a directory: "+u8(current));
        } else if(create && !fs::create_directory(current))
            throw std::invalid_argument("Could not create installation directory: "+u8(current));
    }
}
Path install_relative(const Path& value) {
    const auto spelling=u8(value);
    if(value.empty() || value.is_absolute() || value.has_root_path() ||
       spelling.find_first_of("\\:\r\n")!=string::npos || spelling.find('\0')!=string::npos)
        throw std::invalid_argument("Destination must be an ordinary prefix-relative file");
    for(const auto& part:value) if(part==".." || part==".")
        throw std::invalid_argument("Destination cannot contain parent or dot components");
    if(value.filename().empty()) throw std::invalid_argument("Destination must name a file");
    return value;
}
string coordinate(const Path& value) {
    auto result=u8(value.lexically_normal());
#ifdef _WIN32
    for(auto& character:result) if(character>='A' && character<='Z') character+=char('a'-'A');
#endif
    return result;
}
struct Delivery { Path source,destination; string content,package,kind; bool document=false; };

void write_delivery(const Delivery& delivery, const Path& destination) {
    if (!delivery.document) {
        if (!fs::copy_file(delivery.source, destination))
            throw std::runtime_error("Artifact was not copied");
        return;
    }
    if (fs::exists(destination)) throw std::invalid_argument("Install document already exists");
    std::ofstream output(destination, std::ios::binary | std::ios::out | std::ios::noreplace);
    if (!output) throw std::runtime_error("Could not open install document");
    output.write(delivery.content.data(), static_cast<std::streamsize>(delivery.content.size()));
    output.close();
    if (!output) throw std::runtime_error("Could not write complete install document");
}

void replace_delivery(const Delivery& delivery) {
    // Stage beside the destination so the final rename replaces one directory
    // entry. On Linux, a running tool keeps its original executable mapping.
    static std::atomic<std::uint64_t> serial{0};
    const auto parent = delivery.destination.parent_path();
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto candidate = parent / (".cx-cps-stage-" + std::to_string(ticks) + "-" +
            std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
        std::error_code create_error;
        if (!fs::create_directory(candidate, create_error)) {
            if (!create_error || create_error == std::errc::file_exists) continue;
            throw fs::filesystem_error("Could not stage install replacement", candidate, create_error);
        }
        const auto staged = candidate / "payload";
        struct Cleanup {
            const Path& file;
            const Path& directory;
            ~Cleanup() {
                std::error_code ignored;
                fs::remove(file, ignored);
                fs::remove(directory, ignored);
            }
        } cleanup{staged, candidate};
        write_delivery(delivery, staged);
        if (redirected(delivery.destination))
            throw std::invalid_argument("Install destination became linked");
        fs::rename(staged, delivery.destination);
        return;
    }
    throw std::runtime_error("Could not reserve an install staging directory");
}
}
Result<std::vector<NativePackageLayout>> native_package_layout_input(
    const Json& input,const Path& explicit_prefix,const Path& source_base) {
    const auto& mapping=input.contains("nativeLayout")?input.at("nativeLayout"):input;
    try {
        if(mapping.value("format",string{})!="cx-cps-native-package-layout/1" ||
           !mapping.contains("packages") || !mapping.at("packages").is_array() ||
           mapping.at("packages").empty() || mapping.at("packages").size()>Limits{}.max_packages)
            return std::unexpected(failure("Expected cx-cps-native-package-layout/1 with explicit packages"));
        if(explicit_prefix.empty()) return std::unexpected(failure("An explicit installation prefix is required"));
        const auto prefix=fs::absolute(explicit_prefix).lexically_normal();
        const auto source_path=[&](const string& spelling) {
            auto file=path(spelling);
            if(!file.is_absolute()) {
                if(source_base.empty() || !source_base.is_absolute() || file.has_root_name())
                    throw std::invalid_argument("Relative source roots need an explicit absolute mapping/workspace base");
                file=source_base/file;
            }
            return file.lexically_normal();
        };
        std::vector<NativePackageLayout> packages;
        for(const auto& entry:mapping.at("packages")) {
            NativePackageLayout package;
            package.package=text(entry,"package"); package.version=text(entry,"version");
            package.prefix=prefix; package.descriptor=install_relative(path(text(entry,"descriptor")));
            if(!entry.contains("description") || !entry.at("description").is_object() ||
               (entry.contains("configurations") && !entry.at("configurations").is_array()))
                throw std::invalid_argument("Package needs a description and an optional configurations array");
            package.description=entry.at("description");
            package.target=entry.value("target",string{});
            if(entry.contains("sourceRoot")) {
                package.source_root=source_path(text(entry,"sourceRoot"));
            }
            for(const auto& selected:entry.value("configurations",Json::array())) {
                PackageConfigurationLayout configuration;
                configuration.source_configuration=text(selected,"sourceConfiguration");
                configuration.configuration=text(selected,"configuration");
                if(!selected.contains("artifacts") || !selected.at("artifacts").is_array())
                    throw std::invalid_argument("Configuration needs explicit artifact bindings");
                for(const auto& binding:selected.at("artifacts")) {
                    PackageArtifactBinding artifact{text(binding,"node"),install_relative(path(text(binding,"destination")))};
                    if(binding.contains("linkDestination")) artifact.link_destination=install_relative(path(text(binding,"linkDestination")));
                    if(binding.contains("debugDestinations")) {
                        if(!binding.at("debugDestinations").is_object())
                            throw std::invalid_argument("debugDestinations must be a kind/destination map");
                        for(const auto& [kind,value]:binding.at("debugDestinations").items()) {
                            if(kind.empty() || !value.is_string()) throw std::invalid_argument("Debug destinations need explicit kind and path");
                            artifact.debug_destinations.emplace(kind,install_relative(path(value.get<string>())));
                        }
                    }
                    configuration.artifacts.push_back(std::move(artifact));
                }
                package.configurations.push_back(std::move(configuration));
            }
            if(entry.contains("runtimeStages")) {
                if(!entry.at("runtimeStages").is_array()) throw std::invalid_argument("runtimeStages must be an array");
                for(const auto& selected:entry.at("runtimeStages"))
                    package.runtime_stages.push_back({text(selected,"node"),text(selected,"configuration"),install_relative(path(text(selected,"destination")))});
            }
            if(entry.contains("resources")) {
                if(!entry.at("resources").is_array())throw std::invalid_argument("resources must be an array");
                for(const auto& resource:entry.at("resources")) {
                    auto target=resource.value("target",package.target);
                    package.resources.push_back({package.package,text(resource,"component"),text(resource,"node"),
                        target,text(resource,"sourceConfiguration"),text(resource,"configuration"),
                        source_path(text(resource,"stagedRoot")),install_relative(path(text(resource,"destination")))});
                }
            }
            if(entry.contains("publicFiles")) {
                if(!entry.at("publicFiles").is_array()) throw std::invalid_argument("publicFiles must be an array");
                for(const auto& file:entry.at("publicFiles")) {
                    const auto kind=file.value("kind",string("header"));
                    NativePublicFile selected{path(text(file,"source")),install_relative(path(text(file,"destination"))),text(file,"component")};
                    if(kind=="header") selected.kind=NativePublicFileKind::header;
                    else if(kind=="metadata") selected.kind=NativePublicFileKind::metadata;
                    else if(kind=="generated") selected.kind=NativePublicFileKind::generated;
                    else throw std::invalid_argument("Unknown public file kind: "+kind);
                    if(file.contains("includeDirectory")) selected.include_directory=install_relative(path(text(file,"includeDirectory")));
                    package.public_files.push_back(std::move(selected));
                }
            }
            if(entry.contains("publicHeaders")) {
                if(!entry.at("publicHeaders").is_array()) throw std::invalid_argument("publicHeaders must be an array");
                std::vector<PublicHeaderRoot> roots;
                for(const auto& root:entry.at("publicHeaders")) {
                    PublicHeaderRoot selected{text(root,"component"),source_path(text(root,"sourceRoot")),
                        install_relative(path(text(root,"installInclude"))),{}};
                    if(!selected.source_root.is_absolute() || !root.contains("headers") || !root.at("headers").is_array())
                        throw std::invalid_argument("publicHeaders needs an absolute sourceRoot and an explicit headers array");
                    for(const auto& file:root.at("headers")) selected.headers.push_back(path(file.get<string>()));
                    roots.push_back(std::move(selected));
                }
                auto headers=export_header_install_usage(package,roots);
                if(!headers) throw std::invalid_argument(headers.error().message);
                package.description=std::move(headers->layout.description);
                for(const auto& file:headers->files)
                    package.public_files.push_back({file.source,file.destination,file.component,NativePublicFileKind::header,{}});
            }
            if(!package.public_files.empty() && package.source_root.empty())
                throw std::invalid_argument("Public file/header delivery requires explicit package sourceRoot");
            if(entry.contains("modules")) {
                if(!entry.at("modules").is_array() || entry.at("modules").size()>4096)
                    throw std::invalid_argument("modules must be a bounded explicit delivery array");
                for(const auto& module:entry.at("modules")) {
                    bmi_delivery::DeclaredModuleMapping selected;
                    selected.component=text(module,"component"); selected.configuration=text(module,"configuration");
                    selected.source_configuration=text(module,"sourceConfiguration"); selected.node=text(module,"node");
                    selected.module_name=text(module,"name"); selected.destination=install_relative(path(text(module,"destination")));
                    const auto kind=module.value("kind",string("prebuilt_bmi"));
                    if(kind=="prebuilt_bmi") selected.kind=native_modules::FileKind::prebuilt_bmi;
                    else if(kind=="source_module") selected.kind=native_modules::FileKind::source_module;
                    else throw std::invalid_argument("Module delivery kind must be explicit source_module or prebuilt_bmi");
                    if(module.contains("source")) selected.expected_observed_path=source_path(text(module,"source"));
                    const auto& identity=module.at("identity");
                    selected.identity.compiler=text(identity,"compiler");
                    selected.identity.compiler_version=text(identity,"compiler_version");
                    selected.identity.target=text(identity,"target"); selected.identity.abi=text(identity,"abi");
                    selected.identity.cpp_standard=text(identity,"cpp_standard");
                    selected.identity.stdlib=text(identity,"stdlib"); selected.identity.bmi_format=text(identity,"bmi_format");
                    selected.identity.extra=identity;
                    for(const char* field:{"compiler","compiler_version","target","abi","cpp_standard","stdlib","bmi_format"})
                        selected.identity.extra.erase(field);
                    const auto requirements=module.value("requirements",Json::object());
                    selected.requirements.imported_modules=requirements.value("imports",Strings{});
                    selected.requirements.compile_features=requirements.value("compileFeatures",Strings{});
                    selected.requirements.compile_definitions=requirements.value("definitions",Strings{});
                    selected.requirements.compile_flags=requirements.value("compileFlags",Strings{});
                    selected.requirements.includes=requirements.value("includes",Strings{});
                    selected.requirements.header_unit=requirements.value("headerUnit",false);
                    const auto metadata=install_relative(path(text(module,"metadataDestination")));
                    const auto key=selected.component+"@"+selected.configuration;
                    const auto [found,inserted]=package.module_metadata_destinations.emplace(key,metadata);
                    if(!inserted && found->second!=metadata) throw std::invalid_argument("One IFC group has conflicting metadata destinations");
                    package.modules.push_back(std::move(selected));
                }
            }
            package.external_runtime=entry.value("externalRuntime",Json::array());
            package.host_tools=entry.value("hostTools",Json::array());
            if(!package.host_tools.is_array() || package.host_tools.size()>4096)
                throw std::invalid_argument("hostTools must be a bounded explicit array");
            packages.push_back(std::move(package));
        }
        return packages;
    } catch(const std::exception& error) {
        return std::unexpected(failure(error.what(),explicit_prefix));
    }
}
Result<Json> install_native_package_layouts(const std::vector<PackageLayoutExport>& packages,bool replace) {
    std::vector<Delivery> pending;
    std::vector<Path> source_files;
    std::set<string> destinations,sources;
    Json report{{"format","cx-cps-native-install/1"},{"ok",false},{"executed",false},
        {"copied",Json::array()},{"documents",Json::array()},{"manifests",Json::array()}};
    try {
        const auto append=[&](Delivery delivery) {
            if(pending.size()>=16384) throw std::invalid_argument("Installation file limit exceeded");
            if(!destinations.insert(coordinate(delivery.destination)).second)
                throw std::invalid_argument("Installation destinations collide: "+u8(delivery.destination));
            directory(delivery.destination.parent_path(),false);
            if(redirected(delivery.destination))
                throw std::invalid_argument("Install destination is linked: "+u8(delivery.destination));
            if(fs::exists(delivery.destination) && (!replace || !fs::is_regular_file(delivery.destination)))
                throw std::invalid_argument("Destination exists without replace, or is not a regular file: "+u8(delivery.destination));
            pending.push_back(std::move(delivery));
        };
        for(const auto& package:packages) {
            const auto prefix=fs::absolute(package.prefix).lexically_normal();
            directory(prefix,false);
            for(const auto& file:package.install_manifest.at("files")) {
                const auto source=path(text(file,"source"));
                if(!source.is_absolute() || redirected(source) || !fs::is_regular_file(source))
                    throw std::invalid_argument("Observed artifact is not a local regular file: "+u8(source));
                directory(source.parent_path(),false);
                sources.insert(coordinate(fs::canonical(source)));
                source_files.push_back(source);
                append({source,prefix/install_relative(path(text(file,"destination"))),{},package.package,text(file,"kind"),false});
            }
            for(const auto& document:package.documents)
                append({{},prefix/install_relative(document.destination),document.document.dump(2)+"\n",package.package,"descriptor",true});
            const auto descriptor=install_relative(path(text(package.install_manifest,"descriptor")));
            auto manifest_path=descriptor;
            manifest_path.replace_extension(".install.json");
            append({{},prefix/manifest_path,package.install_manifest.dump(2)+"\n",package.package,"manifest",true});
        }
        // Reject copying into any selected source, including another package's
        // artifact. No metadata document may overwrite an observed product.
        for(const auto& delivery:pending) {
            auto destination=delivery.destination;
            if(fs::exists(destination)) destination=fs::canonical(destination);
            if(sources.contains(coordinate(destination)))
                throw std::invalid_argument("Install destination aliases an observed artifact: "+u8(destination));
            if(fs::exists(destination))
                for(const auto& source:source_files)
                    if(fs::equivalent(source,destination))
                        throw std::invalid_argument("Install destination is an observed artifact alias: "+u8(destination));
        }
    } catch(const std::exception& error) {
        return std::unexpected(failure(error.what()));
    }
    for(const auto& delivery:pending) {
        try {
            directory(delivery.destination.parent_path(),true);
            if(redirected(delivery.destination)) throw std::invalid_argument("Install destination became linked");
            if (replace) replace_delivery(delivery);
            else write_delivery(delivery, delivery.destination);
            Json record{{"package",delivery.package},{"destination",u8(delivery.destination)},{"kind",delivery.kind}};
            if(!delivery.source.empty()) record["source"]=u8(delivery.source);
            report[delivery.document?(delivery.kind=="manifest"?"manifests":"documents"):"copied"].push_back(std::move(record));
        } catch(const std::exception& error) {
            report["error"]={{"code","cps-install-write"},{"message",error.what()},{"destination",u8(delivery.destination)}};
            report["partial"]=!report.at("copied").empty() || !report.at("documents").empty() || !report.at("manifests").empty();
            return report;
        }
    }
    report["ok"]=true; report["materialized"]=true; report["partial"]=false; return report;
}
Result<void> update_native_install_manifest(const PackageLayoutExport& package,const Json& manifest) {
    try {
        auto destination=install_relative(path(text(package.install_manifest,"descriptor")));
        destination.replace_extension(".install.json");
        destination=fs::absolute(package.prefix).lexically_normal()/destination;
        directory(destination.parent_path(),false);
        if(redirected(destination) || !fs::is_regular_file(destination))
            return std::unexpected(failure("Installation manifest is absent or linked",destination));
        const auto content=manifest.dump(2)+"\n";
        std::ofstream output(destination,std::ios::binary|std::ios::trunc);
        if(!output) return std::unexpected(failure("Could not update the installed manifest",destination));
        output.write(content.data(),static_cast<std::streamsize>(content.size())); output.flush();
        if(!output) return std::unexpected(failure("Could not write the runtime installation manifest",destination));
        return {};
    } catch(const std::exception& error) { return std::unexpected(failure(error.what(),package.prefix)); }
}
}
