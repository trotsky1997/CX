// SPDX-License-Identifier: Apache-2.0
#include "formal_historical_receipt.hpp"
#include "formal_evidence.hpp"
#include "native_strict_summary_contract.hpp"
#include <cstdio>
#include <exception>
#if !__STDC_HOSTED__
#include <cx/filesystem_path_native.hpp>
#endif

namespace cx::formal {
namespace {
using formal_json::Document;using formal_json::Node;using formal_json::Kind;
Node field(const Document& d,Node n,const char* k){return d.field(n,View(k));}
bool kind(const Document& d,Node n,Kind k){return d.kind(n)==k;}
bool present(const Document& d,Node n,const char* k){return field(d,n,k)!=formal_json::missing;}
bool text(const Document& d,Node n,const Text& e){return d.text_is(n,view(e));}
bool eq(const Document& d,Node n,const char* k,const Text& e){return text(d,field(d,n,k),e);}
bool truth(const Document& d,Node n,const char* k,bool e){bool v=false;return d.boolean(field(d,n,k),v)&&v==e;}
bool uint(const Document& d,Node n,const char* k,std::uint64_t& v){return d.unsigned_integer(field(d,n,k),v);}
bool count(const Document& d,Node n,const char* k,std::uint64_t e){std::uint64_t v=0;return uint(d,n,k,v)&&v==e;}
bool fail(Text& reason,const char* message){reason=message;return false;}
bool safe_text(const Text& value,std::size_t maximum,bool empty=false){
    if(value.size()>maximum||(!empty&&value.empty()))return false;
    for(char c:value)if(static_cast<unsigned char>(c)<32||static_cast<unsigned char>(c)==127)return false;
    return true;
}
bool get_text(const Document& d,Node n,Text& value,std::size_t maximum=4096,bool empty=false){
    return d.string(n,value)&&safe_text(value,maximum,empty);
}
bool path_shape(const Text& s,bool absolute){
    if(!safe_text(s,4095)||(absolute&&s.front()!='/'))return false;
    if(s=="/")return absolute;
    std::size_t start=s.front()=='/'?1:0;
    for(std::size_t i=start;i<=s.size();++i){
        if(i!=s.size()&&s[i]!='/')continue;
        const auto len=i-start;
        if(!len||(len==1&&s[start]=='.')||(len==2&&s[start]=='.'&&s[start+1]=='.'))return false;
        start=i+1;
    }
    return true;
}
bool same_texts(const Texts& a,const Texts& b){
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i)if(a[i]!=b[i])return false;
    return true;
}
bool contains(const Texts& rows,const Text& value){
    for(const auto& x:rows)if(x==value)return true;
    return false;
}
bool string_rows(const Document& d,Node n,Texts& rows,std::size_t max_rows,std::size_t max_text,bool unique,bool nonempty=false){
    if(!kind(d,n,Kind::array)||d.size(n)>max_rows||(nonempty&&!d.size(n)))return false;
    for(std::size_t i=0;i<d.size(n);++i){
        Text value;if(!get_text(d,d.child(n,i),value,max_text)||(unique&&contains(rows,value)))return false;
        rows.push_back(std::move(value));
    }
    return true;
}
bool exact_rows(const Document& d,Node n,const Texts& expected){
    Texts got;return string_rows(d,n,got,128,4096,false)&&same_texts(got,expected);
}
bool take_arg(const Texts& args,std::size_t& i,const Text& value){
    if(i>=args.size()||args[i]!=value)return false;
    ++i;return true;
}
bool output_arg(const Texts& args,std::size_t& i,Texts& context,const Text& actual,const char* role){
    if(!take_arg(args,i,actual))return false;
    context.push_back(Text("@receipt:")+role);return true;
}
bool action(const Document& d,Node n,const char* role,const Texts& argv,std::uint64_t exit,bool metadata){
    std::uint64_t elapsed=0,phase=0;
    return kind(d,n,Kind::object)&&d.size(n)==6&&eq(d,n,"role",role)&&exact_rows(d,field(d,n,"argv"),argv)&&
        count(d,n,"exitCode",exit)&&count(d,n,"launchResult",0)&&uint(d,n,"elapsedNs",elapsed)&&
        uint(d,n,"phase",phase)&&(phase==9||(!metadata&&phase==8&&exit>=128));
}
bool diagnostics_shape(const Document& d,Node rows,bool strict_rows){
    if(!kind(d,rows,Kind::array)||d.size(rows)>65536)return false;
    for(std::size_t i=0;i<d.size(rows);++i){
        auto row=d.child(rows,i);Text stage,msg,code,source;
        if(!kind(d,row,Kind::object)||!get_text(d,field(d,row,"stage"),stage,128)||
           !get_text(d,field(d,row,"message"),msg,65536,true))return false;
        if(strict_rows){
            bool unsupported=false;std::uint64_t line=0,column=0;
            if(d.size(row)!=7||stage!="strict"||!get_text(d,field(d,row,"code"),code,128)||
               !get_text(d,field(d,row,"source"),source)||!path_shape(source,true)||
               !uint(d,row,"line",line)||!uint(d,row,"column",column)||!d.boolean(field(d,row,"unsupported"),unsupported))return false;
        }else{
            Text severity,origin;
            if(!get_text(d,field(d,row,"severity"),severity,16)||(severity!="error"&&severity!="warning")||
               !get_text(d,field(d,row,"origin"),origin,128)||origin!="CXCfronted")return false;
            if(present(d,row,"code")&&!get_text(d,field(d,row,"code"),code,128))return false;
            if(present(d,row,"source")&&(!get_text(d,field(d,row,"source"),source)||!path_shape(source,true)))return false;
            if(present(d,row,"source")){
                std::uint64_t line=0,col=0;
                if(!uint(d,row,"line",line)||!line||!uint(d,row,"column",col)||!col||!eq(d,row,"columnUnit","byte"))return false;
            }
        }
    }
    return true;
}
bool safety_shape(const Document& d,Node safety,Node displayed,const HistoricalReceipt& out,Text& reason,bool expected_scope){
    if(!kind(d,safety,Kind::object)||d.size(safety)!=(expected_scope?4u:3u))return fail(reason,"invalid historical safety envelope");
    const auto policy=field(d,safety,"policy"),summary=field(d,safety,"summary"),rows=field(d,safety,"diagnostics");
    if(!eq(d,policy,"kind","policy")||!eq(d,policy,"schema","cxc.native.safety.v1")||!count(d,policy,"mode",1)||
       !eq(d,policy,"backend","native")||!eq(d,policy,"frontend","CXCfronted")||
       !eq(d,policy,"scope","native-runtime-scope-v1")||!eq(d,policy,"rulesScope","native-language-rules-v1")||
       !eq(d,policy,"coreUnionScope","native-core-active-union-v1")||!eq(d,policy,"coreArrayScope","native-core-fixed-array-v1")||
       !eq(d,policy,"coreByteScope","native-core-byte-array-v1")||!truth(d,policy,"fullStrict",false)||
       !count(d,policy,"cxxEdition",out.edition)||!eq(d,summary,"kind","summary")||
       !kind(d,rows,Kind::array)||d.size(rows)!=d.size(displayed))return fail(reason,"invalid historical safety provenance");
    bool accepted=false;if(!d.boolean(field(d,summary,"accepted"),accepted)||accepted!=out.scoped_recorded)
        return fail(reason,"contradictory historical scoped status");
    const auto discharged=field(d,safety,"discharged");bool actual_expected=false;
    if((expected_scope&&!kind(d,discharged,Kind::array))||(!expected_scope&&discharged!=formal_json::missing)||
       !validate_safety_summary(d,summary,accepted,d.size(rows),expected_scope?d.size(discharged):0,expected_scope,actual_expected)||
       actual_expected!=expected_scope)return fail(reason,"invalid recorded safety summary");
    bool all_unsupported=d.size(rows)!=0;
    for(std::size_t i=0;i<d.size(rows);++i){
        Node a=d.child(rows,i),b=d.child(displayed,i);Text code,file,message;bool u=false;std::uint64_t line=0,col=0;
        if(!eq(d,a,"kind","diagnostic")||!get_text(d,field(d,a,"code"),code,128)||!get_text(d,field(d,a,"file"),file)||
           !get_text(d,field(d,a,"message"),message,65536,true)||!uint(d,a,"line",line)||!uint(d,a,"column",col)||
           !d.boolean(field(d,a,"unsupported"),u)||!eq(d,b,"code",code)||!eq(d,b,"source",file)||
           !eq(d,b,"message",message)||!count(d,b,"line",line)||!count(d,b,"column",col)||!truth(d,b,"unsupported",u))
            return fail(reason,"contradictory recorded safety diagnostic");
        all_unsupported=all_unsupported&&u;
    }
    if(!accepted&&(out.status=="pending")!=all_unsupported)return fail(reason,"contradictory recorded unsupported status");
    return true;
}
}

