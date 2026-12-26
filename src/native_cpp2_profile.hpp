// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_sources.hpp"
#include "native_production_facts.hpp"

namespace cx {
inline constexpr const char* native_cpp2_scope="native-cpp2-scalar-v1";
inline constexpr std::size_t native_cpp2_report_limit=64*1024;
inline constexpr std::uintmax_t native_cpp2_source_limit=262144;

inline bool native_cpp2_source(const Path& source) {
    return source.extension()==".cpp2";
}
inline bool native_cpp2_requested(const Plan& plan,const Options& opt) {
    for(const auto& [id,node]:plan.nodes) {
        if(!node.cfg.contains("native"))continue;
        const auto& config=node.cfg.at("native");
        if(!config.contains("sources"))continue;
        for(const auto& source:native_sources(config,opt.release))
            if(source.is_string()&&native_cpp2_source(path(source.get<string>())))return true;
    }
    return false;
}
inline bool native_cpp2_capability(const Json& sdk) {
    try {return sdk.at("capabilities").at("cpp2FrontendScope")==native_cpp2_scope;}
    catch(const Json::exception&){return false;}
}
inline Path native_cpp2_sidecar(Path object) {
    object+=".native-cpp2.json";return object;
}
inline Path native_cpp2_dependency_sidecar(Path object) {
    object+=".native-cpp2-dependencies.json";return object;
}
inline std::optional<std::uintmax_t> native_cpp2_source_extent(const Path& source) {
    std::error_code ec;
    if(!native_cpp2_source(source)||!fs::is_regular_file(source,ec)||ec||
       fs::is_symlink(source,ec)||ec)return {};
    const auto size=fs::file_size(source,ec);
    if(ec||size==0||size>native_cpp2_source_limit)return {};
    return size;
}
// The producer's report surrounds its actual completed CXC object. Check
// the exact source, edition, safety selection, physical extent and actual
// in-memory mapping work; do not reconstruct or guess its generated text.
inline bool native_cpp2_fact_matches(const Json& report,const Path& cwd,const Path& source,
        const Path& raw_object,int edition,bool strict,std::uintmax_t source_bytes,std::uintmax_t object_bytes) {
    try {
        if(!report.is_object()||report.at("schema")!="cxc.native-cpp2.v1"||
           report.at("scope")!=native_cpp2_scope||report.at("accepted")!=true||
           !native_fact_source(report.at("source"),cwd,source)||
           !native_fact_source(report.at("object"),cwd,raw_object)||
           !report.at("cxxEdition").is_number_unsigned()||report.at("cxxEdition")!=edition||
           !report.at("strict").is_boolean()||report.at("strict")!=strict)return false;
        for(const auto* key:{"sourceBytes","generatedBytes","tokens","functions","parameters","statements",
                            "exactMappedTokens","syntheticTokens","mappedCopiedBytes","mappedAnchoredBytes",
                            "unmappedBytes","mapSegments","objectBytes"})
            if(!report.at(key).is_number_unsigned())return false;
        const auto count=[&](const char* key){return report.at(key).get<std::uint64_t>();};
        const auto generated=count("generatedBytes"),copied=count("mappedCopiedBytes"),anchored=count("mappedAnchoredBytes");
        return source_bytes>0&&source_bytes<=native_cpp2_source_limit&&count("sourceBytes")==source_bytes&&
            object_bytes>0&&count("objectBytes")==object_bytes&&generated>0&&count("tokens")>0&&
            count("tokens")<=32768&&count("functions")>0&&count("functions")<=256&&
            count("functions")<=count("tokens")&&count("parameters")<=count("tokens")&&
            count("statements")<=count("tokens")&&count("exactMappedTokens")<=count("tokens")&&
            count("mapSegments")>0&&count("mapSegments")<=generated&&
            copied<=generated&&anchored<=generated-copied&&count("unmappedBytes")==generated-copied-anchored;
    }catch(const Json::exception&){return false;}
}
// The current grammar has no preprocessing/include edges. Require the
// producer's complete cacheable original-source identity rather than a
// fabricated generated-file dependency or an unbound ordinary object.
inline bool native_cpp2_dependency_matches(const Json& facts,const Path& source,std::uintmax_t extent) {
    try {
        const auto& inputs=facts.at("inputs");
        return facts.at("complete")==true && facts.at("cacheable")==true &&
            facts.at("volatileTime")==false && facts.at("resourceEmbed")==false &&
            inputs.is_array()&&inputs.size()==1&&inputs.front().at("path")==u8(source)&&
            inputs.front().at("bytes")==extent&&facts.at("inputBytes")==extent&&
            facts.at("inputIdentities")==1&&facts.at("includeProbes").is_array()&&
            facts.at("includeProbes").empty()&&facts.at("probeAttempts")==0;
    }catch(const Json::exception&){return false;}
}
inline std::optional<Json> native_cpp2_report(std::string_view bytes,const Path& cwd,const Path& source,
        const Path& raw_object,int edition,bool strict,std::uintmax_t source_bytes,std::uintmax_t object_bytes) {
    if(bytes.empty()||bytes.size()>native_cpp2_report_limit)return {};
    auto report=native_production_json(bytes);
    if(!report||!native_cpp2_fact_matches(*report,cwd,source,raw_object,edition,strict,source_bytes,object_bytes))return {};
    return report;
}
} // namespace cx
