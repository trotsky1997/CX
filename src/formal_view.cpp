// SPDX-License-Identifier: Apache-2.0
#include "formal_view.hpp"
#include "formal_historical_receipt.hpp"
#include "console_bytes.hpp"
#include <exception>

namespace cx::formal {
namespace {
using formal_json::Document;
using formal_json::Kind;
using formal_json::Node;
inline constexpr Node missing=formal_json::missing;
Node get(const Document& d,Node n,const char* k){return d.field(n,View(k));}
Text string(const Document& d,Node n){
    Text out;(void)d.string(n,out);return out;
}
Text field(const Document& d,Node n,const char* k){return string(d,get(d,n,k));}
void safe_append(Text& out,View input){
    const char hex[]="0123456789abcdef";
    for(std::size_t i=0;i<input.size();++i){
        const unsigned char c=static_cast<unsigned char>(input.data()[i]);
        if(c<32||c==127){out+="\\\\x";out.push_back(hex[c>>4]);out.push_back(hex[c&15]);}
        else out.push_back(static_cast<char>(c));
    }
}
void line(Text& out,const char* prefix,View value){
    out+=prefix;safe_append(out,value);out.push_back('\n');
}
void field_line(Text& out,const char* prefix,const Document& d,Node n,const char* k){
    line(out,prefix,view(field(d,n,k)));
}
void raw_value(Text& json,const char* key,const Document& d,Node n){
    if(n==missing)raw_field(json,key,"null");
    else raw_field(json,key,d.raw(n));
}
Node proof(const HistoricalReceipt& r){return get(r.doc(),r.root(),"formalProof");}
Node graph(const HistoricalReceipt& r){return get(r.doc(),proof(r),"ruleGraph");}
Node obligations(const HistoricalReceipt& r){return get(r.doc(),proof(r),"obligations");}
Node find_id(const Document& d,Node rows,View id){
    for(std::size_t i=0;i<d.size(rows);++i){
        const auto row=d.child(rows,i);
        if(d.text_is(get(d,row,"id"),id))return row;
    }
    return missing;
}
Text projection(const HistoricalReceipt& r){
    const auto& d=r.doc();const auto root=r.root();
    Text json="{";
    text_field(json,"path",view(r.path));text_field(json,"schema",view(r.schema));
    text_field(json,"operation",view(r.operation));text_field(json,"status",view(r.status));
    int_field(json,"exitCode",r.exit_code);text_field(json,"compiler",view(r.compiler));
    text_field(json,"directory",view(r.directory));text_array_field(json,"sources",r.sources);
    text_field(json,"scope",view(r.scope));
    bool_field(json,"scopedStrictAcceptedHistorical",r.scoped_recorded);
    raw_value(json,"recordedCompilerActions",d,get(d,root,"compilerActions"));
    raw_value(json,"recordedDiscoveryActions",d,get(d,root,"discoveryActions"));
    raw_value(json,"argv",d,get(d,root,"argv"));
    raw_value(json,"raw",d,get(d,root,"raw"));
    raw_value(json,"diagnostics",d,get(d,root,"diagnostics"));
    raw_value(json,"formalProof",d,proof(r));
    raw_value(json,"programComplete",d,get(d,root,"programComplete"));
    if(r.schema=="cx.strict.group-task.v1"){
        raw_value(json,"groupScope",d,get(d,root,"groupScope"));
        const auto profile=get(d,root,"exceptionProfile");
        if(profile!=missing)raw_value(json,"exceptionProfile",d,profile);
        raw_value(json,"safety",d,get(d,root,"safety"));
        raw_value(json,"ownership",d,get(d,root,"ownership"));
    }
    if(!r.reason.empty())text_field(json,"reason",view(r.reason));
    json.push_back('}');return json;
}
void task_text(Text& out,const HistoricalReceipt& r){
    line(out,"receipt: ",view(r.path));line(out,"recorded schema: ",view(r.schema));
    line(out,"recorded operation: ",view(r.operation));
    out+="recorded status: ";safe_append(out,view(r.status));out+=" (exit ";signed_number(out,r.exit_code);out+=")\n";
    line(out,"compiler: ",view(r.compiler));line(out,"evidence: ",view(r.directory));
    for(const auto& source:r.sources)line(out,"source: ",view(source));
    out+="scopedStrictAcceptedHistorical=";out+=r.scoped_recorded?"true\n":"false\n";
    if(!r.scope.empty())line(out,"scope: ",view(r.scope));
    if(!r.reason.empty())line(out,"recorded reason: ",view(r.reason));
    const auto& d=r.doc();const auto raw=get(d,r.root(),"raw");
    if(get(d,r.root(),"exceptionProfile")!=missing)
        field_line(out,"recorded exception profile: ",d,r.root(),"exceptionProfile");
    for(const auto* name:{"versionStdout","versionStderr","sdkStdout","sdkStderr","compilerStdout",
        "compilerStderr","object","program","safety","typed","dependencies","diagnostics","ownership"}){
        const auto n=get(d,raw,name);if(n==missing)continue;
        out+="recorded raw ";out+=name;out+=": ";safe_append(out,view(string(d,n)));out.push_back('\n');
    }
    const auto os=obligations(r);
    for(std::size_t i=0;i<d.size(os);++i){
        const auto row=d.child(os,i);
        out+="obligation: ";safe_append(out,view(field(d,row,"id")));out.push_back(' ');
        safe_append(out,view(field(d,row,"state")));
        const auto why=field(d,row,"reason");if(!why.empty()){out.push_back(' ');safe_append(out,view(why));}
        out.push_back('\n');
    }
    const auto ds=get(d,r.root(),"diagnostics");
    for(std::size_t i=0;i<d.size(ds);++i){
        const auto row=d.child(ds,i);
        const auto code=field(d,row,"code");const auto stage=field(d,row,"stage");
        out+="diagnostic: ";safe_append(out,view(code.empty()?stage:code));out.push_back(' ');
        safe_append(out,view(field(d,row,"message")));
        const auto file=field(d,row,"source");
        if(!file.empty()){
            out+=" at ";safe_append(out,view(file));std::uint64_t ln=0,col=0;
            if(d.unsigned_integer(get(d,row,"line"),ln)&&d.unsigned_integer(get(d,row,"column"),col)){
                out.push_back(':');number(out,ln);out.push_back(':');number(out,col);
            }
        }
        out.push_back('\n');
    }
}
struct Frontier {
    Text status="graph-unavailable",candidate="null",blocked="[]",detail;
    Texts ready,refused;
};
Frontier frontier(const HistoricalReceipt& r){
    Frontier f;
    const auto& d=r.doc();const auto os=obligations(r),g=graph(r);
    // Historical v1 has state ordering only, not an authorized DAG.
    // Candidate is recorded unresolved, never an inferred ready node.
    for(std::size_t i=0;i<d.size(os);++i){
        const auto row=d.child(os,i);
        if(!d.text_is(get(d,row,"state"),"observed")){
            if(f.candidate=="null")f.candidate=copy(d.raw(row));
            if(d.text_is(get(d,row,"state"),"refused"))f.refused.push_back(field(d,row,"id"));
        }
    }
    if(g==missing){
        f.detail="rule dependency graph unavailable; recorded candidate is not a proved-ready obligation";
        return f;
    }
    if(r.proof_status=="not-applicable"){
        f.status="scope-not-selected";f.detail="recorded scope not selected; no ready obligation inferred";
        return f;
    }
    const auto rules=get(d,g,"rules");
    Text blocked="[";
    for(std::size_t i=0;i<d.size(rules);++i){
        const auto rule=d.child(rules,i);const auto id=field(d,rule,"id");
        const auto row=find_id(d,os,view(id));
        if(d.text_is(get(d,row,"state"),"observed")||d.text_is(get(d,row,"state"),"refused"))continue;
        const auto prerequisites=get(d,rule,"prerequisites");
        Texts unmet;
        for(std::size_t j=0;j<d.size(prerequisites);++j){
            const auto dependency=string(d,d.child(prerequisites,j));
            const auto prior=find_id(d,os,view(dependency));
            if(!d.text_is(get(d,prior,"state"),"observed"))unmet.push_back(dependency);
        }
        if(unmet.empty()){
            // Not-run is not evidence that a predicate can now be run.
            // Only actual producer pending rows with met direct edges are
            // engineering candidates; never make a proof claim or execute.
            if(d.text_is(get(d,row,"state"),"pending"))f.ready.push_back(id);
        }else {
            Text b="{";text_field(b,"id",view(id));text_array_field(b,"blockedBy",unmet);b.push_back('}');
            raw_row(blocked,view(b));
        }
    }
    blocked.push_back(']');f.blocked=std::move(blocked);
    f.status=f.ready.empty()?"blocked":"ready";
    f.detail=f.ready.empty()?"no producer-declared pending obligation with all prerequisites observed":"historical frontier only; fresh proof still required";
    return f;
}
Text frontier_json(const Frontier& f){
    Text json="{";
    text_field(json,"status",view(f.status));text_field(json,"detail",view(f.detail));
    raw_field(json,"recordedCandidate",view(f.candidate));text_array_field(json,"ready",f.ready);
    text_array_field(json,"refused",f.refused);raw_field(json,"blocked",view(f.blocked));json.push_back('}');return json;
}
void frontier_text(Text& out,const Frontier& f){
    line(out,"frontier: ",view(f.status));line(out,"frontier detail: ",view(f.detail));
    if(f.candidate!="null")line(out,"recorded candidate: ",view(f.candidate));
    for(const auto& id:f.ready)line(out,"ready pending: ",view(id));
    for(const auto& id:f.refused)line(out,"refused: ",view(id));
    if(f.blocked!="[]")line(out,"blocked: ",view(f.blocked));
}

// CXC associates its pending provider with input[0] and collection attempt
// with input[1]. Never interpret diagnostic prose as a proof or rule.
Text grouped_source_frontier(const HistoricalReceipt& r){
    const auto& d=r.doc();const auto summary=get(d,get(d,r.root(),"safety"),"summary");
    auto absent=[&](const char* why){
        Text json="{";
        text_field(json,"status","unavailable");text_field(json,"reason",View(why));
        json.push_back('}');return json;
    };
    const auto pending=get(d,summary,"groupedExpectedDiagnosticCollectionProviderPending");
    if(pending==missing)return absent("source collection not recorded");
    bool provider_pending=false,attempted=false,checked=false,demand=false;
    std::uint64_t lowered=0,functions=0,returns=0,errors=0,values=0,pending_rows=0;
    if(!d.boolean(pending,provider_pending))return absent("invalid recorded source collection");
    if(!provider_pending)return absent("provider-pending source collection not recorded");
    if(r.sources.size()!=2||r.status!="pending"||r.scoped_recorded||
       !d.boolean(get(d,summary,"groupedExpectedDiagnosticCollectionCallerAttempted"),attempted)||!attempted||
       !d.boolean(get(d,summary,"groupedExpectedDiagnosticCollectionCallerSourceChecked"),checked)||
       !d.unsigned_integer(get(d,summary,"groupedExpectedDiagnosticCollectionLoweredUnits"),lowered)||lowered!=0||
       !d.text_is(get(d,summary,"groupedExpectedProviderSourceStatus"),"verified-pending")||
       d.kind(get(d,summary,"groupedExpectedProviderSourceFailure"))!=Kind::null_value||
       !d.boolean(get(d,summary,"groupedExpectedProviderSourceDemandObserved"),demand)||!demand||
       !d.unsigned_integer(get(d,summary,"groupedExpectedProviderSourceFunctions"),functions)||functions==0||
       !d.unsigned_integer(get(d,summary,"groupedExpectedProviderSourceReturns"),returns)||returns!=functions||
       !d.unsigned_integer(get(d,summary,"groupedExpectedProviderSourceErrors"),errors)||errors>returns||
       !d.unsigned_integer(get(d,summary,"groupedExpectedProviderSourceValues"),values)||values!=returns-errors||
       !d.unsigned_integer(get(d,summary,"groupedExpectedProviderSourcePendingRows"),pending_rows)||pending_rows==0)
        return absent("invalid or unsupported recorded source collection");
    const auto rows=get(d,r.root(),"diagnostics");
    std::uint64_t first_count=0,second_count=0,other_count=0;
    Node first=missing,second=missing,other=missing;
    for(std::size_t i=0;i<d.size(rows);++i){
        const auto row=d.child(rows,i),path=get(d,row,"source");
        if(d.text_is(path,view(r.sources[0]))){++first_count;if(first==missing)first=row;}
        else if(d.text_is(path,view(r.sources[1]))){++second_count;if(second==missing)second=row;}
        else {++other_count;if(other==missing)other=row;}
    }
    Text json="{";
    text_field(json,"status","source-only-pending");
    uint_field(json,"loweredUnits",lowered);
    Text provider="{";
    text_field(provider,"source",view(r.sources[0]));text_field(provider,"disposition","verified-pending");
    uint_field(provider,"functions",functions);uint_field(provider,"returns",returns);
    uint_field(provider,"errorReturns",errors);uint_field(provider,"valueReturns",values);
    uint_field(provider,"pendingRows",pending_rows);uint_field(provider,"diagnosticCount",first_count);
    raw_value(provider,"firstDiagnostic",d,first);provider.push_back('}');
    raw_field(json,"provider",view(provider));
    Text caller="{";
    text_field(caller,"source",view(r.sources[1]));
    text_field(caller,"disposition",checked?"source-checked-pending":"source-attempted-incomplete");
    uint_field(caller,"diagnosticCount",second_count);
    raw_value(caller,"firstDiagnostic",d,second);caller.push_back('}');
    raw_field(json,"caller",view(caller));
    uint_field(json,"otherDiagnosticCount",other_count);
    raw_value(json,"firstOtherDiagnostic",d,other);
    text_field(json,"physicalGate","not-run");
    text_field(json,"detail","recorded source diagnostics only; physical, ABI, initialization and full Program proof still require fresh gates");
    json.push_back('}');return json;
}

void rules_text(Text& out,const HistoricalReceipt& r){
    const auto& d=r.doc();const auto g=graph(r);
    if(g==missing){out+="rule graph: unavailable (not recorded)\n";return;}
    field_line(out,"rule graph: ",d,g,"schema");
    std::uint64_t revision=0;if(d.unsigned_integer(get(d,g,"registryRevision"),revision)){
        out+="registry revision: ";number(out,revision);out.push_back('\n');
    }
    const auto rows=get(d,g,"rules");
    for(std::size_t i=0;i<d.size(rows);++i){
        const auto row=d.child(rows,i);
        out+="rule: ";safe_append(out,view(field(d,row,"id")));out.push_back(' ');
        safe_append(out,view(field(d,row,"implementation")));out.push_back('\n');
        for(const auto* name:{"prerequisites","requirements","invalidatedBy","diagnostics"}){
            out+="  ";out+=name;out+=": ";safe_append(out,d.raw(get(d,row,name)));out.push_back('\n');
        }
    }
    const auto categories=get(d,g,"diagnosticCategories");
    for(std::size_t i=0;i<d.size(categories);++i)line(out,"diagnostic category: ",d.raw(d.child(categories,i)));
}
struct Comparison {
    bool comparable=false;
    Text reason,transitions="[]",lines;
};
Comparison compare(const HistoricalReceipt& old,const HistoricalReceipt& now){
    Comparison c;c.comparable=comparable_historical_receipts(old,now,c.reason);
    if(!c.comparable)return c;
    const auto& a=old.doc();const auto& b=now.doc();
    const auto ao=obligations(old),bo=obligations(now);Text rows="[";
    for(std::size_t i=0;i<a.size(ao);++i){
        const auto x=a.child(ao,i);const auto id=field(a,x,"id");
        const auto y=find_id(b,bo,view(id));
        if(y==missing){c.comparable=false;c.reason="recorded obligation identity differs";return c;}
        const auto before=field(a,x,"state"),after=field(b,y,"state");
        const auto old_reason=field(a,x,"reason"),new_reason=field(b,y,"reason");
        Text row="{";text_field(row,"id",view(id));text_field(row,"previousState",view(before));text_field(row,"currentState",view(after));
        raw_value(row,"previousReason",a,get(a,x,"reason"));raw_value(row,"currentReason",b,get(b,y,"reason"));
        bool_field(row,"changed",before!=after||old_reason!=new_reason);row.push_back('}');raw_row(rows,view(row));
        c.lines+="transition: ";safe_append(c.lines,view(id));c.lines.push_back(' ');
        safe_append(c.lines,view(before));c.lines+=" -> ";safe_append(c.lines,view(after));
        if(!old_reason.empty()||!new_reason.empty()){
            c.lines+=" reason: ";safe_append(c.lines,view(old_reason));c.lines+=" -> ";safe_append(c.lines,view(new_reason));
        }
        c.lines.push_back('\n');
    }
    rows.push_back(']');c.transitions=std::move(rows);return c;
}
Text envelope(const CommandRequest& q,const char* status,int exit){
    Text json="{";
    text_field(json,"schema","cx.strict.view.v2");text_field(json,"view",view(q.operation));
    text_field(json,"status",View(status));int_field(json,"exitCode",exit);
    bool_field(json,"historical",true);bool_field(json,"currentProof",false);
    bool_field(json,"fullStrict",false);bool_field(json,"finalAdmission",false);
    uint_field(json,"compilerActions",0);uint_field(json,"discoveryActions",0);uint_field(json,"targetActions",0);
    bool_field(json,"nextRequested",q.next);return json;
}
Text human_header(const CommandRequest& q,const char* status,int exit){
    Text out="strict ";safe_append(out,view(q.operation));out+=": historical evidence (not a current check)\n";
    out+="view status: ";out+=status;out+=" (exit ";signed_number(out,exit);out+=")\n";
    out+="historical=true\ncurrentProof=false\nfullStrict=false\nfinalAdmission=false\ncompilerActions=0\ndiscoveryActions=0\ntargetActions=0\n";
    return out;
}
int output(Text& value,int code){return console::out(value,'\n')?code:2;}
}
int historical_view_error(const CommandRequest& q,const Text& reason){
    Text out=q.json?envelope(q,"invalid",2):human_header(q,"invalid",2);
    if(q.json){text_field(out,"reason",view(reason));out.push_back('}');}
    else line(out,"reason: ",view(reason));
    return output(out,2);
}
int historical_view(const CommandRequest& q){
    try {
        if(!historical_operation(q.operation)||q.receipts.size()!=(q.operation==compare_name?2u:1u)||
           !q.sources.empty()||!q.compiler.empty()||!q.output.empty()||!q.includes.empty()||q.no_exceptions||q.edition!="23"||
           (q.next&&(q.operation!=inspect_name||q.json)))
            return historical_view_error(q,"invalid historical view arguments");
        HistoricalReceipt first;Text reason;
        if(!read_historical_receipt(q.receipts[0],first,reason))return historical_view_error(q,reason);
        if(q.operation==compare_name){
            HistoricalReceipt second;
            if(!read_historical_receipt(q.receipts[1],second,reason))return historical_view_error(q,reason);
            const auto comparison=compare(first,second);
            const int code=comparison.comparable?3:2;const char* status=comparison.comparable?"historical":"incomparable";
            Text out=q.json?envelope(q,status,code):human_header(q,status,code);
            if(q.json){
                bool_field(out,"comparable",comparison.comparable);text_field(out,"comparisonReason",view(comparison.reason));
                raw_field(out,"previous",view(projection(first)));raw_field(out,"current",view(projection(second)));
                raw_field(out,"transitions",view(comparison.transitions));out.push_back('}');
            }else{
                out+="comparison, not a proof\n";line(out,"comparison reason: ",view(comparison.reason));
                out+="previous:\n";task_text(out,first);out+="current:\n";task_text(out,second);
                out+=comparison.lines;
            }
            return output(out,code);
        }
        Text out=q.json?envelope(q,"historical",3):human_header(q,"historical",3);
        if(q.json){
            raw_field(out,"receipt",view(projection(first)));
            bool_field(out,"graphAvailable",graph(first)!=missing);
            if(q.operation==rules_name)raw_value(out,"ruleGraph",first.doc(),graph(first));
            else {
                raw_field(out,"frontier",view(frontier_json(frontier(first))));
                if(first.schema=="cx.strict.group-task.v1")
                    raw_field(out,"groupedSourceFrontier",view(grouped_source_frontier(first)));
            }
            out.push_back('}');
        }else{
            task_text(out,first);
            if(q.operation==rules_name)rules_text(out,first);
            else if(q.next){
                frontier_text(out,frontier(first));
                if(first.schema=="cx.strict.group-task.v1")
                    line(out,"grouped source frontier: ",view(grouped_source_frontier(first)));
            }
            else out+=graph(first)==missing?"rule graph: unavailable (not recorded)\n":"rule graph: recorded historical metadata\n";
        }
        return output(out,3);
    }catch(const std::exception&){
        return historical_view_error(q,"invalid or unavailable historical receipt");
    }
}
} // namespace cx::formal