namespace {
// This is the bounded presentation schema's identity, not another CXC
// rule registry. Activation and dependency edges are producer metadata.
constexpr const char* rule_ids[]={"source-normal-handoff-effects","preopt-caller-abi","selected-caller-abi","physical-caller-footprint",
    "normal-scalar-control","same-program-provider-machine","same-program-layout-elf","exceptional-control-lifetime",
    "general-abi","final-strict-admission"};
constexpr unsigned rule_count=10;
constexpr unsigned rule_bit(unsigned i){return 1u<<i;}
struct RuleContract {
    unsigned active=0,prerequisites[rule_count]{};
    std::uint64_t revision=0;
};
bool read_rule_graph(const Document& d,Node proof,RuleContract& contract,Text& reason,Text* identity,bool fresh){
    if(identity)identity->clear();
    const Node graph=field(d,proof,"ruleGraph");
    if(graph==formal_json::missing){
        if(fresh)return fail(reason,"fresh observation requires current ruleGraph");
        // Only legacy historical v1 has no declared graph: exact old
        // five rows, with no invented dependency edges.
        contract.active=(rule_bit(5))-1;return true;
    }
    if(!uint(d,graph,"registryRevision",contract.revision)||!contract.revision||
       contract.revision>0xffffffffu||(fresh&&contract.revision<2))
        return fail(reason,"unsupported ruleGraph revision");
    if(!kind(d,graph,Kind::object)||d.size(graph)!=5||
       !eq(d,graph,"schema","cxc.native-formal-rule-graph.v2")||
       !eq(d,proof,"scope","native.expected.normal-caller.v1")||
       !eq(d,graph,"scope","native.expected.normal-caller.v1"))
        return fail(reason,"invalid ruleGraph envelope");
    const Node rules=field(d,graph,"rules"),categories=field(d,graph,"diagnosticCategories"),obs=field(d,proof,"obligations");
    if(!kind(d,rules,Kind::array)||d.size(rules)!=rule_count||!kind(d,obs,Kind::array)||d.size(obs)!=d.size(rules)||
       !kind(d,categories,Kind::array)||d.size(categories)!=2)return fail(reason,"invalid ruleGraph extents");
    Texts codes;
    Text canonical="{";
    text_field(canonical,"schema","cxc.native-formal-rule-graph.v2");text_field(canonical,"scope","native.expected.normal-caller.v1");
    uint_field(canonical,"registryRevision",contract.revision);
    Text category_rows="[";
    for(std::size_t i=0;i<d.size(categories);++i){
        auto c=d.child(categories,i);Text code,category,meaning;
        if(!kind(d,c,Kind::object)||d.size(c)!=3||!get_text(d,field(d,c,"code"),code,128)||contains(codes,code)||
           !get_text(d,field(d,c,"category"),category,128)||!get_text(d,field(d,c,"meaning"),meaning,4096))return fail(reason,"invalid ruleGraph diagnostic category");
        codes.push_back(code);Text row="{";text_field(row,"code",view(code));text_field(row,"category",view(category));text_field(row,"meaning",view(meaning));row+='}';raw_row(category_rows,view(row));
    }
    category_rows+=']';
    Text rule_rows="[";
    for(unsigned i=0;i<rule_count;++i){
        const auto row=d.child(rules,i),ob=d.child(obs,i);
        Text id,implementation;Texts prerequisites,requirements,invalidation,diagnostic_codes;
        if(!kind(d,row,Kind::object)||d.size(row)!=6||
           !get_text(d,field(d,row,"id"),id,128)||id!=rule_ids[i]||!eq(d,ob,"id",id)||
           !get_text(d,field(d,row,"implementation"),implementation,16)||
           (implementation!="active"&&implementation!="pending")||
           !string_rows(d,field(d,row,"prerequisites"),prerequisites,rule_count,128,true)||
           !string_rows(d,field(d,row,"requirements"),requirements,32,1024,true,true)||
           !string_rows(d,field(d,row,"invalidatedBy"),invalidation,32,1024,true,true)||
           !string_rows(d,field(d,row,"diagnostics"),diagnostic_codes,8,128,true,true))
            return fail(reason,"invalid ruleGraph rule metadata");
        const bool active=implementation=="active";
        // Preserve exact historical rev1 and the established compatible
        // capability floor (the first six actual predicates). Do not
        // assume subsequent active nodes are a prefix or select an
        // active count from the revision number. Ordinary final admission
        // is never active in this schema.
        if((i<5&&!active)||(contract.revision==1&&i>=5&&active)||
           (contract.revision>=2&&i==5&&!active)||(i==9&&active))
            return fail(reason,"invalid ruleGraph compatible active floor or final boundary");
        if(prerequisites.empty()!=(i==0))return fail(reason,"invalid ruleGraph prerequisite root");
        unsigned required=0;
        for(const auto& prior:prerequisites){
            unsigned j=0;while(j<i&&prior!=rule_ids[j])++j;
            if(j==i)return fail(reason,"invalid ruleGraph prerequisite order");
            required|=rule_bit(j);
        }
        if(active&&(required&~contract.active))return fail(reason,"active ruleGraph prerequisite is pending");
        contract.prerequisites[i]=required;
        if(active)contract.active|=rule_bit(i);
        for(const auto& code:diagnostic_codes)if(!contains(codes,code))return fail(reason,"invalid ruleGraph diagnostic reference");
        Text normalized="{";
        text_field(normalized,"id",view(id));text_field(normalized,"implementation",view(implementation));
        text_array_field(normalized,"prerequisites",prerequisites);text_array_field(normalized,"requirements",requirements);
        text_array_field(normalized,"invalidatedBy",invalidation);text_array_field(normalized,"diagnostics",diagnostic_codes);
        normalized+='}';raw_row(rule_rows,view(normalized));
    }
    rule_rows+=']';raw_field(canonical,"rules",view(rule_rows));raw_field(canonical,"diagnosticCategories",view(category_rows));canonical+='}';
    if(identity)*identity=std::move(canonical);
    return true;
}
}
bool validate_rule_graph(const Document& d,Node proof,Text& reason,Text* identity){
    RuleContract contract;return read_rule_graph(d,proof,contract,reason,identity,false);
}
bool validate_formal_proof(const Document& d,Node p,Text& reason,Text* identity,bool fresh){
    const auto os=field(d,p,"obligations");Text status;
    if(!kind(d,p,Kind::object)||d.size(p)!=(present(d,p,"ruleGraph")?6u:5u)||
       !eq(d,p,"schema","cxc.native-formal-observation.v1")||!eq(d,p,"scope","native.expected.normal-caller.v1")||
       !truth(d,p,"finalAdmission",false)||!kind(d,os,Kind::array)||d.size(os)!=rule_count||
       !get_text(d,field(d,p,"status"),status,16)||(status!="observed"&&status!="refused"&&status!="not-applicable"))
        return fail(reason,"invalid formal proof envelope");
    RuleContract contract;Text graph_identity;
    if(identity)identity->clear();
    if(!read_rule_graph(d,p,contract,reason,identity?&graph_identity:nullptr,fresh))return false;
    bool refused=false;unsigned observed=0;
    for(unsigned i=0;i<rule_count;++i){
        const auto row=d.child(os,i),why=field(d,row,"reason");Text value,detail;
        if(!kind(d,row,Kind::object)||d.size(row)!=3||!eq(d,row,"id",rule_ids[i])||
           !get_text(d,field(d,row,"state"),value,16))return fail(reason,"invalid formal obligation identity");
        if(!(contract.active&rule_bit(i))){
            if(value!="pending"||!get_text(d,why,detail,4096))return fail(reason,"invalid pending formal obligation");
            continue;
        }
        if(value=="observed"){
            if(status=="not-applicable"||refused||!kind(d,why,Kind::null_value)||
               (contract.prerequisites[i]&~observed))return fail(reason,"contradictory observed obligation or prerequisite");
            observed|=rule_bit(i);
        }else if(status=="not-applicable"){
            if(value!="not-run"||!get_text(d,why,detail,4096))return fail(reason,"contradictory not-applicable obligation");
        }else if(status=="refused"&&!refused&&value=="refused"){
            if(!get_text(d,why,detail,4096)||(contract.prerequisites[i]&~observed))
                return fail(reason,"invalid refused obligation reason or prerequisite");
            refused=true;
        }else if(status!="refused"||!refused||value!="not-run"||!get_text(d,why,detail,4096))
            return fail(reason,"invalid active or post-refusal obligation");
    }
    if((status=="refused")!=refused)return fail(reason,"contradictory formal proof status");
    if(identity)*identity=std::move(graph_identity);
    return true;
}

