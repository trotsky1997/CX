// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstddef>
#include <initializer_list>

namespace cx {
// Mechanical common validation of already-produced native Strict summary
// counts. Callers bind actual producer and physical object separately.
// No authority is conferred by this helper or by imported report data.
template<class ReadCount,class ReadFlag>
bool native_strict_summary_contract(ReadCount read_count,ReadFlag read_flag,bool accepted,std::size_t diagnostics) {
    std::uint64_t value=0;bool bit=false;
    for(const auto* name:{"errors","unsafe","functions","initializedFunctions","initializationPartitions",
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
        if(!read_count(name,value))return false;
    for(const auto* name:{"validatedLowIR","validatedMachine","validatedObject","validatedABI"})
        if(!read_flag(name,bit))return false;
    if(!read_count("unsafe",value)||value!=0||!read_count("errors",value)||value!=diagnostics)return false;
    const auto count=[&](const char* key){std::uint64_t n=0;(void)read_count(key,n);return n;};
    const auto flag=[&](const char* key){bool n=false;(void)read_flag(key,n);return n;};
    if(accepted) {
            // All relations are reported actual bounded producer counts;
            // subtraction/division avoid overflow and don't infer an ABI.
            const auto functions=count("abiFunctions"), machine=count("machineFunctions");
            const auto params=count("abiParameterChecks"), registers=count("abiRegisterArguments");
            const auto stack=count("abiStackArguments"), stackBytes=count("abiStackArgumentBytes");
            const auto symbols=count("abiSymbolChecks"), mangled=count("abiMangledSymbols");
            if(!flag("validatedABI") ||
               functions<machine || functions-machine!=count("machinePrunedFunctions") ||
               symbols!=machine || params<registers || params-registers!=stack ||
               stackBytes%8!=0 || stackBytes/8!=stack ||
               mangled>symbols || count("abiCLinkageSymbols")>symbols-mangled ||
               count("abiReturnChecks")<functions)return false;
            if(count("integerRuleChecks")!=count("integerRuleProved") ||
               count("integerRuleFunctions")>count("functions") ||
               // The actual solver skips functions without integer rule
               // candidates. An entirely zero receipt is valid; any
               // partial nonzero receipt needs real eligible functions.
               (count("integerRuleFunctions")==0 &&
                (count("integerRuleChecks")!=0 || count("integerRuleProved")!=0 ||
                 count("integerRuleWorkSteps")!=0 || count("integerRuleStateCells")!=0)) ||
               (count("integerRuleFunctions")>0 && count("integerRuleWorkSteps")==0) ||
               (count("mutableAliasWrites")>0 && count("exclusiveLoanChecks")==0))return false;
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
               count("byteWriteChecks")>count("arrayWriteChecks"))return false;
            if(diagnostics!=0 || count("functions")==0 ||
               count("functions")!=count("initializedFunctions") ||
               !flag("validatedLowIR") || !flag("validatedMachine") ||
               !flag("validatedObject") || count("machineFunctions")==0 ||
               count("machineFunctions")>count("functions") || count("machineInstructions")<count("machineFunctions") ||
               count("machineCodeBytes")<count("machineInstructions") || count("machineMirInstructions")==0 ||
               count("objectBytes")<count("machineCodeBytes") || count("machineSectionChecks")==0 ||
               count("machineSymbolChecks")<count("machineFunctions") || count("cfgNodes")<count("functions") || count("cfgWorkSteps")<count("cfgNodes") || count("cfgScheduleNodeSteps")==0 ||
               count("sourceFunctionsChecked")<count("functions") ||
               count("sourceFunctionsChecked")-count("functions")!=count("constantOnlyFunctions") ||
               (count("closedAliasReads")!=0 && count("referenceBindings")==0))return false;
    } else if(diagnostics==0)return false;
    return true;
}
}
