// SPDX-License-Identifier: Apache-2.0
#include "formal_evidence.hpp"
#include "formal_historical_receipt.hpp"
#include "native_ownership_summary_contract.hpp"
#include "native_jsonl_lines.hpp"
#include "native_strict_summary_contract.hpp"
#include "native_runtime_component_contract.hpp"
#include "native_runtime_components.hpp"

namespace cx::formal {
namespace {
using formal_json::Document;using formal_json::Node;using formal_json::Kind;using formal_json::missing;
Node field(const Document& d,Node n,const char* k){return d.field(n,View(k));}
Node field(const Document& d,Node n,const Text& k){return d.field(n,view(k));}
bool kind(const Document& d,Node n,Kind k){return n!=missing&&d.kind(n)==k;}
bool text(const Document& d,Node n,const char* expected){Text s;return d.string(n,s)&&s==expected;}
bool text(const Document& d,Node n,const Text& expected){Text s;return d.string(n,s)&&s==expected;}
bool eq(const Document& d,Node n,const char* key,const char* expected){return text(d,field(d,n,key),expected);}
bool eq(const Document& d,Node n,const char* key,const Text& expected){return text(d,field(d,n,key),expected);}
bool truth(const Document& d,Node n,const char* key,bool expected){bool b=false;return d.boolean(field(d,n,key),b)&&b==expected;}
bool get(const Document& d,Node n,const char* key,std::uint64_t& v){return d.unsigned_integer(field(d,n,key),v);}
bool count(const Document& d,Node n,const char* key,std::uint64_t expected){std::uint64_t v=0;return get(d,n,key,v)&&v==expected;}
bool bounded(const Document& d,Node n,const char* key,std::uint64_t low,std::uint64_t high){std::uint64_t v=0;return get(d,n,key,v)&&v>=low&&v<=high;}
bool same_count(const Document& d,Node a,const Text& ak,Node b,const char* bk){
    std::uint64_t x=0,y=0;return d.unsigned_integer(field(d,a,ak),x)&&get(d,b,bk,y)&&x==y;
}
bool exact_strings(const Document& d,Node n,const Texts& values) {
    if(!kind(d,n,Kind::array)||d.size(n)!=values.size())return false;
    for(std::size_t i=0;i<values.size();++i)if(!text(d,d.child(n,i),values[i]))return false;
    return true;
}
bool nonempty(const Document& d,Node n,Text& s){return d.string(n,s)&&!s.empty();}
bool null(const Document& d,Node n){return kind(d,n,Kind::null_value);}
bool bool_or_null(const Document& d,Node n){return kind(d,n,Kind::boolean)||null(d,n);}
bool point(const Document& d,Node n) {
    Text f;std::uint64_t line=0,col=0;
    return kind(d,n,Kind::object)&&nonempty(d,field(d,n,"file"),f)&&get(d,n,"line",line)&&line&&
        get(d,n,"column",col)&&col&&eq(d,n,"columnUnit","byte")&&bool_or_null(d,field(d,n,"system"));
}
bool same_point(const Document& d,Node a,Node b) {
    Text file;std::uint64_t line=0,col=0;
    if(!d.string(field(d,a,"file"),file)||!get(d,a,"line",line)||!get(d,a,"column",col)||
       !eq(d,b,"file",file)||!count(d,b,"line",line)||!count(d,b,"column",col)||!eq(d,b,"columnUnit","byte"))return false;
    const auto x=field(d,a,"system"),y=field(d,b,"system");
    if(null(d,x))return null(d,y);
    bool v=false,w=false;return d.boolean(x,v)&&d.boolean(y,w)&&v==w;
}
void diagnostic_line(Diagnostics& result,const Text& stage,const Text& code,const Text& message) {
    Text line=code.empty()?stage:code;line+=' ';line+=message;result.lines.push_back(std::move(line));
}
}
bool version_report(View raw,Text& version) {
    Document d;if(!d.parse(raw))return false;const auto r=d.root();
    if(!kind(d,r,Kind::object)||!eq(d,r,"schema","cxc.driver.v1")||!eq(d,r,"backend","native")||
       !truth(d,r,"available",true)||!truth(d,r,"inProcess",true)||!null(d,field(d,r,"gnuDriver"))||
       !eq(d,field(d,r,"backendSelection"),"selected","native")||!eq(d,r,"frontend","CXCfronted")||
       !eq(d,r,"safetyFrontend","cxc.native.safety.v1")||!eq(d,r,"safetyScope","native-runtime-scope-v1")||
       !eq(d,r,"strictRuleScope","native-language-rules-v1")||!truth(d,r,"fullStrict",false)||
       !eq(d,r,"typedFactsScope","native-typed-facts-v1")||!eq(d,r,"diagnosticFactsScope","native-production-diagnostics-v1")||
       !eq(d,r,"sdkDiscoverySchema","cxc.native-sdk-discovery.v1")||!eq(d,r,"sdkAssemblyScope","native-sdk-components-v1")||
       !eq(d,r,"corePackagingScope","native-core-package-v1"))return false;
    const auto target=field(d,r,"targetSelection");
    return eq(d,target,"selected","linux")&&eq(d,target,"status","known")&&count(d,target,"pointerBytes",8)&&
        count(d,target,"longBytes",8)&&nonempty(d,field(d,r,"version"),version);
}
bool sdk_report(View raw,const Text& prefix,const Text& driver,const Text& version,std::uint64_t driver_extent) {
    Document d;if(!d.parse(raw))return false;const auto r=d.root();
    const Text sysroot=prefix+"/sysroot";
    if(!kind(d,r,Kind::object)||!eq(d,r,"schema","cxc.native-sdk-discovery.v1")||!eq(d,r,"scope","native-sdk-layout-v1")||
       !truth(d,r,"accepted",true)||!eq(d,r,"backend","native")||!eq(d,r,"frontend","CXCfronted")||
       !eq(d,r,"assemblyScope","native-sdk-components-v1")||!eq(d,r,"profile","native-freestanding-runtime")||
       !eq(d,r,"version",version)||!eq(d,r,"host","linux")||!eq(d,r,"target","linux-x64")||
       !eq(d,r,"triple","x86_64-pc-linux-gnu")||!eq(d,r,"abi","x86-64-sysv-itanium")||!eq(d,r,"objectFormat","elf64")||
       !count(d,r,"pointerBytes",8)||!count(d,r,"longBytes",8)||!eq(d,r,"driverIdentity","same-file")||
       !eq(d,r,"root",prefix)||!eq(d,r,"driver",driver)||!eq(d,r,"manifest",prefix+"/share/cxc/sdk.json")||
       !eq(d,r,"sysroot",sysroot)||!exact_strings(d,field(d,r,"selectedComponents"),native_selected_runtime_components())||
       !exact_strings(d,field(d,r,"installedComponents"),native_selected_runtime_components()))return false;
    const auto components=field(d,r,"components"),work=field(d,r,"work"),cap=field(d,r,"capabilities");
    if(!kind(d,components,Kind::object)||d.size(components)!=7+sizeof(native_scoped_runtime_components)/sizeof(native_scoped_runtime_components[0]))return false;
    const auto available=[&](const char* name,const char* type,const Text& path) {
        const auto c=field(d,components,name);return truth(d,c,"available",true)&&eq(d,c,"kind",type)&&eq(d,c,"path",path);
    };
    if(!available("driver","file",driver)||!available("frontend","in-process",driver)||!available("linker","in-process",driver)||
       !available("runtime","in-process",driver)||!available("sysroot","directory",sysroot)||
       !available("headers","directory",sysroot+"/usr/include")||!available("libraries","archive",sysroot+"/usr/lib/libcxrt-minimal.a"))return false;
    for(const auto& row:native_scoped_runtime_components) {
        const auto c=field(d,components,row.name);const Text base=sysroot+"/usr/lib/cxc/"+row.name;
        const Text k=row.work;
        if(!truth(d,c,"available",true)||!eq(d,c,"kind",row.kind)||(row.scope&&!eq(d,c,"scope",row.scope))||
           !eq(d,c,Text(row.kind)=="directory"?"path":"includePath",base+"/include")||
           !bounded(d,c,"headerFiles",1,256)||!bounded(d,c,"headerExtentBytes",1,16ull<<20)||
           !same_count(d,work,k+"HeaderFiles",c,"headerFiles"))return false;
        std::uint64_t zero=1;if(!d.unsigned_integer(field(d,work,k+"HeaderBytes"),zero)||zero!=0)return false;
        if(row.archive&&(!eq(d,c,"archive",base+"/"+row.archive)||!bounded(d,c,"archiveBytes",1,16ull<<20)||
           !count(d,c,"archiveMembers",row.members)||!same_count(d,work,k+"ArchiveBytes",c,"archiveBytes")||
           !same_count(d,work,k+"ArchiveMembers",c,"archiveMembers")))return false;
    }
    if(!truth(d,cap,"nativeCompile",true)||!truth(d,cap,"staticTls",true)||
       !eq(d,cap,"sdkAssemblyScope","native-sdk-components-v1")||!eq(d,cap,"corePackagingScope","native-core-package-v1")||
       !eq(d,cap,"strictScope","native-runtime-scope-v1")||!eq(d,cap,"strictRuleScope","native-language-rules-v1")||
       !eq(d,cap,"linkProofScope","native-link-scope-v1")||!eq(d,cap,"runtimeModel","course-initial-thread")||
       !eq(d,cap,"moduleProviderScope","native-module-provider-v1")||!eq(d,cap,"moduleImporterScope","native-module-importer-v1")||
       !eq(d,cap,"moduleBatchScope","native-module-batch-v1")||!eq(d,cap,"tuDependencyScope","native-tu-dependencies-v1")||
       !eq(d,cap,"typedFactsScope","native-typed-facts-v1")||!eq(d,cap,"diagnosticFactsScope","native-production-diagnostics-v1")||
       !eq(d,cap,"ownershipSummaryScope","native-interprocedural-ownership-v1")||
       !eq(d,cap,"nativeRuntimeObligationScope",native_runtime_obligation_scope))return false;
    for(const auto* key:{"manifestBytes","pathProbes","driverBytes","headerFiles","archiveBytes","archiveMembers"})
        if(!bounded(d,work,key,1,~std::uint64_t{0}))return false;
    // CXC discovery reads/checks exactly its ELF64 header and reports
    // that actual read-work count, not the physical executable extent.
    // The selected compiler is separately pinned and stat-checked.
    if(driver_extent<64||!count(d,work,"driverBytes",64)||!count(d,work,"headerFiles",10)||!count(d,work,"archiveMembers",2))return false;
    for(const auto* key:{"moduleBmiBytes","moduleObjectBytes","moduleRecords","coreHeaderFiles","coreHeaderBytes",
        "coreModuleBmiBytes","coreModuleObjectBytes","coreModuleRecords","systemHeaderFiles","systemHeaderBytes",
        "systemArchiveBytes","systemArchiveMembers","networkHeaderFiles","networkHeaderBytes","networkArchiveBytes","networkArchiveMembers"})
        if(!count(d,work,key,0))return false;
    return true;
}
bool observation_report(View raw,const Texts& sources,Observation& result) {
    Document d;if(!d.parse(raw))return false;const auto r=d.root();
    Observation staged;
    if(!eq(d,r,"schema","cxc.lowir-program-facts.v1")||!eq(d,r,"stage","preopt-program-facts")||
       !eq(d,r,"factsSchema","cxc.lowir-facts.v1")||!truth(d,r,"ok",true)||
       !d.boolean(field(d,r,"complete"),staged.complete)||!truth(d,r,"optimizationChanged",false)||
       !eq(d,r,"loweringDevice","cpu")||!eq(d,r,"requested","cpu")||!eq(d,r,"target","linux")||
       !exact_strings(d,field(d,r,"sources"),sources))return false;
    const auto p=field(d,r,"formalProof"),os=field(d,p,"obligations");
    Text graph_reason;
    // Fresh v2 observes the real producer registry, not a legacy or
    // imported report. Shared validation is only the exact envelope.
    if(field(d,p,"ruleGraph")==formal_json::missing||
       !validate_formal_proof(d,p,graph_reason,nullptr,true))return false;
    Text state;if(!d.string(field(d,p,"status"),state))return false;
    const bool refused=state=="refused";
    for(std::size_t i=0;i<d.size(os);++i){
        const auto row=d.child(os,i);Text id,v,why;
        if(!d.string(field(d,row,"id"),id)||!d.string(field(d,row,"state"),v))return false;
        if(!null(d,field(d,row,"reason"))&&!d.string(field(d,row,"reason"),why))return false;
        Text line=id;line+=' ';line+=v;if(!why.empty()){line+=' ';line+=why;}
        staged.lines.push_back(std::move(line));
    }
    staged.refused=refused;staged.proof=copy(d.raw(p));result=std::move(staged);return true;
}
bool ownership_report(View raw,const Texts& sources,int edition,const Text& object,std::uint64_t bytes,View safety){
    if(raw.empty()||raw.size()>1024*1024||safety.empty()||safety.size()>1024*1024)return false;
    Document d,s;if(!d.parse(raw)||!s.parse(safety))return false;
    struct Reader {
        using Node=formal_json::Node;
        const Document& d;
        bool object(Node n)const{return d.kind(n)==Kind::object;}
        bool array(Node n)const{return d.kind(n)==Kind::array;}
        std::size_t size(Node n)const{return d.size(n);}
        Node field(Node n,const char* k)const{return d.field(n,View(k));}
        Node child(Node n,std::size_t i)const{return d.child(n,i);}
        bool text_is(Node n,View expected)const{return d.text_is(n,expected);}
        bool nonempty(Node n)const{Text value;return d.string(n,value)&&!value.empty();}
        bool unsigned_integer(Node n,std::uint64_t& value)const{return d.unsigned_integer(n,value);}
        bool boolean(Node n,bool& value)const{return d.boolean(n,value);}
    };
    const Reader report{d},safe{s};
    return cx::detail::native_ownership_summary_contract(report,d.root(),safe,s.root(),sources,edition,view(object),bytes);
}

bool validate_safety_summary(const Document& d,Node n,bool accepted,std::size_t diagnostics,
                             std::size_t discharged,bool expected_allowed,bool& expected){
    expected=false;
    const auto marker=field(d,n,"groupedExpectedFinalAdmission");
    const auto scope=field(d,n,"groupedExpectedFinalAdmissionScope");
    const auto sources=field(d,n,"groupedExpectedDischargedSourceRows"),pending=field(d,n,"groupedExpectedDischargedPendingRows");
    const auto stages=field(d,n,"groupedExpectedDischargedStageClasses");
    if(marker==missing){
        if(scope!=missing||sources!=missing||pending!=missing||stages!=missing||discharged)return false;
    }else{
        bool selected=false;
        if(!d.boolean(marker,selected)||!kind(d,stages,Kind::array))return false;
        if(selected){
            if(!expected_allowed||!accepted||diagnostics||discharged!=7||
               !text(d,scope,grouped_expected_scope)||!count(d,n,"groupedExpectedDischargedSourceRows",7)||
               !count(d,n,"groupedExpectedDischargedPendingRows",10)||
               !exact_strings(d,stages,Texts{"preopt","machine","physical"}))return false;
            // No scalar summary was produced for this separate typed scope.
            for(const auto* key:{"unsafe","errors","functions","initializedFunctions","initializationPartitions",
                "machineFunctions","machineInstructions","machineCodeBytes","machineMirInstructions","machinePrunedFunctions",
                "abiFunctions","abiCalls","abiParameterChecks","abiReturnChecks","abiRegisterArguments","abiStackArguments",
                "abiStackArgumentBytes","abiSymbolChecks","abiMangledSymbols","abiCLinkageSymbols"})
                if(!count(d,n,key,0))return false;
            for(const auto* key:{"validatedLowIR","validatedMachine","validatedObject","validatedABI",
                "groupedExpectedProviderSourceDemandObserved","groupedExpectedCallerSourceDemandObserved",
                "groupedExpectedCandidateAttempted","groupedExpectedCandidateProviderCaptured","groupedExpectedCandidateCallerCaptured",
                "groupedExpectedCandidateBridgeObserved","groupedExpectedCandidatePreoptObserved",
                "groupedExpectedCandidateMachineAttempted","groupedExpectedCandidateMachineCompleted",
                "groupedExpectedCandidatePhysicalAttempted","groupedExpectedCandidatePhysicalObserved","groupedExpectedCandidatePhysicalExactImageRetained"})
                if(!truth(d,n,key,true))return false;
            if(!eq(d,n,"groupedExpectedProviderSourceStatus","verified-pending")||
               !eq(d,n,"groupedExpectedCallerSourceStatus","verified-pending"))return false;
            for(const auto* key:{"groupedExpectedProviderSourceFailure","groupedExpectedCallerSourceFailure",
                "groupedExpectedCandidateFailure","groupedExpectedCandidateMachineFailure","groupedExpectedCandidatePhysicalFailure"})
                if(!null(d,field(d,n,key)))return false;
            if(!count(d,n,"groupedExpectedProviderSourcePendingRows",4)||!count(d,n,"groupedExpectedCallerSourcePendingRows",3)||
               !count(d,n,"groupedExpectedDiagnosticCollectionLoweredUnits",2)||!bounded(d,n,"objectBytes",64,~std::uint64_t{0}))return false;
            expected=true;return true;
        }
        if(!null(d,scope)||!count(d,n,"groupedExpectedDischargedSourceRows",0)||
           !count(d,n,"groupedExpectedDischargedPendingRows",0)||d.size(stages)||discharged)return false;
    }
    const auto counts=[&](const char* key,std::uint64_t& v){return get(d,n,key,v);};
    const auto flags=[&](const char* key,bool& b){return d.boolean(field(d,n,key),b);};
    return native_strict_summary_contract(counts,flags,accepted,diagnostics);
}
namespace {
bool object_shape(const Document& d,Node n,std::size_t size){return kind(d,n,Kind::object)&&d.size(n)==size;}
bool array_shape(const Document& d,Node n,std::size_t size){return kind(d,n,Kind::array)&&d.size(n)==size;}
bool id(const Document& d,Node n,const char* key,std::uint64_t& value){return get(d,n,key,value)&&value<0xffffffffull;}
bool physical_id(const Document& d,Node n,const char* key,std::uint64_t& value){return id(d,n,key,value)&&value!=0;}
bool discharged_row(const Document& d,Node n){
    Text f,msg;std::uint64_t line=0,col=0;
    return object_shape(d,n,7)&&eq(d,n,"kind","discharged")&&eq(d,n,"code","CXN0001")&&
        nonempty(d,field(d,n,"file"),f)&&nonempty(d,field(d,n,"message"),msg)&&
        get(d,n,"line",line)&&get(d,n,"column",col)&&truth(d,n,"unsupported",true);
}
struct ExpectedFunction {
    std::uint64_t symbol=0,signature=0,placed=0,decoded=0;
    Text name;
};
struct ExpectedOwner {std::uint64_t slot=0,provider=0;bool provider_edge=false,tag_edge=false;unsigned read_mask=0;};
bool expected_work(const Document& d,Node w,const Document& s,Node summary,std::uint64_t bytes){
    if(!object_shape(d,w,23)||!count(d,w,"translationUnits",2)||!count(d,w,"functions",5)||
       !count(d,w,"edges",8)||!count(d,w,"crossUnitEdges",4)||!count(d,w,"owners",4)||!count(d,w,"reads",6)||
       !count(d,w,"providerPendingMask",15)||!count(d,w,"callerPendingMask",7)||!count(d,w,"pendingRowsDischarged",7)||
       !count(d,w,"genericMachineFunctions",5)||!count(d,w,"abiFunctions",5)||!count(d,w,"abiCalls",8)||
       !count(d,w,"abiParameters",19)||!count(d,w,"abiReturns",22)||!count(d,w,"abiRegisterArguments",19)||
       !count(d,w,"abiStackArguments",0)||!count(d,w,"controlHypotheses",1024)||!count(d,w,"providerEchoes",3)||
       !count(d,w,"retainedFunctions",5)||!count(d,w,"prunedFunctions",0))return false;
    std::uint64_t instructions=0,code=0,mir=0;
    if(!get(d,w,"genericMachineInstructions",instructions)||instructions<5||
       !get(d,w,"genericMachineBytes",code)||code<instructions||code>bytes||
       !get(d,w,"mirInstructions",mir)||mir<5)return false;
    return count(s,summary,"objectBytes",bytes)&&count(s,summary,"groupedExpectedCandidatePhysicalElfBytes",bytes)&&
        count(s,summary,"groupedExpectedCandidatePhysicalGenericFunctions",5)&&
        count(s,summary,"groupedExpectedCandidatePhysicalGenericInstructions",instructions)&&
        count(s,summary,"groupedExpectedCandidatePhysicalGenericBytes",code)&&
        count(s,summary,"groupedExpectedCandidatePhysicalControlHypotheses",1024)&&
        count(s,summary,"groupedExpectedCandidatePhysicalProviderFunctions",3)&&
        count(s,summary,"groupedExpectedCandidatePhysicalProviderEchoes",3)&&
        count(s,summary,"groupedExpectedCandidatePhysicalPlacedItems",6)&&
        count(s,summary,"groupedExpectedCandidatePhysicalDecodedItems",6)&&
        count(s,summary,"groupedExpectedCandidatePhysicalEntryDefinitions",5)&&
        count(s,summary,"groupedExpectedCandidatePhysicalTargetDefinitions",5)&&
        count(s,summary,"groupedExpectedCandidatePhysicalTargetCalls",8)&&
        count(s,summary,"groupedExpectedCandidateMachineAbiFunctions",5)&&
        count(s,summary,"groupedExpectedCandidateMachineAbiCalls",8)&&
        count(s,summary,"groupedExpectedCandidateMachineAbiParameters",19)&&
        count(s,summary,"groupedExpectedCandidateMachineAbiReturns",22)&&
        count(s,summary,"groupedExpectedCandidateMachineRegisterArguments",19)&&
        count(s,summary,"groupedExpectedCandidateMachineStackArguments",0)&&
        count(s,summary,"groupedExpectedCandidateMachineProviderOwnEntries",3)&&
        count(s,summary,"groupedExpectedCandidateMachineMirInstructions",mir)&&
        count(s,summary,"groupedExpectedCandidateMachineRetained",5)&&
        count(s,summary,"groupedExpectedCandidateMachinePruned",0)&&
        count(s,summary,"groupedExpectedCandidateProviderDefinitions",3)&&
        count(s,summary,"groupedExpectedCandidateCallerDefinitions",2)&&
        count(s,summary,"groupedExpectedCandidateOwners",4)&&
        count(s,summary,"groupedExpectedCandidateReads",6)&&
        count(s,summary,"groupedExpectedCandidateCalls",8);
}
}
bool grouped_expected_ownership_report(View raw,const Texts& sources,int edition,const Text& object,std::uint64_t bytes,View safety){
    if(sources.size()!=2||edition!=23||bytes<64||raw.empty()||raw.size()>1024*1024||safety.empty()||safety.size()>1024*1024)return false;
    Document d,s;if(!d.parse(raw)||!s.parse(safety))return false;
    const auto r=d.root(),sr=s.root(),summary=field(s,sr,"summary"),discharged=field(s,sr,"discharged");
    if(!object_shape(d,r,18)||!eq(d,r,"schema",grouped_expected_ownership_schema)||
       !eq(d,r,"scope",grouped_expected_scope)||!truth(d,r,"accepted",true)||!eq(d,r,"target","linux-x64")||
       !count(d,r,"cxxEdition",23)||!eq(d,r,"exceptionProfile","no-language-eh")||
       !eq(d,r,"bodySafety","proved-closed-source")||!truth(d,r,"fullStrict",false)||!eq(d,r,"object",object)||
       !count(d,r,"objectBytes",bytes)||!exact_strings(d,field(d,r,"sources"),sources)||
       !object_shape(s,sr,4)||!array_shape(s,field(s,sr,"diagnostics"),0)||!array_shape(s,discharged,7)||
       !truth(s,summary,"groupedExpectedFinalAdmission",true)||!eq(s,summary,"groupedExpectedFinalAdmissionScope",grouped_expected_scope))return false;
    std::uint64_t discharge_counts[2]={0,0};
    for(std::size_t i=0;i<7;++i){
        const auto row=s.child(discharged,i);if(!discharged_row(s,row))return false;
        if(eq(s,row,"file",sources[0]))++discharge_counts[0];
        else if(eq(s,row,"file",sources[1]))++discharge_counts[1];
        else return false;
    }
    if(discharge_counts[0]!=4||discharge_counts[1]!=3)return false;
    const auto fs=field(d,r,"functions"),es=field(d,r,"edges"),os=field(d,r,"owners"),rs=field(d,r,"reads");
    if(!array_shape(d,fs,5)||!array_shape(d,es,8)||!array_shape(d,os,4)||!array_shape(d,rs,6))return false;
    ExpectedFunction functions[5];
    for(std::size_t i=0;i<5;++i){
        const auto row=d.child(fs,i);auto& f=functions[i];
        if(!object_shape(d,row,7)||!id(d,row,"symbolId",f.symbol)||!id(d,row,"signatureId",f.signature)||
           !physical_id(d,row,"placedSymbol",f.placed)||!physical_id(d,row,"decodedSymbol",f.decoded)||
           !count(d,row,"unitIndex",i<3?0:1)||!eq(d,row,"role",i<3?"provider":i==3?"caller":"tag")||
           !nonempty(d,field(d,row,"name"),f.name)||f.name.size()>4096)return false;
        for(char c:f.name)if(static_cast<unsigned char>(c)<32||static_cast<unsigned char>(c)==127)return false;
        for(std::size_t j=0;j<i;++j)if(f.symbol==functions[j].symbol||f.placed==functions[j].placed||
           f.decoded==functions[j].decoded||f.name==functions[j].name)return false;
    }
    if(!count(d,r,"callerSymbol",functions[3].symbol))return false;
    ExpectedOwner owners[4];
    for(std::size_t i=0;i<4;++i){
        const auto row=d.child(os,i);auto& o=owners[i];
        if(!object_shape(d,row,3)||!count(d,row,"ordinal",i)||!id(d,row,"slotId",o.slot)||!id(d,row,"provider",o.provider))return false;
        bool found=false;for(std::size_t j=0;j<3;++j)if(o.provider==functions[j].symbol)found=true;
        if(!found)return false;
        for(std::size_t j=0;j<i;++j)if(o.slot==owners[j].slot)return false;
    }
    if(owners[0].provider!=owners[1].provider||owners[0].provider==owners[2].provider||
       owners[0].provider==owners[3].provider||owners[2].provider==owners[3].provider)return false;
    std::uint64_t call_ids[8],read_ids[6];
    for(std::size_t i=0;i<8;++i){
        const auto row=d.child(es,i);std::uint64_t callee=0,slot=0,signature=0;
        if(!object_shape(d,row,6)||!count(d,row,"caller",functions[3].symbol)||!id(d,row,"callee",callee)||
           !id(d,row,"signatureId",signature)||!id(d,row,"callId",call_ids[i])||!id(d,row,"slotId",slot))return false;
        for(std::size_t j=0;j<i;++j)if(call_ids[i]==call_ids[j])return false;
        std::size_t oi=0,fi=0;
        while(oi<4&&owners[oi].slot!=slot)++oi;
        while(fi<5&&functions[fi].symbol!=callee)++fi;
        if(oi==4||fi==5||functions[fi].signature!=signature)return false;
        auto& o=owners[oi];
        if(eq(d,row,"role","provider")){
            if(fi>=3||callee!=o.provider||o.provider_edge)return false;o.provider_edge=true;
        }else if(eq(d,row,"role","tag")){
            if(fi!=4||o.tag_edge)return false;o.tag_edge=true;
        }else return false;
    }
    for(std::size_t i=0;i<6;++i){
        const auto row=d.child(rs,i);std::uint64_t slot=0,off=0,width=0,guard=0;
        if(!object_shape(d,row,8)||!count(d,row,"caller",functions[3].symbol)||!count(d,row,"tag",functions[4].symbol)||
           !id(d,row,"slotId",slot)||!id(d,row,"instructionId",read_ids[i])||!get(d,row,"offset",off)||
           !get(d,row,"width",width)||!get(d,row,"guardBit",guard))return false;
        for(std::size_t j=0;j<i;++j)if(read_ids[i]==read_ids[j])return false;
        for(std::size_t j=0;j<8;++j)if(read_ids[i]==call_ids[j])return false;
        std::size_t oi=0;while(oi<4&&owners[oi].slot!=slot)++oi;
        if(oi==4||!count(d,row,"callee",owners[oi].provider))return false;
        const unsigned bit=oi<2?(guard==1&&off==0&&width==8?1:0):
            guard==0?(off==0&&width==1?1:off==8&&width==8?2:0):0;
        if(!bit||(owners[oi].read_mask&bit))return false;
        owners[oi].read_mask|=bit;
    }
    for(std::size_t i=0;i<4;++i)if(!owners[i].provider_edge||!owners[i].tag_edge||owners[i].read_mask!=(i<2?1:3))return false;
    const auto layout=field(d,r,"layout");std::uint64_t symbol=0,placed=0,decoded=0;
    if(!object_shape(d,layout,6)||!id(d,layout,"symbolId",symbol)||!physical_id(d,layout,"placedSymbol",placed)||
       !physical_id(d,layout,"decodedSymbol",decoded)||!count(d,layout,"items",6)||!count(d,layout,"bytes",48)||
       !count(d,layout,"alignment",16))return false;
    for(const auto& f:functions)if(symbol==f.symbol||placed==f.placed||decoded==f.decoded)return false;
    return expected_work(d,field(d,r,"work"),s,summary,bytes);
}

bool safety_report(View raw,int edition,SafetyEvidence& result,bool expected_allowed) {
    detail::NativeJsonlLines lines(raw);if(!lines.valid())return false;
    View line;Text policy,summary,findings="[",discharged="[";SafetyEvidence staged;staged.diagnostics.raw="[";
    unsigned rows=0,diagnostics=0,discharged_count=0;bool has_summary=false,all_unsupported=true;
    for(;;) {
        const auto step=lines.next(line);if(step==detail::NativeJsonlLines::Step::done)break;
        if(step!=detail::NativeJsonlLines::Step::row||has_summary)return false;
        Document d;if(!d.parse(line))return false;const auto n=d.root();
        if(rows++==0) {
            if(!eq(d,n,"kind","policy")||!eq(d,n,"schema","cxc.native.safety.v1")||!count(d,n,"mode",1)||
               !eq(d,n,"backend","native")||!eq(d,n,"frontend","CXCfronted")||!eq(d,n,"scope","native-runtime-scope-v1")||
               !eq(d,n,"rulesScope","native-language-rules-v1")||!eq(d,n,"coreUnionScope","native-core-active-union-v1")||
               !eq(d,n,"coreArrayScope","native-core-fixed-array-v1")||!eq(d,n,"coreByteScope","native-core-byte-array-v1")||
               !truth(d,n,"fullStrict",false)||!count(d,n,"cxxEdition",edition))return false;
            policy=copy(d.raw(n));continue;
        }
        if(eq(d,n,"kind","summary")) {
            if(!d.boolean(field(d,n,"accepted"),staged.accepted))return false;
            if(!validate_safety_summary(d,n,staged.accepted,diagnostics,discharged_count,expected_allowed,staged.grouped_expected)||
               !get(d,n,"objectBytes",staged.object_bytes))return false;
            summary=copy(d.raw(n));has_summary=true;continue;
        }
        if(eq(d,n,"kind","discharged")){
            if(!expected_allowed||!discharged_row(d,n)||discharged_count==7)return false;
            ++discharged_count;raw_row(discharged,d.raw(n));continue;
        }
        Text code,file,message;std::uint64_t ln=0,col=0;bool unsupported=false;
        if(!eq(d,n,"kind","diagnostic")||!nonempty(d,field(d,n,"code"),code)||!nonempty(d,field(d,n,"file"),file)||
           !d.string(field(d,n,"message"),message)||!get(d,n,"line",ln)||!get(d,n,"column",col)||
           !d.boolean(field(d,n,"unsupported"),unsupported))return false;
        ++diagnostics;all_unsupported=all_unsupported&&unsupported;
        raw_row(findings,d.raw(n));
        Text row="{";
        text_field(row,"stage","strict");text_field(row,"code",view(code));text_field(row,"source",view(file));
        uint_field(row,"line",ln);uint_field(row,"column",col);text_field(row,"message",view(message));
        bool_field(row,"unsupported",unsupported);row.push_back('}');
        raw_row(staged.diagnostics.raw,view(row));diagnostic_line(staged.diagnostics,"strict",code,message);
    }
    if(policy.empty()||!has_summary)return false;
    findings.push_back(']');staged.diagnostics.raw.push_back(']');
    staged.raw="{";
    raw_field(staged.raw,"policy",view(policy));raw_field(staged.raw,"summary",view(summary));raw_field(staged.raw,"diagnostics",view(findings));
    if(staged.grouped_expected){discharged.push_back(']');raw_field(staged.raw,"discharged",view(discharged));}
    staged.raw.push_back('}');staged.unsupported=diagnostics!=0&&all_unsupported;
    result=std::move(staged);return true;
}
bool typed_report(View raw,const Text& source,int edition) {
    Document d;if(!d.parse(raw))return false;const auto r=d.root();
    if(!eq(d,r,"schema","cxc.native-typed-facts.v1")||!eq(d,r,"scope","native-typed-facts-v1")||
       !eq(d,r,"frontend","CXCfronted")||!truth(d,r,"accepted",true)||!eq(d,r,"target","linux-x64")||
       !eq(d,r,"columnUnit","byte")||!eq(d,r,"source",source)||!count(d,r,"cxxEdition",edition)||
       !eq(d,r,"safety","strict"))return false;
    const char* arrays[]={"dependencies","imports","types","entities","declarations","expressions"};
    for(const auto* name:arrays)if(!kind(d,field(d,r,name),Kind::array))return false;
    if(d.size(field(d,r,"imports"))!=0)return false;
    // Typed report is provenance, not a second proof engine. The actual
    // CXC Strict report + common summary + physical object/inputs are
    // the authority. Require complete actual typed row counts, no claim
    // of independently revalidating arbitrary entity graph relations.
    const auto w=field(d,r,"work"),l=field(d,r,"lowering");
    const char* metrics[]={"walkNodes","typeRequests","typeRows","entityRequests","entityRows","declarations",
        "expressions","conversions","directCalls","templateInstances","importedEntities","dependencies"};
    std::uint64_t v=0;
    for(const auto* name:metrics)if(!get(d,w,name,v))return false;
    for(const auto* name:{"functions","blocks","instructions","symbols"})if(!get(d,l,name,v))return false;
    if(!count(d,w,"typeRows",d.size(field(d,r,"types")))||!count(d,w,"entityRows",d.size(field(d,r,"entities")))||
       !count(d,w,"declarations",d.size(field(d,r,"declarations")))||!count(d,w,"expressions",d.size(field(d,r,"expressions")))||
       !count(d,w,"dependencies",d.size(field(d,r,"dependencies")))||!count(d,w,"importedEntities",0))return false;
    std::uint64_t requests=0,observed=0;
    if(!get(d,w,"typeRequests",requests)||!get(d,w,"typeRows",observed)||requests<observed||
       !get(d,w,"entityRequests",requests)||!get(d,w,"entityRows",observed)||requests<observed||
       !get(d,w,"walkNodes",requests)||!get(d,w,"expressions",observed)||requests<observed)return false;
    return true;
}
bool diagnostic_report(View raw,const Text& source,bool success,Diagnostics& result) {
    Document d;if(!d.parse(raw))return false;const auto r=d.root(),rows=field(d,r,"diagnostics");
    bool complete=false;std::uint64_t omitted=0,locations=0,ranges=0;
    if(!eq(d,r,"schema","cxc.native-diagnostic-facts.v1")||!eq(d,r,"scope","native-production-diagnostics-v1")||
       !eq(d,r,"frontend","CXCfronted")||!eq(d,r,"target","linux-x64")||!eq(d,r,"source",source)||
       !truth(d,r,"accepted",success)||!d.boolean(field(d,r,"complete"),complete)||!kind(d,rows,Kind::array)||
       !count(d,r,"diagnosticCount",d.size(rows))||!get(d,r,"omittedDiagnostics",omitted)||complete!=(omitted==0)||
       (success&&!complete)||!get(d,r,"locationQueries",locations)||!get(d,r,"rangeQueries",ranges)||ranges>locations)return false;
    Diagnostics staged;staged.raw="[";bool error=false;
    for(std::size_t i=0;i<d.size(rows);++i) {
        const auto x=d.child(rows,i),code_node=field(d,x,"code"),location=field(d,x,"location"),range=field(d,x,"range");
        Text severity,stage,message,code;
        if(!d.string(field(d,x,"severity"),severity)||(severity!="warning"&&severity!="error")||
           !nonempty(d,field(d,x,"stage"),stage)||!nonempty(d,field(d,x,"message"),message)||
           (!null(d,code_node)&&!nonempty(d,code_node,code))||(!null(d,location)&&!point(d,location)))return false;
        error=error||severity=="error";
        if(!null(d,range)) {
            const auto start=field(d,range,"start"),end=field(d,range,"end");Text f;std::uint64_t sl=0,sc=0,el=0,ec=0;
            if(null(d,location)||!point(d,start)||!point(d,end)||!same_point(d,start,location)||
               !d.string(field(d,start,"file"),f)||!eq(d,end,"file",f)||!eq(d,range,"source","written-token")||
               !truth(d,range,"endInclusive",true)||!get(d,start,"line",sl)||!get(d,start,"column",sc)||
               !get(d,end,"line",el)||!get(d,end,"column",ec)||el<sl||(el==sl&&ec<sc))return false;
            const auto a=field(d,start,"system"),b=field(d,end,"system");bool bv=false,cv=false;
            if(null(d,a)?!null(d,b):(!d.boolean(a,bv)||!d.boolean(b,cv)||bv!=cv))return false;
        }
        Text row="{";
        text_field(row,"severity",view(severity));text_field(row,"stage",view(stage));text_field(row,"message",view(message));
        text_field(row,"origin","CXCfronted");if(!code.empty())text_field(row,"code",view(code));
        if(!null(d,location)){
            Text file;std::uint64_t ln=0,col=0;
            if(!d.string(field(d,location,"file"),file)||!get(d,location,"line",ln)||!get(d,location,"column",col))return false;
            text_field(row,"source",view(file));uint_field(row,"line",ln);uint_field(row,"column",col);text_field(row,"columnUnit","byte");
        }
        if(!null(d,range))raw_field(row,"range",d.raw(range));
        row.push_back('}');raw_row(staged.raw,view(row));diagnostic_line(staged,stage,code,message);
    }
    if((success&&error)||(!success&&(!error||!complete)))return false;
    staged.raw.push_back(']');result=std::move(staged);return true;
}
} // namespace cx::formal