namespace {
bool validate_receipt(const Document& d,HistoricalReceipt& out,Text& reason){
    const auto r=d.root();std::uint64_t exit=0,compiler_exit=0;
    if(!kind(d,r,Kind::object)||!get_text(d,field(d,r,"schema"),out.schema,64)||
       !get_text(d,field(d,r,"operation"),out.operation,16)||!get_text(d,field(d,r,"status"),out.status,32))
        return fail(reason,"invalid historical task envelope");
    const bool v1=out.schema=="cx.formal.task.v1",v2=out.schema=="cx.strict.task.v2",
        grouped=out.schema=="cx.strict.group-task.v1",observe=out.operation=="observe";
    const bool expected_scope=grouped&&eq(d,r,"groupScope",grouped_expected_scope);
    if((!v1&&!v2&&!grouped)||(!observe&&out.operation!=(v1?"strict":"check"))||
       (grouped&&(observe||(!expected_scope&&!eq(d,r,"groupScope","native-interprocedural-ownership-v1")))))
        return fail(reason,"unsupported historical schema or operation");
    const bool explicit_no_exceptions=present(d,r,"exceptionProfile");
    if((expected_scope&&!explicit_no_exceptions)||(explicit_no_exceptions&&(!grouped||!eq(d,r,"exceptionProfile","no-language-eh"))))
        return fail(reason,"invalid recorded exception profile");
    if(!uint(d,r,"exitCode",exit)||!uint(d,r,"compilerExit",compiler_exit)||exit>3||compiler_exit>255||
       !truth(d,r,"fullStrict",false)||!truth(d,r,"finalAdmission",false)||!d.boolean(field(d,r,"scopedStrictAccepted"),out.scoped_recorded)||
       !get_text(d,field(d,r,"compiler"),out.compiler)||!path_shape(out.compiler,true)||
       !get_text(d,field(d,r,"directory"),out.directory)||!path_shape(out.directory,true)||out.directory=="/"||
       !get_text(d,field(d,r,"sdkRoot"),out.sdk_root)||!path_shape(out.sdk_root,true)||
       !eq(d,r,"selectedSdk",out.sdk_root)||!get_text(d,field(d,r,"sysroot"),out.sysroot)||
       out.compiler!=out.sdk_root+"/bin/cxc"||out.sysroot!=out.sdk_root+"/sysroot")return fail(reason,"missing or inconsistent historical compiler provenance");
    out.exit_code=static_cast<int>(exit);
    if(expected_scope&&(!out.scoped_recorded||out.status!="verified-scoped"||exit!=0||compiler_exit!=0))
        return fail(reason,"recorded expected scope is not accepted");
    if((out.status=="verified-scoped"&&(!out.scoped_recorded||observe||exit!=0||compiler_exit!=0))||
       (out.status=="pending"&&(out.scoped_recorded||exit!=3))||
       (out.status=="refused"&&(out.scoped_recorded||exit!=1))||
       (out.status!="verified-scoped"&&out.status!="pending"&&out.status!="refused"))
        return fail(reason,"contradictory or incomplete historical task status");
    if(!string_rows(d,field(d,r,"sources"),out.sources,grouped?32u:2u,4095,true,true)||
       (grouped?out.sources.size()<2:out.sources.size()!=(observe?2u:1u)))
        return fail(reason,"invalid historical ordered sources");
    for(const auto& s:out.sources)if(s=="/"||!path_shape(s,true))return fail(reason,"unsafe recorded source path");
    Texts args;
    if(!string_rows(d,field(d,r,"argv"),args,128,4096,false,true)||!count(d,r,"discoveryActions",2)||!count(d,r,"compilerActions",1))
        return fail(reason,"missing exact historical actions");
    const auto discovery=field(d,r,"discovery");
    if(!kind(d,discovery,Kind::array)||d.size(discovery)!=2||
       !action(d,d.child(discovery,0),"version",{out.compiler,"--backend=native","--version","--json"},0,true)||
       !action(d,d.child(discovery,1),"sdk",{out.compiler,"sdk","inspect","--root",out.sdk_root,"--target","linux-x64","--json","--component","freestanding-runtime"},0,true)||
       !action(d,field(d,r,"compilerAction"),"compiler",args,compiler_exit,false))
        return fail(reason,"inconsistent recorded action identity");
    const auto raw=field(d,r,"raw");const auto file=[&](const char* name){return out.directory+"/"+name;};
    if(!kind(d,raw,Kind::object)||d.size(raw)!=(observe?8u:grouped?9u:11u)||
       !eq(d,raw,"versionStdout",file("version.stdout"))||!eq(d,raw,"versionStderr",file("version.stderr"))||
       !eq(d,raw,"sdkStdout",file("sdk.stdout"))||!eq(d,raw,"sdkStderr",file("sdk.stderr"))||
       !eq(d,raw,"compilerStdout",file("compiler.stdout"))||!eq(d,raw,"compilerStderr",file("compiler.stderr"))||
       !eq(d,raw,"object",file(observe?"program.o":grouped?"combined.obj":"source.obj")))return fail(reason,"unsafe or inconsistent recorded output role path");
    if(observe){if(!eq(d,raw,"program",file("program.json")))return fail(reason,"invalid recorded program path");}
    else if(grouped){
        if(!eq(d,raw,"safety",file("safety.jsonl"))||!eq(d,raw,"ownership",file("ownership.json")))
            return fail(reason,"invalid recorded grouped check output paths");
    }
    else if(!eq(d,raw,"safety",file("safety.jsonl"))||!eq(d,raw,"typed",file("typed.json"))||
            !eq(d,raw,"dependencies",file("dependencies.json"))||!eq(d,raw,"diagnostics",file("diagnostics.json")))
        return fail(reason,"invalid recorded check output paths");
    // Exact current task argv grammar. Only exact owned report/output role
    // paths are replaced with tokens; includes, sources, flags and order stay.
    std::size_t i=0;
    if(!take_arg(args,i,out.compiler)||!take_arg(args,i,"--backend=native")||
       !take_arg(args,i,"--target=linux")||!take_arg(args,i,"--compile-device=cpu")||i>=args.size())
        return fail(reason,"invalid recorded Native compiler argv");
    out.edition=args[i]=="-std=c++23"?23:args[i]=="-std=c++26"?26:args[i]=="-std=c++29"?29:0;
    if(!out.edition||((observe||expected_scope)&&out.edition!=23))return fail(reason,"invalid recorded edition");
    ++i;
    if(!take_arg(args,i,"--sysroot="+out.sysroot)||!take_arg(args,i,"--sdk-component=freestanding-runtime")||
       !take_arg(args,i,"-ffreestanding")||((observe||explicit_no_exceptions)&&!take_arg(args,i,"-fno-exceptions"))||
       !take_arg(args,i,"-nostdinc")||!take_arg(args,i,"-nostdinc++")||!take_arg(args,i,"-O0"))
        return fail(reason,"invalid recorded compile context");
    Texts includes;
    while(i<args.size()&&args[i].size()>2&&args[i][0]=='-'&&args[i][1]=='I'){
        Text dir=args[i].substr(2);
        if(!path_shape(dir,true)||contains(includes,dir)||includes.size()>=32)return fail(reason,"invalid or duplicate recorded include");
        includes.push_back(std::move(dir));++i;
    }
    for(std::size_t q=0;q<i;++q)out.context_argv.push_back(args[q]);
    if(observe){
        if(!take_arg(args,i,"-flto=full"))return fail(reason,"invalid recorded observation flags");
        out.context_argv.push_back("-flto=full");
        if(!output_arg(args,i,out.context_argv,"--emit-program-facts="+file("program.json"),"program"))return fail(reason,"invalid recorded program flag");
    }else{
        if(!take_arg(args,i,"--strict"))return fail(reason,"invalid recorded check flags");
        out.context_argv.push_back("--strict");
        if(grouped){
            if(!take_arg(args,i,"--strict-program"))return fail(reason,"invalid recorded grouped check flags");
            out.context_argv.push_back("--strict-program");
            if(!output_arg(args,i,out.context_argv,"--safety-report="+file("safety.jsonl"),"safety")||
               !output_arg(args,i,out.context_argv,"--ownership-facts="+file("ownership.json"),"ownership"))
                return fail(reason,"invalid recorded grouped check report flags");
        }else if(!output_arg(args,i,out.context_argv,"-fcx-safety-report="+file("safety.jsonl"),"safety")||
           !output_arg(args,i,out.context_argv,"--typed-facts="+file("typed.json"),"typed")||
           !output_arg(args,i,out.context_argv,"--dependency-facts="+file("dependencies.json"),"dependencies")||
           !output_arg(args,i,out.context_argv,"--diagnostic-facts="+file("diagnostics.json"),"diagnostics"))
            return fail(reason,"invalid recorded check report flags");
    }
    if(!take_arg(args,i,"-c"))return fail(reason,"historical action is not compile-only");
    out.context_argv.push_back("-c");
    for(const auto& src:out.sources){if(!take_arg(args,i,src))return fail(reason,"inconsistent recorded source order");out.context_argv.push_back(src);}
    if(!take_arg(args,i,"-o")||!output_arg(args,i,out.context_argv,file(observe?"program.o":grouped?"combined.obj":"source.obj"),"object")||i!=args.size())
        return fail(reason,"invalid recorded output argv");
    const auto diag=field(d,r,"diagnostics"),proof=field(d,r,"formalProof"),safety=field(d,r,"safety"),ownership=field(d,r,"ownership");
    const bool has_proof=proof!=formal_json::missing,has_safety=safety!=formal_json::missing,has_reason=present(d,r,"reason"),
        has_ownership=ownership!=formal_json::missing;
    if(!diagnostics_shape(d,diag,has_safety)||has_proof!=observe||
       present(d,r,"programComplete")!=observe||(observe&&has_safety)||
       (grouped&&(!has_safety||has_ownership!=out.scoped_recorded))||(!grouped&&has_ownership))
        return fail(reason,"invalid historical proof/diagnostic shape");
    if(d.size(r)!=21u+(observe?2u:0u)+(has_safety?1u:0u)+(has_reason?1u:0u)+
       (grouped?1u:0u)+(has_ownership?1u:0u)+(explicit_no_exceptions?1u:0u))
        return fail(reason,"unexpected historical task fields");
    if(has_reason&&!get_text(d,field(d,r,"reason"),out.reason,4096))return fail(reason,"invalid recorded reason");
    if(observe){
        bool complete=false;
        if(compiler_exit!=0||d.size(diag)!=0||!d.boolean(field(d,r,"programComplete"),complete)||
           !validate_formal_proof(d,proof,reason,&out.graph_identity))return false;
        if((v1&&present(d,proof,"ruleGraph"))||(v2&&!present(d,proof,"ruleGraph")))
            return fail(reason,"historical ruleGraph schema mismatch");
        if(!get_text(d,field(d,proof,"scope"),out.scope,128)||!get_text(d,field(d,proof,"schema"),out.proof_schema,128)||
           !get_text(d,field(d,proof,"status"),out.proof_status,16)||
           (out.status=="refused")!=(out.proof_status=="refused"))return fail(reason,"contradictory recorded observation");
    }else{
        if((out.scoped_recorded!=(compiler_exit==0))||(!has_safety&&out.status!="refused"))
            return fail(reason,"missing historical scoped evidence");
        if(has_safety){
            if(!safety_shape(d,safety,diag,out,reason,expected_scope))return false;
            if(grouped){
                if(has_ownership){
                    std::uint64_t bytes=0;
                    if(!uint(d,field(d,safety,"summary"),"objectBytes",bytes))
                        return fail(reason,"invalid recorded grouped ownership extent");
                    const bool okay=expected_scope?
                        grouped_expected_ownership_report(d.raw(ownership),out.sources,out.edition,file("combined.obj"),bytes,d.raw(safety)):
                        ownership_report(d.raw(ownership),out.sources,out.edition,file("combined.obj"),bytes,d.raw(safety));
                    if(!okay)return fail(reason,"invalid recorded grouped ownership proof");
                }
                out.scope=expected_scope?grouped_expected_scope:"native-interprocedural-ownership-v1";
                out.proof_schema=expected_scope?grouped_expected_ownership_schema:"cxc.native-ownership-facts.v1";
            }else{out.scope="native-runtime-scope-v1";out.proof_schema="cxc.native.safety.v1";}
            out.proof_status=out.status;
        }else if(!d.size(diag))return fail(reason,"missing recorded semantic refusal diagnostic");
    }
    return true;
}
#if !__STDC_HOSTED__
bool same_file(const cx_fs_info& a,const cx_fs_info& b){
    return a.type==b.type&&a.device==b.device&&a.inode==b.inode&&a.size==b.size&&
        a.modified_seconds==b.modified_seconds&&a.modified_nanoseconds==b.modified_nanoseconds;
}
bool stat_regular(const Text& path,bool follow,cx_fs_info& info){
    return cx_fs_status(path.c_str(),path.size(),follow,&info)==0&&info.type==CX_FS_REGULAR;
}
struct PathBuffer {char* value=nullptr;~PathBuffer(){if(value)cx_fs_free(value);}};
struct Stream {std::FILE* value=nullptr;~Stream(){if(value)std::fclose(value);}
    bool close(){auto* p=value;value=nullptr;return p&&std::fclose(p)==0;}};
bool read_local(const Text& input,Text& canonical,Text& bytes,Text& reason,std::size_t maximum=Document::max_bytes){
    if(!path_shape(input,false))return fail(reason,"unsafe local receipt path");
    cx_fs_info before{},resolved{},opened{},after{},opened_after{},input_after{};
    if(!stat_regular(input,false,before)||before.size==0||before.size>maximum)
        return fail(reason,"receipt must be a bounded regular local file");
    PathBuffer p;std::size_t size=0;
    if(cx_fs_canonical(input.c_str(),input.size(),&p.value,&size)!=0||!p.value||!size||size>4095)
        return fail(reason,"cannot resolve local receipt path");
    canonical=Text(p.value,size);
    if(!path_shape(canonical,true)||!stat_regular(canonical,false,resolved)||!same_file(before,resolved))
        return fail(reason,"local receipt identity changed");
    bytes.resize(static_cast<std::size_t>(before.size));
    Stream stream;stream.value=std::fopen(canonical.c_str(),"rb");
    if(!stream.value)return fail(reason,"cannot open local receipt");
    const int fd=::fileno(stream.value);
    Text descriptor="/proc/self/fd/";descriptor+=integer_text(fd);
    if(fd<0||!stat_regular(descriptor,true,opened)||!same_file(before,opened))
        return fail(reason,"opened receipt identity changed");
    const auto got=std::fread(bytes.data(),1,bytes.size(),stream.value);
    const int extra=std::fgetc(stream.value);
    if(got!=bytes.size()||extra!=EOF||std::ferror(stream.value)||
       !stat_regular(descriptor,true,opened_after)||!same_file(opened,opened_after)||!stream.close()||
       !stat_regular(canonical,false,after)||!same_file(before,after)||
       !stat_regular(input,false,input_after)||!same_file(before,input_after))return fail(reason,"local receipt changed while reading");
    return true;
}
#endif
}

