// SPDX-License-Identifier: Apache-2.0
#include "formal_inventory.hpp"
#include "formal_historical_receipt.hpp"
#include "console_bytes.hpp"
#include <exception>

namespace cx::formal {
namespace {
using formal_json::Document;
using formal_json::Kind;
using formal_json::Node;
constexpr std::size_t row_limit=4096, file_limit=4*1024*1024;
Node field(const Document& d,Node n,const char* key){return d.field(n,View(key));}
bool kind(const Document& d,Node n,Kind k){return d.kind(n)==k;}
bool eq(const Document& d,Node n,const char* k,const Text& value){return d.text_is(field(d,n,k),view(value));}
bool flag(const Document& d,Node n,const char* k,bool expected){
    bool value=false;return d.boolean(field(d,n,k),value)&&value==expected;
}
bool uint(const Document& d,Node n,const char* k,std::uint64_t& value){return d.unsigned_integer(field(d,n,k),value);}
bool count(const Document& d,Node n,const char* k,std::uint64_t expected){
    std::uint64_t v=0;return uint(d,n,k,v)&&v==expected;
}
bool positive(const Document& d,Node n,const char* k){std::uint64_t v=0;return uint(d,n,k,v)&&v>0;}
bool fail(Text& reason,const char* message){reason=message;return false;}
bool safe(View value,std::size_t maximum,bool empty=false){
    if(value.size()>maximum||(!empty&&value.empty()))return false;
    for(std::size_t i=0;i<value.size();++i){
        const auto c=static_cast<unsigned char>(value.data()[i]);if(c<32||c==127)return false;
    }
    return true;
}
bool text(const Document& d,Node n,const char* k,Text& value,std::size_t maximum=4095,bool empty=false){
    return d.string(field(d,n,k),value)&&safe(view(value),maximum,empty);
}
bool prefix(View value,View start){
    if(value.size()<start.size())return false;
    for(std::size_t i=0;i<start.size();++i)if(value.data()[i]!=start.data()[i])return false;
    return true;
}
bool ends(View value,View end){
    return value.size()>=end.size()&&prefix(View(value.data()+value.size()-end.size(),end.size()),end);
}
bool path(const Text& value,bool absolute){
    if(!safe(view(value),4095)||absolute!=(value.front()=='/'))return false;
    if(value=="/")return absolute;
    std::size_t start=absolute?1:0;
    for(std::size_t i=start;i<=value.size();++i){
        if(i<value.size()&&value[i]!='/')continue;
        const auto n=i-start;
        if(!n||(n==1&&value[start]=='.')||(n==2&&value[start]=='.'&&value[start+1]=='.'))return false;
        start=i+1;
    }
    return true;
}
bool path_field(const Document& d,Node n,const char* key,Text& value,bool absolute=true){
    return text(d,n,key,value)&&path(value,absolute);
}
bool under(const Text& root,const Text& value){
    return value.size()>root.size()&&prefix(view(value),view(root))&&value[root.size()]=='/';
}
Text join(const Text& root,const Text& relative){return root+"/"+relative;}
bool contains(const Texts& rows,const Text& value){for(const auto& x:rows)if(x==value)return true;return false;}
bool less(const Text& a,const Text& b){
    const auto n=a.size()<b.size()?a.size():b.size();
    for(std::size_t i=0;i<n;++i){
        const auto x=static_cast<unsigned char>(a[i]),y=static_cast<unsigned char>(b[i]);
        if(x!=y)return x<y;
    }
    return a.size()<b.size();
}
// Concrete counted text index. Bounded merge passes, no generic SDK sort
// facade or file digest. Actual string bytes are the equality relation.
std::size_t distinct(Texts& rows){
    const auto n=rows.size();if(n<2)return n;
    Texts scratch;scratch.reserve(n);
    for(std::size_t i=0;i<n;++i)scratch.push_back(Text{});
    Texts* from=&rows;Texts* to=&scratch;
    for(std::size_t width=1;width<n;width*=2){
        for(std::size_t start=0;start<n;start+=2*width){
            const auto mid=start+width<n?start+width:n;
            const auto end=mid+width<n?mid+width:n;
            std::size_t a=start,b=mid;
            for(std::size_t k=start;k<end;++k){
                if(b==end||(a<mid&&!less((*from)[b],(*from)[a]))) (*to)[k]=std::move((*from)[a++]);
                else (*to)[k]=std::move((*from)[b++]);
            }
        }
        auto* old=from;from=to;to=old;
    }
    if(from!=&rows)rows=std::move(scratch);
    std::size_t unique=1;
    for(std::size_t i=1;i<n;++i)if(rows[i]!=rows[i-1])++unique;
    return unique;
}
struct Counter {
    Texts labels;
    std::vector<std::uint64_t> values;
    bool add(const Text& name){
        for(std::size_t i=0;i<labels.size();++i)if(labels[i]==name){++values[i];return true;}
        if(labels.size()==256)return false;
        labels.push_back(name);values.push_back(1);return true;
    }
    std::uint64_t get(const Text& name)const{
        for(std::size_t i=0;i<labels.size();++i)if(labels[i]==name)return values[i];
        return 0;
    }
    bool matches(const Document& d,Node object)const{
        if(!kind(d,object,Kind::object)||d.size(object)!=labels.size())return false;
        for(std::size_t i=0;i<labels.size();++i){
            std::uint64_t value=0;if(!d.unsigned_integer(d.field(object,view(labels[i])),value)||value!=values[i])return false;
        }
        return true;
    }
    Text json()const{
        Text out="{";
        for(std::size_t i=0;i<labels.size();++i){
            if(i)out.push_back(',');quote(out,view(labels[i]));out.push_back(':');number(out,values[i]);
        }
        out.push_back('}');return out;
    }
    void lines(Text& out,const char* prefix_text)const{
        for(std::size_t i=0;i<labels.size();++i){
            out+=prefix_text;out+=labels[i];out+=": ";number(out,values[i]);out.push_back('\n');
        }
    }
};
struct Authority {
    Text source_root,canonical_root,object_root,dependency_root,graph;
};
bool authority(const Document& d,Node a,bool cxc,Authority& out){
    Text source_set,canonical_set,makefile,build;
    if(cxc){
        return kind(d,a,Kind::object)&&d.size(a)==10&&
            path_field(d,a,"configuredSourceRoot",out.source_root)&&path_field(d,a,"canonicalSourceRoot",out.canonical_root)&&
            path_field(d,a,"objectDirectory",out.object_root)&&path_field(d,a,"dependencyDirectory",out.dependency_root)&&
            out.dependency_root==join(out.object_root,".d")&&
            path_field(d,a,"sourceSet",out.graph)&&out.graph==join(out.source_root,"frontend_source_sets.mk")&&positive(d,a,"sourceSetBytes")&&
            path_field(d,a,"canonicalSourceSet",canonical_set)&&canonical_set==join(out.canonical_root,"frontend_source_sets.mk")&&positive(d,a,"canonicalSourceSetBytes")&&
            path_field(d,a,"targetMakefile",makefile)&&makefile==join(out.source_root,"Makefile")&&positive(d,a,"targetMakefileBytes");
    }
    std::uint64_t all=0,reachable=0;
    return kind(d,a,Kind::object)&&d.size(a)==7&&path_field(d,a,"historicalSourceRoot",out.source_root)&&
        path_field(d,a,"historicalBuildRoot",out.object_root)&&path_field(d,a,"configuredNinja",out.graph)&&
        out.graph==join(out.object_root,"build.ninja")&&positive(d,a,"configuredNinjaBytes")&&eq(d,a,"rootTarget","cx")&&
        uint(d,a,"recordedEdges",all)&&uint(d,a,"reachableEdges",reachable)&&all>0&&all<=65536&&reachable>0&&reachable<=all;
}
bool recorded_compiler_context(const Document& d,Node context,const Text& category){
    Text rule,config;
    const auto fields=field(d,context,"recordedFields");
    if(!kind(d,context,Kind::object)||d.size(context)!=3||!flag(d,context,"proofContextKnown",false)||
       !text(d,context,"recordedRule",rule,256)||!kind(d,fields,Kind::object)||d.size(fields)<1||d.size(fields)>4||
       !text(d,fields,"CONFIG",config,128))return false;
    unsigned seen=1;
    for(const auto* key:{"FLAGS","DEFINES","INCLUDES"}){
        const auto n=field(d,fields,key);
        if(n==formal_json::missing)continue;
        Text value;if(!text(d,fields,key,value,16384,true))return false;++seen;
    }
    if(seen!=d.size(fields))return false;
    for(const auto* family:{"CXX_COMPILER__","C_COMPILER__","CUDA_COMPILER__","ASM_COMPILER__","OBJC_COMPILER__","OBJCXX_COMPILER__"}){
        const Text base=Text(family)+category;
        if(rule==base+"_"+config||rule==base+"_unscanned_"+config||rule==base+"_scanned_"+config)return true;
    }
    return false;
}
struct Inventory {
    Counter classifications,categories;
    Texts ids,outputs,project_sources;
    std::uint64_t uncovered=0,unknown=0,declared=0,custom=0,unique_sources=0;
};
bool action(const Document& d,Node row,bool cxc,const Authority& a,Inventory& stats){
    Text id,source,output,category,classification,coverage,dependency;
    const auto context=field(d,row,"context");
    if(!kind(d,row,Kind::object)||d.size(row)!=(cxc?13u:9u)||
       !text(d,row,"id",id)||!path(id,false)||!eq(d,row,"target",cxc?"cxc":"cx")||
       !text(d,row,"category",category,128)||!text(d,row,"classification",classification,64)||
       !path_field(d,row,"source",source)||!path_field(d,row,"output",output)||
       !text(d,row,"coverage",coverage,64))return false;
    if(cxc){
        if(!prefix(view(id),"cxc/"))return false;
        const Text role=id.substr(4);
        if(!path(role,false)||output!=join(a.object_root,role+".o")||
           !path_field(d,row,"dependency",dependency)||dependency!=join(a.dependency_root,role+".d")||
           !positive(d,row,"sourceBytesObserved")||!positive(d,row,"objectBytesObserved")||!positive(d,row,"dependencyBytesObserved")||
           !eq(d,row,"actionState","configured-object-and-dependency-observed")||classification!="project-source"||coverage!="uncovered-action"||
           !kind(d,context,Kind::object)||d.size(context)!=3||!eq(d,context,"configuration","configured-maintenance")||
           !flag(d,context,"compilerFlagsKnown",false)||!flag(d,context,"proofContextKnown",false))return false;
        if(role=="entry/cxc"){if(category!="entry"||source!=join(a.source_root,"cxc.cpp"))return false;}
        else if(role=="entry/cxc_native"){if(category!="entry"||source!=join(a.source_root,"cppgm.cpp"))return false;}
        else if(category!="engine"||prefix(view(role),"entry/")||source!=join(a.source_root,"src/"+role+".cpp"))return false;
    }else{
        if(!prefix(view(id),"cx/"))return false;
        const Text relative=id.substr(3),marker="CMakeFiles/"+category+".dir/";
        const auto at=relative.find(marker);
        if(!path(relative,false)||output!=join(a.object_root,relative)||
           at==Text::npos||(at!=0&&relative[at-1]!='/')||!eq(d,row,"actionState","historical-configured")||
           !recorded_compiler_context(d,context,category))return false;
        Text expected="unknown";
        if(ends(view(output),".gch")&&under(a.object_root,source))expected="generated-pch";
        else if(under(a.source_root,source)){
            const Text rest=source.substr(a.source_root.size()+1);
            const auto split=rest.find('/');const Text part=rest.substr(0,split);
            expected=part=="third_party"?"third-party":part=="tests"?"test":part=="examples"?"example":"project-source";
        }
        if(classification!=expected||coverage!=(classification=="project-source"?"uncovered-action":"unknown"))return false;
    }
    stats.ids.push_back(std::move(id));stats.outputs.push_back(std::move(output));
    if(classification=="project-source")stats.project_sources.push_back(std::move(source));
    if(coverage=="uncovered-action")++stats.uncovered;else ++stats.unknown;
    return stats.classifications.add(classification)&&stats.categories.add(category);
}
bool declared(const Document& d,Node rows,bool cxc,const Authority& a,Inventory& stats){
    if(!kind(d,rows,Kind::array)||d.size(rows)>row_limit||(!cxc&&d.size(rows)))return false;
    for(std::size_t i=0;i<d.size(rows);++i){
        const auto row=d.child(rows,i);Text id,source;
        if(!kind(d,row,Kind::object)||d.size(row)!=8||!text(d,row,"id",id)||!prefix(view(id),"cxc/")||
           !path(id,false)||!eq(d,row,"target","cxc")||!eq(d,row,"category","engine")||
           !eq(d,row,"classification","project-source")||!path_field(d,row,"source",source)||
           source!=join(a.canonical_root,"src/"+id.substr(4)+".cpp")||!positive(d,row,"sourceBytesObserved")||
           !eq(d,row,"actionState","declared-unconfigured")||!eq(d,row,"coverage","unknown"))return false;
        stats.ids.push_back(std::move(id));++stats.declared;
    }
    return true;
}
bool custom(const Document& d,Node rows,bool cxc,const Authority& a,Inventory& stats){
    if(!kind(d,rows,Kind::array)||d.size(rows)>row_limit||(cxc&&d.size(rows)))return false;
    for(std::size_t i=0;i<d.size(rows);++i){
        const auto row=d.child(rows,i),aliases=field(d,row,"recordedOutputAliases"),first=field(d,row,"recordedFirstDependency");
        Text id,dependency;Texts raw_aliases,absolute_aliases;
        if(!kind(d,row,Kind::object)||d.size(row)!=7||!text(d,row,"id",id)||!path(id,false)||
           !prefix(view(id),"cx-custom/")||!eq(d,row,"target","cx")||!eq(d,row,"classification","unclassified-custom-command")||
           !eq(d,row,"recordedRule","CUSTOM_COMMAND")||!eq(d,row,"coverage","unknown")||
           !kind(d,aliases,Kind::array)||d.size(aliases)==0||d.size(aliases)>8)return false;
        if(!kind(d,first,Kind::null_value)){
            if(!d.string(first,dependency)||!safe(view(dependency),4095)||!path(dependency,dependency.front()=='/'))return false;
        }
        for(std::size_t j=0;j<d.size(aliases);++j){
            Text alias;if(!d.string(d.child(aliases,j),alias)||!safe(view(alias),4095)||!path(alias,alias.front()=='/')||
               contains(raw_aliases,alias))return false;
            if(j==0&&(alias.front()=='/'||id!="cx-custom/"+alias))return false;
            raw_aliases.push_back(alias);
            const Text absolute=alias.front()=='/'?alias:join(a.object_root,alias);
            if(!under(a.object_root,absolute))return false;
            if(!contains(absolute_aliases,absolute)){
                absolute_aliases.push_back(absolute);stats.outputs.push_back(absolute);
            }
        }
        stats.ids.push_back(std::move(id));++stats.custom;
    }
    return true;
}
bool subtools(const Document& d,Node root,const Inventory& stats,std::uint64_t canonical){
    const auto rows=field(d,root,"subtoolSourceSetCounts");
    if(!kind(d,rows,Kind::object)||d.size(rows)!=9)return false;
    for(const auto* name:{"abimangle","pptoken","posttoken","ppexpr","preproc","cppgm","lowiropt","lowir","lowir2native"}){
        const auto row=field(d,rows,name);std::uint64_t configured=0,declared_count=0;
        if(!kind(d,row,Kind::object)||d.size(row)!=2||!uint(d,row,"configured",configured)||
           !uint(d,row,"canonical",declared_count)||!configured||configured>row_limit||
           declared_count>row_limit||!declared_count)return false;
        if(Text(name)=="cppgm"&&(configured!=stats.categories.get("engine")||
           declared_count+stats.categories.get("entry")!=canonical))return false;
    }
    return true;
}
Text derived_counts(const Inventory& stats,std::uint64_t actions){
    Text out="{";
    uint_field(out,"compileActions",actions);uint_field(out,"distinctProjectSources",stats.unique_sources);
    raw_field(out,"classifications",view(stats.classifications.json()));raw_field(out,"targetCategories",view(stats.categories.json()));
    uint_field(out,"uncoveredSourceActions",stats.uncovered);uint_field(out,"unknownActionCoverage",stats.unknown);
    uint_field(out,"declaredUnconfigured",stats.declared);uint_field(out,"unclassifiedActions",stats.custom);
    uint_field(out,"unknownUnclassifiedCoverage",stats.custom);out.push_back('}');return out;
}
void number_line(Text& out,const char* label,std::uint64_t n){out+=label;number(out,n);out.push_back('\n');}
bool project(const Document& d,const Text& canonical,std::size_t bytes,Text& json,Text& human,Text& reason){
    const auto r=d.root();Text project_name,scope,target;Authority origin;
    if(!kind(d,r,Kind::object)||!eq(d,r,"schema","cx.strict.inventory-manifest.v1")||
       !eq(d,r,"producer","s40-development-configured-action-capture.v1")||
       !text(d,r,"project",project_name,16)||!text(d,r,"scopeKind",scope,40)||!text(d,r,"target",target,32))
        return fail(reason,"unknown inventory manifest schema or producer");
    const bool cxc=project_name=="CXC";
    if((cxc&&(scope!="configured-maintenance"||target!="cxc"))||(!cxc&&(project_name!="CX"||scope!="historical-configured"||target!="cx"))||
       d.size(r)!=(cxc?20u:18u)||!positive(d,r,"capturedUnixNs")||
       !flag(d,r,"currentFullProductComplete",false)||!flag(d,r,"configuredClosureComplete",true)||
       !flag(d,r,"currentProof",false)||!flag(d,r,"fullStrict",false)||!flag(d,r,"finalAdmission",false)||
       !kind(d,field(d,r,"typedProofDemandDenominator"),Kind::null_value)||
       !authority(d,field(d,r,"authority"),cxc,origin))return fail(reason,"invalid recorded inventory scope or authority");
    const auto notes=field(d,r,"notes");
    if(!kind(d,notes,Kind::array)||!d.size(notes)||d.size(notes)>16)return fail(reason,"invalid inventory notes");
    for(std::size_t i=0;i<d.size(notes);++i){
        Text note;if(!d.string(d.child(notes,i),note)||!safe(view(note),4096))return fail(reason,"invalid inventory note");
    }
    Inventory stats;
    const auto actions=field(d,r,"actions"),decl=field(d,r,"declaredUnconfigured"),custom_rows=field(d,r,"unclassifiedActions");
    if(!kind(d,actions,Kind::array)||!d.size(actions)||d.size(actions)>row_limit)return fail(reason,"invalid inventory action extent");
    for(std::size_t i=0;i<d.size(actions);++i)if(!action(d,d.child(actions,i),cxc,origin,stats))
        return fail(reason,"invalid inventory source/action/category identity");
    if(!declared(d,decl,cxc,origin,stats)||!custom(d,custom_rows,cxc,origin,stats))
        return fail(reason,"invalid declared or unclassified action provenance");
    if(distinct(stats.ids)!=stats.ids.size()||distinct(stats.outputs)!=stats.outputs.size())
        return fail(reason,"duplicate recorded inventory action or output");
    stats.unique_sources=distinct(stats.project_sources);
    const auto counts=field(d,r,"counts");
    if(!kind(d,counts,Kind::object)||d.size(counts)!=9||!count(d,counts,"compileActions",d.size(actions))||
       !count(d,counts,"distinctProjectSources",stats.unique_sources)||!count(d,counts,"uncoveredSourceActions",stats.uncovered)||
       !count(d,counts,"unknownActionCoverage",stats.unknown)||!count(d,counts,"declaredUnconfigured",stats.declared)||
       !count(d,counts,"unclassifiedActions",stats.custom)||!count(d,counts,"unknownUnclassifiedCoverage",stats.custom)||
       !stats.classifications.matches(d,field(d,counts,"classifications"))||!stats.categories.matches(d,field(d,counts,"targetCategories")))
        return fail(reason,"recorded inventory summary contradicts actual rows");
    const std::uint64_t canonical_actions=d.size(actions)+stats.declared;
    if(cxc&&(!count(d,r,"declaredCanonicalSourceActions",canonical_actions)||
       stats.categories.get("entry")!=2||!subtools(d,r,stats,canonical_actions)))
        return fail(reason,"invalid configured/canonical source-set reconciliation");
    if(!cxc){
        std::uint64_t reachable=0;
        if(!uint(d,field(d,r,"authority"),"reachableEdges",reachable)||reachable<d.size(actions)+stats.custom)
            return fail(reason,"historical action counts exceed recorded closure");
    }
    json="{";
    text_field(json,"manifest",view(canonical));text_field(json,"project",view(project_name));
    text_field(json,"scopeKind",view(scope));text_field(json,"target",view(target));uint_field(json,"inputBytes",bytes);
    raw_field(json,"capturedUnixNs",d.raw(field(d,r,"capturedUnixNs")));raw_field(json,"authority",d.raw(field(d,r,"authority")));
    bool_field(json,"configuredClosureComplete",true);bool_field(json,"currentFullProductComplete",false);
    raw_field(json,"counts",view(derived_counts(stats,d.size(actions))));
    raw_field(json,"declaredUnconfigured",d.raw(decl));raw_field(json,"unclassifiedActions",d.raw(custom_rows));
    raw_field(json,"typedProofDemandDenominator","null");
    if(cxc){uint_field(json,"declaredCanonicalSourceActions",canonical_actions);raw_field(json,"subtoolSourceSetCounts",d.raw(field(d,r,"subtoolSourceSetCounts")));}
    json.push_back('}');
    human="scope: "+project_name+" / "+scope+" / "+target+"\nmanifest: "+canonical+"\nauthority: "+origin.graph+"\n";
    number_line(human,"manifest bytes: ",bytes);number_line(human,"recorded compile actions: ",d.size(actions));
    number_line(human,"distinct project sources: ",stats.unique_sources);
    number_line(human,"uncovered source actions: ",stats.uncovered);number_line(human,"unknown compile-action coverage: ",stats.unknown);
    number_line(human,"declared unconfigured: ",stats.declared);number_line(human,"unclassified custom actions (unknown): ",stats.custom);
    stats.classifications.lines(human,"classification ");stats.categories.lines(human,"target category ");
    if(cxc){
        number_line(human,"canonical declared source actions: ",canonical_actions);
        human+="subtool source sets overlap; not summed\n";
    }else human+="historical configured compiler-rule denominator, not current full target graph\n";
    for(std::size_t i=0;i<d.size(decl);++i){
        Text id,source;(void)text(d,d.child(decl,i),"id",id);(void)text(d,d.child(decl,i),"source",source);
        human+="unconfigured: "+id+" "+source+"\n";
    }
    for(std::size_t i=0;i<d.size(custom_rows);++i){
        const auto row=d.child(custom_rows,i);Text id,dep;(void)text(d,row,"id",id);
        (void)d.string(field(d,row,"recordedFirstDependency"),dep);
        human+="unclassified: "+id;if(!dep.empty())human+=" "+dep;human+=" (unknown coverage)\n";
    }
    human+="typed proof demand denominator: unknown\ncurrentFullProductComplete=false\n";
    return true;
}
Text envelope(const char* status,int code){
    Text json="{";
    text_field(json,"schema","cx.strict.inventory.v1");text_field(json,"status",View(status));int_field(json,"exitCode",code);
    bool_field(json,"historical",true);bool_field(json,"currentProof",false);bool_field(json,"fullStrict",false);
    bool_field(json,"finalAdmission",false);uint_field(json,"compilerActions",0);uint_field(json,"discoveryActions",0);uint_field(json,"targetActions",0);
    raw_field(json,"typedProofDemandDenominator","null");return json;
}
Text header(const char* status,int code){
    Text out="strict inventory: recorded source/action denominators (not current proof)\nstatus: ";
    out+=status;out+=" (exit ";signed_number(out,code);out+=")\nhistorical=true\ncurrentProof=false\nfullStrict=false\nfinalAdmission=false\ncompilerActions=0\ndiscoveryActions=0\ntargetActions=0\ntyped proof demand denominator: unknown\n";
    return out;
}
}
int inventory_view_error(const CommandRequest& q,const Text& reason){
    Text out=q.json?envelope("invalid",2):header("invalid",2);
    if(q.json){text_field(out,"reason",view(reason));out.push_back('}');}
    else{out+="reason: ";out+=reason;out.push_back('\n');}
    (void)console::out(out,'\n');return 2;
}
int inventory_view(const CommandRequest& q){
    if(q.operation!=inventory_name||q.manifests.empty()||q.manifests.size()>inventory_manifest_limit||
       !q.sources.empty()||!q.receipts.empty()||!q.compiler.empty()||!q.output.empty()||!q.includes.empty()||q.next||q.no_exceptions||q.edition!="23")
        return inventory_view_error(q,"invalid inventory arguments");
    try {
        Texts paths;Text scopes="[",human=header("historical",3);
        for(const auto& input:q.manifests){
            Text canonical,raw,reason,json,description;
            if(!read_historical_input(input,canonical,raw,reason,file_limit))return inventory_view_error(q,reason);
            if(contains(paths,canonical))return inventory_view_error(q,"duplicate inventory manifest input");
            paths.push_back(canonical);
            Document d;
            if(!d.parse(view(raw)))return inventory_view_error(q,"malformed or ambiguous inventory JSON");
            if(!project(d,canonical,raw.size(),json,description,reason))return inventory_view_error(q,reason);
            raw_row(scopes,view(json));human+=description;
        }
        scopes.push_back(']');
        if(q.json){Text json=envelope("historical",3);raw_field(json,"scopes",view(scopes));json.push_back('}');return console::out(json,'\n')?3:2;}
        return console::out(human)?3:2;
    }catch(const std::exception&){return inventory_view_error(q,"inventory resource or parse failure");}
}
}
