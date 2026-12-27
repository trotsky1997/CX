// SPDX-License-Identifier: Apache-2.0
#include "formal_command.hpp"
#include "formal_evidence.hpp"
#include "formal_view.hpp"
#include "formal_inventory.hpp"
#include "console_bytes.hpp"
#include <cstdio>
#include <optional>
#include <exception>
#if !__STDC_HOSTED__
#include <cx/native_formal_process_linux.hpp>
#include <cx/native_platform_linux.hpp>
#include <cx/filesystem_path_native.hpp>
#endif

namespace cx::formal {
namespace {
struct Action {
    Text role;
    Texts argv;
    int exit_code=0,launch_result=0;
    unsigned phase=0;
    std::uint64_t elapsed=0;
    bool launched=false,timed=false;
};
struct Task {
    Text operation,compiler,directory,status="invalid",reason,sdk_root,sysroot;
    Texts sources;
    int exit_code=2;
    bool scoped=false,program_complete=false,has_program=false,established=false,no_exceptions=false,grouped_expected=false;
    Observation observation;
    Text safety,ownership;
    bool grouped()const{return operation==check_name&&sources.size()>1;}
    Diagnostics diagnostics;
    Action discovery[2],compiler_action;
    unsigned discovery_count=0;
    bool compile_attempted=false;
    explicit Task(const CommandRequest& q):operation(q.operation),compiler(q.compiler),
        directory(q.output),sources(q.sources),no_exceptions(q.no_exceptions){}
    void set(const char* s,int code){status=s;exit_code=code;if(code!=0)scoped=false;}
    Text file(const char* name)const{return directory+"/"+name;}
};
void action_json(Text& s,const Action& a) {
    s.push_back('{');text_field(s,"role",view(a.role));text_array_field(s,"argv",a.argv);
    if(a.launched)int_field(s,"exitCode",a.exit_code);else raw_field(s,"exitCode","null");
    if(a.timed)uint_field(s,"elapsedNs",a.elapsed);else raw_field(s,"elapsedNs","null");
    int_field(s,"launchResult",a.launch_result);uint_field(s,"phase",a.phase);s.push_back('}');
}
Text task_json(const Task& t) {
    Text s="{";
    text_field(s,"schema",t.grouped()?"cx.strict.group-task.v1":"cx.strict.task.v2");text_field(s,"operation",view(t.operation));
    if(t.grouped()){
        text_field(s,"groupScope",t.grouped_expected?grouped_expected_scope:"native-interprocedural-ownership-v1");
        if(t.no_exceptions)text_field(s,"exceptionProfile","no-language-eh");
    }
    text_field(s,"status",view(t.status));int_field(s,"exitCode",t.exit_code);
    text_field(s,"compiler",view(t.compiler));text_array_field(s,"sources",t.sources);
    text_field(s,"directory",view(t.directory));bool_field(s,"fullStrict",false);
    bool_field(s,"scopedStrictAccepted",t.scoped);bool_field(s,"finalAdmission",false);
    uint_field(s,"discoveryActions",t.discovery_count);key(s,"discovery");s.push_back('[');
    for(unsigned i=0;i<t.discovery_count;++i){if(i)s.push_back(',');action_json(s,t.discovery[i]);}s.push_back(']');
    uint_field(s,"compilerActions",t.compile_attempted&&t.compiler_action.launched?1:0);
    if(t.compile_attempted&&t.compiler_action.launched)int_field(s,"compilerExit",t.compiler_action.exit_code);
    else raw_field(s,"compilerExit","null");
    text_array_field(s,"argv",t.compiler_action.argv);
    if(t.compile_attempted){key(s,"compilerAction");action_json(s,t.compiler_action);}
    if(!t.sdk_root.empty()){text_field(s,"sdkRoot",view(t.sdk_root));text_field(s,"selectedSdk",view(t.sdk_root));text_field(s,"sysroot",view(t.sysroot));}
    key(s,"raw");s.push_back('{');
    if(t.established) {
        text_field(s,"versionStdout",view(t.file("version.stdout")));text_field(s,"versionStderr",view(t.file("version.stderr")));
        text_field(s,"sdkStdout",view(t.file("sdk.stdout")));text_field(s,"sdkStderr",view(t.file("sdk.stderr")));
        text_field(s,"compilerStdout",view(t.file("compiler.stdout")));text_field(s,"compilerStderr",view(t.file("compiler.stderr")));
        const bool observe=t.operation=="observe";
        text_field(s,"object",view(t.file(observe?"program.o":t.grouped()?"combined.obj":"source.obj")));
        if(observe)text_field(s,"program",view(t.file("program.json")));
        else if(t.grouped()){text_field(s,"safety",view(t.file("safety.jsonl")));text_field(s,"ownership",view(t.file("ownership.json")));}
        else {text_field(s,"safety",view(t.file("safety.jsonl")));text_field(s,"typed",view(t.file("typed.json")));
              text_field(s,"dependencies",view(t.file("dependencies.json")));text_field(s,"diagnostics",view(t.file("diagnostics.json")));}
    }
    s.push_back('}');
    if(!t.reason.empty())text_field(s,"reason",view(t.reason));
    if(t.has_program){raw_field(s,"formalProof",view(t.observation.proof));bool_field(s,"programComplete",t.program_complete);}
    if(!t.safety.empty())raw_field(s,"safety",view(t.safety));
    if(!t.ownership.empty())raw_field(s,"ownership",view(t.ownership));
    raw_field(s,"diagnostics",view(t.diagnostics.raw));s.push_back('}');return s;
}
int render(const Task& t,bool machine) {
    if(machine)return console::out(task_json(t),'\n')?t.exit_code:2;
    if(!console::out("strict: ",t.status," (exit ",integer_text(t.exit_code),")\n",
        "operation: ",t.operation,'\n',"compiler: ",t.compiler,'\n'))return 2;
    for(const auto& s:t.sources)if(!console::out("source: ",s,'\n'))return 2;
    if(!console::out("evidence: ",t.directory,'\n',"fullStrict=false\nscopedStrictAccepted=",
        t.scoped?"true":"false","\nfinalAdmission=false\n"))return 2;
    if(t.grouped()&&!console::out("scope: ",t.grouped_expected?grouped_expected_scope:"native-interprocedural-ownership-v1",'\n'))return 2;
    if(t.grouped()&&t.no_exceptions&&!console::out("exception profile: no-language-eh\n"))return 2;
    if(!t.reason.empty()&&!console::out("reason: ",t.reason,'\n'))return 2;
    if(t.has_program) {
        if(!console::out("scope: native.expected.normal-caller.v1\n"))return 2;
        for(const auto& x:t.observation.lines)if(!console::out("obligation: ",x,'\n'))return 2;
    }
    for(const auto& x:t.diagnostics.lines)if(!console::out("diagnostic: ",x,'\n'))return 2;
    return t.exit_code;
}
#if !__STDC_HOSTED__
constexpr std::size_t report_limit=32*1024*1024;
int physical(const Text& path,cx_fs_info& info) {
    return cx_fs_status(path.c_str(),path.size(),false,&info);
}
bool regular(const Text& path,cx_fs_info& info){return physical(path,info)==0&&info.type==CX_FS_REGULAR;}
bool same_file(const cx_fs_info& a,const cx_fs_info& b) {
    return a.type==b.type&&a.device==b.device&&a.inode==b.inode&&a.size==b.size&&
        a.modified_seconds==b.modified_seconds&&a.modified_nanoseconds==b.modified_nanoseconds;
}
bool absent(const Text& path){cx_fs_info i{};return physical(path,i)==2;}
std::optional<Text> canonical(const Text& path,bool directory) {
    if(path.empty()||path.find('\0')!=Text::npos)return {};
    char* data=nullptr;std::size_t size=0;
    if(cx_fs_canonical(path.c_str(),path.size(),&data,&size)!=0)return {};
    Text value(data,size);cx_fs_free(data);
    cx_fs_info i{};if(physical(value,i)!=0||i.type!=(directory?CX_FS_DIRECTORY:CX_FS_REGULAR))return {};
    return value;
}
std::optional<Text> new_directory(const Text& path) {
    if(path.empty()||path.find('\0')!=Text::npos||path.back()=='/')return {};
    const auto split=path.rfind('/');
    const auto name=split==Text::npos?path:path.substr(split+1);
    if(name.empty()||name=="."||name=="..")return {};
    const auto parent=canonical(split==Text::npos?Text("."):split==0?Text("/"):path.substr(0,split),true);
    if(!parent)return {};
    const auto result=*parent=="/"?*parent+name:*parent+"/"+name;
    if(!absent(result))return {};
    return result;
}
std::optional<Text> compiler_prefix(const Text& path) {
    if(path.size()<9||path.front()!='/'||View(path.data()+path.size()-8,8)!=View("/bin/cxc",8))return {};
    return path.substr(0,path.size()-8);
}
std::optional<Text> bounded_read(const Text& path,std::size_t maximum=report_limit) {
    cx_fs_info before{},after{};
    if(!regular(path,before)||before.size>maximum)return {};
    Text data;data.resize(static_cast<std::size_t>(before.size));
    auto* f=std::fopen(path.c_str(),"rb");if(!f)return {};
    const auto got=data.empty()?0:std::fread(data.data(),1,data.size(),f);
    const int extra=std::fgetc(f);const bool okay=got==data.size()&&extra==EOF&&!std::ferror(f);
    if(std::fclose(f)!=0||!okay||!regular(path,after)||!same_file(before,after))return {};
    return data;
}
bool exclusive_receipt(const Text& path,const Task& task) {
    Text data=task_json(task);data.push_back('\n');
    auto* f=std::fopen(path.c_str(),"wbx");if(!f)return false;
    const bool okay=std::fwrite(data.data(),1,data.size(),f)==data.size()&&std::fflush(f)==0&&!std::ferror(f);
    return std::fclose(f)==0&&okay;
}
std::optional<std::uint64_t> actual_object(const Text& path) {
    cx_fs_info before{},after{};if(!regular(path,before)||before.size<64||before.size>report_limit)return {};
    unsigned char h[64];auto* f=std::fopen(path.c_str(),"rb");if(!f)return {};
    const auto n=std::fread(h,1,64,f);const bool okay=!std::ferror(f);
    if(std::fclose(f)!=0||!okay||n!=64||!regular(path,after)||!same_file(before,after)||
       h[0]!=0x7f||h[1]!='E'||h[2]!='L'||h[3]!='F'||h[4]!=2||h[5]!=1||
       h[16]!=1||h[17]!=0||h[18]!=62||h[19]!=0)return {};
    return before.size;
}
using native::FormalCompilerCapture;
struct Execution {
    Task& task;
    native::FormalCompilerOutputDirectory capability;
    explicit Execution(Task& t):task(t){}
    bool create() {
        const auto& name=task.directory;
        return native::create_formal_compiler_output(name.c_str(),name.size()+1,capability)==0;
    }
    std::optional<int> run(const Texts& args,FormalCompilerCapture role,const char* name,bool compile) {
        std::vector<const char*> argv;std::vector<std::size_t> extents;
        for(const auto& arg:args){argv.push_back(arg.c_str());extents.push_back(arg.size()+1);}argv.push_back(nullptr);
        Action& action=compile?task.compiler_action:task.discovery[task.discovery_count++];
        if(compile)task.compile_attempted=true;
        action.role=name;action.argv=args;
        native::FormalCompilerLaunchStage phase{};unsigned long long before=0,after=0;
        const bool timed=native::read_monotonic_ns(before);
        int child=-1;
        const int launched=native::run_formal_compiler(argv.data(),extents.data(),args.size(),capability,role,child,phase);
        action.timed=timed&&native::read_monotonic_ns(after)&&after>=before;
        if(action.timed)action.elapsed=after-before;
        action.launched=launched==0;action.launch_result=launched;action.exit_code=child;action.phase=static_cast<unsigned>(phase);
        if(!action.launched)return {};
        return child;
    }
    bool publish(){return exclusive_receipt(task.file("receipt.json"),task);}
};
bool selected_sdk(Execution& run,const Text& compiler,const Text& prefix) {
    auto& t=run.task;
    const auto v=run.run({compiler,"--backend=native","--version","--json"},FormalCompilerCapture::version,"version",false);
    if(!v||*v!=0)return false;
    auto data=bounded_read(t.file("version.stdout"),1024*1024);Text version;
    if(!data||!version_report(view(*data),version))return false;
    const auto s=run.run({compiler,"sdk","inspect","--root",prefix,"--target","linux-x64","--json","--component","freestanding-runtime"},
        FormalCompilerCapture::sdk,"sdk",false);
    if(!s||*s!=0)return false;
    data=bounded_read(t.file("sdk.stdout"),1024*1024);cx_fs_info info{};
    if(!data||!regular(compiler,info)||!sdk_report(view(*data),prefix,compiler,version,info.size))return false;
    t.sdk_root=prefix;t.sysroot=prefix+"/sysroot";return true;
}
bool dependency_report(View raw,const Text& source,const Text& object,int edition,std::uint64_t bytes) {
    using formal_json::Document;using formal_json::Kind;using formal_json::Node;
    Document d;if(!d.parse(raw))return false;const auto r=d.root();
    const auto get=[&](Node n,const char* k){return d.field(n,View(k));};
    const auto eq=[&](Node n,const char* k,const Text& expected){Text value;return d.string(get(n,k),value)&&value==expected;};
    const auto count=[&](Node n,const char* k,std::uint64_t expected){std::uint64_t value=0;return d.unsigned_integer(get(n,k),value)&&value==expected;};
    const auto yes=[&](const char* k){bool b=false;return d.boolean(get(r,k),b)&&b;};
    if(!eq(r,"schema","cxc.native-tu-dependencies.v1")||!eq(r,"scope","native-tu-dependencies-v1")||
       !yes("accepted")||!yes("complete")||!eq(r,"target","linux-x64")||!count(r,"cxxEdition",edition)||
       !eq(r,"safety","strict")||!eq(r,"source",source)||!eq(r,"object",object)||!count(r,"objectBytes",bytes))return false;
    const auto rows=get(r,"inputs");if(d.kind(rows)!=Kind::array)return false;
    bool seen=false;
    for(std::size_t i=0;i<d.size(rows);++i) {
        const auto row=d.child(rows,i);Text path;cx_fs_info info{};
        if(!d.string(get(row,"path"),path)||path.empty()||path.front()!='/'||!regular(path,info)||
           !count(row,"device",info.device)||!count(row,"inode",info.inode)||!count(row,"bytes",info.size))return false;
        seen=seen||path==source;
    }
    return seen;
}
bool strict_evidence(Execution& run,const Text& source,int edition,int code) {
    auto& t=run.task;const auto object=t.file("source.obj");
    const auto raw=bounded_read(t.file("safety.jsonl"),1024*1024);
    const auto diagnostics=bounded_read(t.file("diagnostics.json"));
    const bool diag=diagnostics&&diagnostic_report(view(*diagnostics),source,code==0,t.diagnostics);
    if(!raw) {
        if(code!=0&&diag&&absent(object)){t.set("refused",1);return true;}
        return false;
    }
    SafetyEvidence safety;if(!safety_report(view(*raw),edition,safety))return false;
    t.safety=safety.raw;
    if(code!=0) {
        if(safety.accepted||!absent(object))return false;
        t.diagnostics=std::move(safety.diagnostics);t.set(safety.unsupported?"pending":"refused",safety.unsupported?3:1);return true;
    }
    const auto extent=actual_object(object);
    if(!extent||!diag||!safety.accepted||safety.object_bytes!=*extent)return false;
    const auto typed=bounded_read(t.file("typed.json"));
    if(!typed||!typed_report(view(*typed),source,edition))return false;
    const auto deps=bounded_read(t.file("dependencies.json"));
    if(!deps||!dependency_report(view(*deps),source,object,edition,*extent))return false;
    t.scoped=true;t.set("verified-scoped",0);return true;
}
bool strict_group_evidence(Execution& run,int edition,int code) {
    auto& t=run.task;const auto object=t.file("combined.obj"),ownership=t.file("ownership.json");
    const auto raw=bounded_read(t.file("safety.jsonl"),1024*1024);
    if(!raw)return false; // no inferred admission/refusal from stderr
    SafetyEvidence safety;
    if(!safety_report(view(*raw),edition,safety,t.no_exceptions&&edition==23&&t.sources.size()==2))return false;
    if(code!=0){
        if(safety.accepted||!absent(object)||!absent(ownership)||safety.diagnostics.lines.empty())return false;
        t.safety=safety.raw;t.diagnostics=std::move(safety.diagnostics);
        t.set(safety.unsupported?"pending":"refused",safety.unsupported?3:1);return true;
    }
    const auto extent=actual_object(object);
    if(!extent||!safety.accepted||safety.object_bytes!=*extent)return false;
    const auto facts=bounded_read(ownership,1024*1024);
    if(!facts)return false;
    const bool ownership_ok=safety.grouped_expected?
        grouped_expected_ownership_report(view(*facts),t.sources,edition,object,*extent,view(safety.raw)):
        ownership_report(view(*facts),t.sources,edition,object,*extent,view(safety.raw));
    if(!ownership_ok)return false;
    t.safety=safety.raw;t.ownership=*facts;t.grouped_expected=safety.grouped_expected;
    t.scoped=true;t.set("verified-scoped",0);return true;
}
#endif
} // namespace
int command(const CommandRequest& q) {
    if(q.operation==inventory_name)return inventory_view(q);
    if(historical_operation(q.operation))return historical_view(q);
    Task t(q);
#if __STDC_HOSTED__
    // Maintenance never falls back to host process execution.
    t.reason="strict requires the selected Native compiler process role";
    return render(t,q.json);
#else
    try {
        const bool observe=q.operation=="observe";
        const int edition=q.edition=="23"?23:q.edition=="26"?26:q.edition=="29"?29:0;
        if((!observe&&q.operation!=check_name)||(observe?q.sources.size()!=2:
           (q.sources.empty()||q.sources.size()>strict_group_source_limit))||!edition||
           (observe&&edition!=23)||(q.no_exceptions&&(observe||q.sources.size()<2))||q.includes.size()>32||q.next||!q.receipts.empty()||!q.manifests.empty()){t.reason="invalid strict operation, source count, or edition";return render(t,q.json);}
        const auto compiler=canonical(q.compiler,false);
        if(!compiler||*compiler!=q.compiler){t.reason="select the canonical installed PREFIX/bin/cxc";return render(t,q.json);}
        const auto prefix=compiler_prefix(*compiler);const auto dir=new_directory(q.output);
        if(!prefix){t.reason="select the canonical installed PREFIX/bin/cxc";return render(t,q.json);}
        Texts sources,includes;
        for(const auto& name:q.sources) {
            const auto p=canonical(name,false);if(!p){t.reason="source must be an existing local C++ file";return render(t,q.json);}
            for(const auto& prior:sources)if(prior==*p){t.reason="sources must be distinct";return render(t,q.json);}
            sources.push_back(*p);
        }
        for(const auto& name:q.includes) {
            const auto p=canonical(name,true);if(!p){t.reason="include must be an existing local directory";return render(t,q.json);}
            includes.push_back(*p);
        }
        if(!dir){t.reason="output directory must be new and have a canonical existing parent";return render(t,q.json);}
        t.sources=sources;t.directory=*dir;t.compiler=*compiler;
        Execution run(t);
        if(!run.create()){t.reason="cannot establish exclusive evidence directory";return render(t,q.json);}
        t.established=true;
        if(!selected_sdk(run,*compiler,*prefix))t.reason="selected CXC/SDK discovery did not match the Native capability";
        else {
            Texts args={*compiler,"--backend=native","--target=linux","--compile-device=cpu","-std=c++"+q.edition,
                "--sysroot="+t.sysroot,"--sdk-component=freestanding-runtime","-ffreestanding"};
            if(observe||q.no_exceptions)args.push_back("-fno-exceptions");
            args.push_back("-nostdinc");args.push_back("-nostdinc++");args.push_back("-O0");
            for(const auto& include:includes)args.push_back("-I"+include);
            if(observe){args.push_back("-flto=full");args.push_back("--emit-program-facts="+t.file("program.json"));}
            else if(t.grouped()){
                args.push_back("--strict");args.push_back("--strict-program");
                args.push_back("--safety-report="+t.file("safety.jsonl"));args.push_back("--ownership-facts="+t.file("ownership.json"));
            }else {args.push_back("--strict");args.push_back("-fcx-safety-report="+t.file("safety.jsonl"));
                args.push_back("--typed-facts="+t.file("typed.json"));args.push_back("--dependency-facts="+t.file("dependencies.json"));
                args.push_back("--diagnostic-facts="+t.file("diagnostics.json"));}
            args.push_back("-c");for(const auto& s:sources)args.push_back(s);
            args.push_back("-o");args.push_back(t.file(observe?"program.o":t.grouped()?"combined.obj":"source.obj"));
            const auto result=run.run(args,FormalCompilerCapture::compiler,"compiler",true);
            bool okay=false;
            if(result) {
                if(observe) {
                    if(*result==0&&actual_object(t.file("program.o"))) {
                        const auto report=bounded_read(t.file("program.json"));
                        if(report&&observation_report(view(*report),sources,t.observation)) {
                            t.has_program=true;t.program_complete=t.observation.complete;
                            t.set(t.observation.refused?"refused":"pending",t.observation.refused?1:3);okay=true;
                        }
                    }
                } else if(t.grouped())okay=strict_group_evidence(run,edition,*result);
                else okay=strict_evidence(run,sources.front(),edition,*result);
            }
            if(!okay){t.set("invalid",2);t.reason="compiler result or fresh scoped evidence is incomplete or inconsistent";}
        }
        if(!run.publish()){t.set("invalid",2);t.reason="cannot publish exclusive task receipt";}
        return render(t,q.json);
    } catch(const std::exception&) {
        t.set("invalid",2);t.reason="invalid or unavailable local strict input/evidence";
        if(t.established){try{(void)exclusive_receipt(t.file("receipt.json"),t);}catch(const std::exception&){}}
        return render(t,q.json);
    }
#endif
}
int entry(const std::vector<std::string>& args) {
    CommandRequest request;Text reason;
    const auto state=parse_arguments(args,request,reason);
    if(state==ParseState::help) {
        if(request.json){Text help="{";text_field(help,"schema","cx.strict.help.v2");text_field(help,"usage",view(help_text()));help.push_back('}');
            return console::out(help,'\n')?0:2;}
        return console::out(help_text())?0:2;
    }
    if(state==ParseState::invalid){if(request.operation==inventory_name)return inventory_view_error(request,reason);if(historical_operation(request.operation))return historical_view_error(request,reason);Task t(request);t.reason=reason;return render(t,request.json);}
    return command(request);
}
} // namespace cx::formal