bool read_historical_input(const Text& input,Text& canonical,Text& bytes,Text& reason,std::size_t maximum){
    reason.clear();
#if __STDC_HOSTED__
    (void)input;(void)canonical;(void)bytes;(void)maximum;
    return fail(reason,"selected Native local historical input reader required");
#else
    if(!maximum||maximum>Document::max_bytes)return fail(reason,"invalid historical input size bound");
    try {
        Text path,raw;
        if(!read_local(input,path,raw,reason,maximum))return false;
        canonical=std::move(path);bytes=std::move(raw);return true;
    }catch(const std::exception&){return fail(reason,"historical input resource or read failure");}
#endif
}
bool read_historical_receipt(const Text& input,HistoricalReceipt& out,Text& reason){
    reason.clear();
    if(out.valid()||!out.raw_.empty())return fail(reason,"historical receipt receiver must be fresh");
#if __STDC_HOSTED__
    (void)input;return fail(reason,"selected Native local receipt reader required");
#else
    try {
        if(!read_local(input,out.path,out.raw_,reason))return false;
        if(!out.doc_.parse(view(out.raw_)))return fail(reason,"malformed or ambiguous historical JSON");
        if(!validate_receipt(out.doc_,out,reason)){(void)out.doc_.parse(View{});if(reason.empty())reason="invalid historical receipt";return false;}
        out.valid_=true;return true;
    }catch(const std::exception&){(void)out.doc_.parse(View{});return fail(reason,"historical receipt resource or parse failure");}
#endif
}
bool comparable_historical_receipts(const HistoricalReceipt& a,const HistoricalReceipt& b,Text& reason){
    reason.clear();
    if(!a.valid()||!b.valid())return fail(reason,"invalid historical receipt");
    if(a.schema!=b.schema||a.operation!=b.operation)return fail(reason,"recorded schema or operation differs");
    if(a.compiler!=b.compiler||a.sdk_root!=b.sdk_root||a.sysroot!=b.sysroot)return fail(reason,"recorded compiler or SDK differs");
    if(a.edition!=b.edition)return fail(reason,"recorded edition differs");
    if(!same_texts(a.sources,b.sources))return fail(reason,"recorded source identity or order differs");
    if(!same_texts(a.context_argv,b.context_argv))return fail(reason,"recorded compiler flags differ");
    if(a.scope.empty()||a.scope!=b.scope||a.proof_schema!=b.proof_schema)return fail(reason,"recorded proof scope unavailable or differs");
    if(a.graph_identity!=b.graph_identity)return fail(reason,"recorded rule graph differs");
    return true;
}
}
