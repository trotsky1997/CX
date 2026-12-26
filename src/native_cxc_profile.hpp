// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_jsonl_lines.hpp"

namespace cx {
// Native-only CXC is an actual independently built SDK, not a GNU driver
// with a speculative backend switch. This stage supports only the known
// native Linux x64 identity, without a GCC vendor/cc1plus claim.
struct NativeCxcIdentity { string version, triple; };
inline std::optional<NativeCxcIdentity> native_cxc_identity(const Json& info,
                                                            std::string_view host_id) {
    try {
        if(host_id!="linux-x64" || !info.is_object() ||
           info.value("schema","")!="cxc.driver.v1" || info.value("backend","")!="native" ||
           info.value("available",false)!=true || info.value("inProcess",false)!=true ||
           !info.contains("gnuDriver") || !info["gnuDriver"].is_null() ||
           info.at("backendSelection").value("selected","")!="native") return {};
        const auto& target=info.at("targetSelection");
        if(target.value("selected","")!="linux" || target.value("status","")!="known" ||
           target.value("pointerBytes",0)!=8 || target.value("longBytes",0)!=8) return {};
        auto version=info.at("version").get<string>();
        if(version.empty())return {};
        return NativeCxcIdentity{std::move(version),"x86_64-linux"};
    } catch(const Json::exception&) {return {};}
}
inline bool native_cxc_sdk(const Compiler& cc) {
    return cc.family=="cxc" && cc.compile_device_backend=="native" &&
           cc.engine_version.empty();
}

inline bool native_strict_request(const Options& opt) {
    return opt.compiler == "native-strict";
}
inline bool native_runtime_strict_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
            info.value("frontend",string{})=="CXCfronted" &&
            info.value("safetyFrontend",string{})=="cxc.native.safety.v1" &&
            info.value("safetyScope",string{})=="native-runtime-scope-v1" &&
            info.value("strictRuleScope",string{})=="native-language-rules-v1" &&
            info.contains("fullStrict") && info.at("fullStrict")==false;
    } catch(const Json::exception&) {return false;}
}
// Match the *effective* canonical C++ edition passed to the actual native
// compile. The project's selected edition is the generated -std argument;
// conflicting or opaque alternative edition switches cannot silently
// replace it with something that happens to produce a report.
inline bool native_supported_edition(int edition) {
    switch(edition){case 11:case 14:case 17:case 20:case 23:case 26:case 29:return true;default:return false;}
}
inline std::optional<int> native_edition_argument(const Strings& args) {
    std::optional<int> edition;
    for(const auto& arg:args){
        if(arg=="-std" || arg=="--std" || arg.starts_with("--std="))return {};
        if(!arg.starts_with("-std="))continue;
        if(edition)return {};
        std::string_view mode(arg);mode.remove_prefix(5);
        if(mode.starts_with("c++"))mode.remove_prefix(3);
        else if(mode.starts_with("gnu++"))mode.remove_prefix(5);
        else return {};
        if(mode.size()!=2 || mode[0]<'0' || mode[0]>'9' || mode[1]<'0' || mode[1]>'9')return {};
        const int selected=(mode[0]-'0')*10+(mode[1]-'0');
        if(!native_supported_edition(selected))return {};
        edition=selected;
    }
    return edition;
}
// The unique S14 compiler scope has two record kinds surrounding zero or
// more actual diagnostics. Verify the envelope before exposing either
// accepted or rejected reports; never synthesize borrow/type facts from
// compiler stderr, object bytes, or absent records.
inline std::optional<Json> native_runtime_strict_evidence(std::string_view bytes,int expected_edition) {
    if(!native_supported_edition(expected_edition))return {};
    detail::NativeJsonlLines lines(bytes);
    if(!lines.valid())return {};
    std::string_view line; Json events=Json::array();
    for(;;) {
        const auto step=lines.next(line);
        if(step==detail::NativeJsonlLines::Step::done)break;
        if(step!=detail::NativeJsonlLines::Step::row)return {};
        auto entry=Json::parse(line,nullptr,false);
        if(!entry.is_object())return {};
        events.push_back(std::move(entry));
    }
    if(events.size()<2)return {};
    try {
        const auto& p=events.front();const auto& s=events.back();
        if(p.at("kind")!="policy" || p.at("schema")!="cxc.native.safety.v1" ||
           p.at("mode")!=1 || !p.at("mode").is_number_integer() ||
           p.at("backend")!="native" || p.at("frontend")!="CXCfronted" ||
           p.at("scope")!="native-runtime-scope-v1" || p.at("rulesScope")!="native-language-rules-v1" ||
           p.at("coreUnionScope")!="native-core-active-union-v1" ||
           p.at("coreArrayScope")!="native-core-fixed-array-v1" ||
           p.at("coreByteScope")!="native-core-byte-array-v1" ||
           p.at("fullStrict")!=false ||
           !p.at("cxxEdition").is_number_unsigned() || p.at("cxxEdition")!=expected_edition ||
           s.at("kind")!="summary" || !s.at("accepted").is_boolean())return {};
        for(auto name:{"errors","unsafe","functions","initializedFunctions","initializationPartitions",
                       "referenceBindings","closedAliasReads","typeIdentityChecks","lookupIdentityChecks",
                       "conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses",
                       "constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks",
                       "constantValueChecks","constantCallChecks","editionFeatureChecks","sourceFunctionsChecked","constantOnlyFunctions",
                       "loopProofChecks","controlTransferChecks","cfgNodes","cfgEdges","cfgWorkSteps",
                       "cfgEdgeWorkSteps","cfgRounds","cfgBlocks","cfgInstructions","cfgScheduleNodeSteps","cfgScheduleEdgeSteps",
                       "objectLayoutChecks","objectLifetimeChecks","memberAccessChecks","objectCallChecks",
                       "objectMemoryRegions","objectFieldReads","objectFieldWrites",
                       "unionLayoutChecks","unionLifetimeChecks","unionReadChecks","unionWriteChecks","unionMergeChecks","unionPhysicalRegions",
                       "arrayAliasChecks","arrayLayoutChecks","arrayLifetimeChecks","arrayBoundsChecks","arrayReadChecks","arrayWriteChecks","arrayPhysicalRegions",
                       "byteReadChecks","byteWriteChecks","bytePhysicalRegions","sdkInertTypeAliasChecks","sdkHeaderInputs",
                       "machineFunctions","machineInstructions","machineCodeBytes","machineBranchChecks",
                       "machineRelocationChecks","machineSectionChecks","machineSymbolChecks","machineMirInstructions",
                       "machinePrunedFunctions","objectBytes",
                       "abiFunctions","abiCalls","abiParameterChecks","abiReturnChecks","abiRegisterArguments",
                       "abiStackArguments","abiStackArgumentBytes","abiSymbolChecks","abiMangledSymbols","abiCLinkageSymbols",
                       "runtimeFunctionChecks","runtimeCallChecks","noexceptFunctionChecks","noexceptExpressionChecks",
                       "integerRuleFunctions","integerRuleChecks","integerRuleProved","integerRuleWorkSteps","integerRuleStateCells",
                       "sharedLoanChecks","exclusiveLoanChecks","lexicalLoanEnds","mutableAliasWrites"})
            if(!s.at(name).is_number_unsigned())return {};
        if(!s.at("validatedLowIR").is_boolean() || !s.at("validatedMachine").is_boolean() ||
           !s.at("validatedObject").is_boolean() || !s.at("validatedABI").is_boolean() || s.at("unsafe")!=0 || s.at("errors")!=events.size()-2)return {};
        Json diagnostics=Json::array();
        for(std::size_t i=1;i+1<events.size();++i) {
            const auto& d=events.at(i);
            if(d.at("kind")!="diagnostic" || !d.at("code").is_string() ||
               d.at("code").get_ref<const string&>().empty() ||
               !d.at("file").is_string() || d.at("file").get_ref<const string&>().empty() ||
               !d.at("line").is_number_unsigned() || !d.at("column").is_number_unsigned() ||
               !d.at("message").is_string() || !d.at("unsupported").is_boolean())return {};
            diagnostics.push_back(d);
        }
        const bool accepted=s.at("accepted").get<bool>();
        if(accepted) {
            const auto count=[&](const char* key){return s.at(key).get<std::uint64_t>();};
            // All relations are reported actual bounded producer counts;
            // subtraction/division avoid overflow and don't infer an ABI.
            const auto functions=count("abiFunctions"), machine=count("machineFunctions");
            const auto params=count("abiParameterChecks"), registers=count("abiRegisterArguments");
            const auto stack=count("abiStackArguments"), stackBytes=count("abiStackArgumentBytes");
            const auto symbols=count("abiSymbolChecks"), mangled=count("abiMangledSymbols");
            if(!s.at("validatedABI").get<bool>() ||
               functions<machine || functions-machine!=count("machinePrunedFunctions") ||
               symbols!=machine || params<registers || params-registers!=stack ||
               stackBytes%8!=0 || stackBytes/8!=stack ||
               mangled>symbols || count("abiCLinkageSymbols")>symbols-mangled ||
               count("abiReturnChecks")<functions)return {};
            if(count("integerRuleChecks")!=count("integerRuleProved") ||
               count("integerRuleFunctions")>count("functions") ||
               // The actual solver skips functions without integer rule
               // candidates. An entirely zero receipt is valid; any
               // partial nonzero receipt needs real eligible functions.
               (count("integerRuleFunctions")==0 &&
                (count("integerRuleChecks")!=0 || count("integerRuleProved")!=0 ||
                 count("integerRuleWorkSteps")!=0 || count("integerRuleStateCells")!=0)) ||
               (count("integerRuleFunctions")>0 && count("integerRuleWorkSteps")==0) ||
               (count("mutableAliasWrites")>0 && count("exclusiveLoanChecks")==0))return {};
            // The actual LowIR object region total also includes the
            // independently proved union and fixed-array regions. Byte
            // regions are a subset of arrays, not a fourth additive group.
            const auto regions=count("objectMemoryRegions"), unions=count("unionPhysicalRegions");
            const auto arrays=count("arrayPhysicalRegions"), octets=count("bytePhysicalRegions");
            const auto bounds=count("arrayBoundsChecks"), reads=count("arrayReadChecks"), writes=count("arrayWriteChecks");
            if(unions>regions || arrays>regions-unions || octets>arrays ||
               reads>bounds || writes!=bounds-reads || unions>count("unionLifetimeChecks") ||
               (unions!=0 && count("unionLayoutChecks")==0) ||
               (arrays!=0 && (count("arrayLayoutChecks")==0 || count("arrayLifetimeChecks")==0)) ||
               (regions-unions-arrays!=0 && (count("objectLayoutChecks")==0 || count("objectLifetimeChecks")==0)) ||
               count("byteReadChecks")>count("arrayReadChecks") ||
               count("byteWriteChecks")>count("arrayWriteChecks"))return {};
            if(!diagnostics.empty() || s.at("functions")==0 ||
               s.at("functions")!=s.at("initializedFunctions") ||
               !s.at("validatedLowIR").get<bool>() || !s.at("validatedMachine").get<bool>() ||
               !s.at("validatedObject").get<bool>() || s.at("machineFunctions")==0 ||
               s.at("machineFunctions")>s.at("functions") || s.at("machineInstructions")<s.at("machineFunctions") ||
               s.at("machineCodeBytes")<s.at("machineInstructions") || s.at("machineMirInstructions")==0 ||
               s.at("objectBytes")<s.at("machineCodeBytes") || s.at("machineSectionChecks")==0 ||
               s.at("machineSymbolChecks")<s.at("machineFunctions") || s.at("cfgNodes")<s.at("functions") || s.at("cfgWorkSteps")<s.at("cfgNodes") || s.at("cfgScheduleNodeSteps")==0 ||
               s.at("sourceFunctionsChecked").get<std::uint64_t>()<s.at("functions").get<std::uint64_t>() ||
               s.at("sourceFunctionsChecked").get<std::uint64_t>()-s.at("functions").get<std::uint64_t>()!=s.at("constantOnlyFunctions") ||
               (s.at("closedAliasReads")!=0 && s.at("referenceBindings")==0))return {};
        } else if(diagnostics.empty())return {};
        return Json{{"policy",p},{"summary",s},{"diagnostics",std::move(diagnostics)}};
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_runtime_strict_report(std::string_view bytes,int expected_edition) {
    auto evidence=native_runtime_strict_evidence(bytes,expected_edition);
    if(!evidence || !evidence->at("summary").at("accepted").get<bool>())return {};
    return Json{{"policy",evidence->at("policy")},{"summary",evidence->at("summary")}};
}
inline Path native_runtime_strict_sidecar(Path object) {
    object += ".native-safety.jsonl";
    return object;
}
}
