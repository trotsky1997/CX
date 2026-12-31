// SPDX-License-Identifier: Apache-2.0
#include "native_api_service.hpp"
#include <iostream>
#if defined(CX_HAS_API_WORKER_CONTROL)
#define CX_CORE_PRELUDE_OMIT_PATH 1
#include "native_api_worker_launch.hpp"
#undef CX_CORE_PRELUDE_OMIT_PATH
#endif
#include "child.hpp"
#include "manifest.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#else
extern char** environ;
#endif

namespace cx {
namespace {
[[noreturn]] void service_error(const string& field,const string& detail){
    internal::Failure error("native-api-service",field+": "+detail);
    error.evidence={{"field",field},{"provider","cx-api"},{"operation","local-service"}};
    throw error;
}
bool identifier_start(unsigned char c){return c=='_'||(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
void environment_entry(const string& name,const string& value){
    if(name.empty()||!identifier_start(static_cast<unsigned char>(name[0])))
        service_error("native.api.environment","expected a portable nonempty environment name");
    for(unsigned char c:name)if(!identifier_start(c)&&(c<'0'||c>'9'))
        service_error("native.api.environment","environment names must use ASCII letters, digits and underscores");
    if(value.find('\0')!=string::npos)
        service_error("native.api.environment","environment values cannot contain NUL");
}
string environment_key(string key){
#ifdef _WIN32
    for(char& c:key)if(c>='a'&&c<='z')c=static_cast<char>(c-'a'+'A');
#endif
    return key;
}
void overlay(std::map<string,string>& target,const string& name,const string& value){
    const auto key=environment_key(name);
    for(auto it=target.begin();it!=target.end();++it)if(environment_key(it->first)==key){
        if(it->first==name){it->second=value;return;}
        target.erase(it);break;
    }
    target[name]=value;
}
bool loopback(const net::Endpoint& endpoint){
    const auto bytes=endpoint.address_bytes();
    if(endpoint.family()==net::AddressFamily::ipv4)return bytes[0]==std::byte{127};
    if(endpoint.scope_id()!=0||bytes[15]!=std::byte{1})return false;
    for(std::size_t i=0;i<15;++i)if(bytes[i]!=std::byte{})return false;
    return true;
}
void command_options(const Options& options){
    if(options.workspace||options.all_targets||!options.arg.empty())
        service_error("api","select one manifest native application with -p");
    if(options.watch)
        service_error("api","this entry is a single service run; use the existing cx run --watch entry for watching");
    if(!options.target_root.empty())
        service_error("api","local services require a matching local target without a cross runner");
    if(options.isolated)
        service_error("api","the ordinary isolated runner has no network; select the local service entry without isolation");
    if(!options.target.empty()){
        const auto target=machine(options.target),current=host();
        if(target.os!=current.os||target.arch!=current.arch)
            service_error("api","local services cannot execute a different target OS or architecture");
    }
}
std::map<string,string> inherited_environment(){
    std::map<string,string> result;
#ifdef _WIN32
    auto* block=GetEnvironmentStringsW();
    if(!block)service_error("api.environment","cannot read the inherited process environment");
    struct release {wchar_t* value;~release(){FreeEnvironmentStringsW(value);}} cleanup{block};
    for(auto* item=block;*item;){
        std::wstring row(item);item+=row.size()+1;
        // Windows drive-current-directory pseudo variables are retained by the
        // platform launcher and are not ordinary named application variables.
        if(row.front()==L'=')continue;
        const auto separator=row.find(L'=');if(separator==std::wstring::npos)continue;
        const auto name=Path(row.substr(0,separator)).u8string(),value=Path(row.substr(separator+1)).u8string();
        result[string(reinterpret_cast<const char*>(name.data()),name.size())]=
            string(reinterpret_cast<const char*>(value.data()),value.size());
    }
#else
    if(environ)for(char** item=environ;*item;++item){
        const string row(*item);const auto separator=row.find('=');
        if(separator!=string::npos&&separator!=0)result[row.substr(0,separator)]=row.substr(separator+1);
    }
#endif
    return result;
}
class CurrentDirectory {
    Path original_;
    bool changed_=false;
public:
    explicit CurrentDirectory(const string& selected):original_(fs::current_path()){
        if(selected.empty())return;
        const auto directory=fs::absolute(path(selected));
        if(!fs::is_directory(directory))service_error("--cwd","expected an existing project directory");
        fs::current_path(directory);changed_=true;
    }
    ~CurrentDirectory(){if(changed_){std::error_code ignored;fs::current_path(original_,ignored);}}
};
}

std::map<string,string> native_api_environment_configuration(const Json& environment){
    if(!environment.is_object())service_error("native.api.environment","expected a table of strings");
    std::map<string,string> result;
    for(const auto& [name,value]:environment.items()){
        if(!value.is_string())service_error("native.api.environment","expected string values");
        const auto text=value.get<string>();environment_entry(name,text);overlay(result,name,text);
    }
    return result;
}

NativeApiService native_api_service_plan(const Json& native,const Options& options){
    command_options(options);
    const auto configuration=native_api_configuration(native);
    if(configuration.is_null())service_error("native.api","an explicit app [native.api] table is required");
    NativeApiService result;
    result.operation=options.api_operation;
    result.configuration=configuration;
    result.tail=options.passthrough;
    const auto tail=native_api_cli_arguments(result.operation,options.api_arguments,options.passthrough);
    result.arguments=native_app_arguments(native,tail);
    std::vector<std::string_view> views;views.reserve(result.arguments.size());
    for(const auto& argument:result.arguments)views.push_back(argument);
    const auto request=api::parse_runner_arguments(views);
    if(!request)service_error("api.arguments",request.error().detail);
    result.request=*request;
    result.process_count = configuration.value("processCount", std::size_t{1});
    result.startup_timeout = std::chrono::milliseconds{configuration.value("startupTimeout", std::int64_t{5000})};
    result.shutdown_timeout = std::chrono::milliseconds{configuration.value("shutdownTimeout", std::int64_t{5000})};
    if (result.operation == "serve" && configuration.contains("proxyPort")) {
        if (request->options.protocol != http::ServerProtocol::http1)
            service_error("native.api.protocol", "the local worker proxy requires http1");
        const auto port = configuration.at("proxyPort").get<std::uint16_t>();
        const auto address = request->options.endpoint.address_bytes();
        result.proxy_endpoint = request->options.endpoint.family() == net::AddressFamily::ipv4
            ? net::Endpoint::from_ipv4({address[0],address[1],address[2],address[3]},port)
            : net::Endpoint::from_ipv6(address,port,request->options.endpoint.scope_id());
    }
    if (result.operation == "serve" && (result.process_count > 1 || result.proxy_endpoint) && request->options.endpoint.port() != 0)
        service_error("native.api.port", "independent managed workers require port = 0");
    if((result.operation=="serve"&&(request->emit_openapi||request->emit_openapi_client))||
       (result.operation=="openapi"&&request->emit_openapi_client)||
       (result.operation=="client"&&request->emit_openapi))
        service_error("api.operation","document-generation flags conflict with the selected operation");
    if(result.operation=="serve"&&!loopback(request->options.endpoint))
        service_error("native.api.host","cx api serve accepts only numeric 127.0.0.0/8 or ::1 loopback addresses");
    if(native.at("api").contains("environment")){
        result.environment=native_api_environment_configuration(native.at("api").at("environment"));
    }
    for(const auto& entry:options.api_environment){
        const auto equal=entry.find('=');
        if(equal==string::npos)service_error("--env","expected NAME=VALUE");
        const auto name=entry.substr(0,equal),value=entry.substr(equal+1);
        environment_entry(name,value);overlay(result.environment,name,value);
    }
    return result;
}

Options native_api_service_run_options(const Json& native,const Options& options){
    auto planning=options;
    if(options.api_service)planning.passthrough=options.api_service->tail;
    auto prepared=std::make_shared<NativeApiService>(native_api_service_plan(native,planning));
    auto result=options;result.passthrough=prepared->arguments;result.api_service=std::move(prepared);
    return result;
}

Json native_api_service_report(const NativeApiService& service){
    std::array<char,128> address{};
    const auto text=service.request.options.endpoint.format_into(address);
    Json names=Json::array();for(const auto& [name,value]:service.environment){(void)value;names.push_back(name);}
    const auto& options=service.request.options;
    const auto count = service.operation == "serve" ? service.process_count : std::size_t{1};
    const bool cooperative = count > 1 || service.proxy_endpoint.has_value();
    Json report = {{"format","cx-api-service/1"},{"operation",service.operation},
        {"requestedEndpoint",string(address.data(),text.written)},
        {"configuration",service.configuration},{"arguments",service.arguments},
        {"environmentNames",std::move(names)},{"processes",count},
        {"startupTimeout",service.startup_timeout.count()},{"shutdownTimeout",service.shutdown_timeout.count()},
        {"workers",options.workers},{"maxConnections",options.max_connections},
        {"ioTimeout",options.io_timeout.count()},{"keepAliveRequests",options.max_requests_per_connection},
        {"shutdown",{{"provider",cooperative ? "cooperative-worker-group" : "application-runner"},{"signals",{"SIGINT","SIGTERM"}},
                     {"hooks","application lifespan and runner callbacks"},{"hardDeadlineEnforced",cooperative}}}};
    if (service.proxy_endpoint) {
        const auto proxy = service.proxy_endpoint->format_into(address);
        report["proxyRequestedEndpoint"] = string(address.data(),proxy.written);
    }
    return report;
}

std::map<string,string> native_api_service_environment(const NativeApiService& service,
                                                       std::map<string,string> inherited){
    for(const auto& [name,value]:service.environment)overlay(inherited,name,value);
    return inherited;
}

int native_api_service_dispatch(const Json& native,const Options& options,const ApiServiceDispatch& next){
    if(!next)service_error("api.dispatch","missing native dispatcher");
    auto prepared=std::make_shared<NativeApiService>(native_api_service_plan(native,options));
    auto selected=options;selected.command="run";selected.execution_mode="compile";
    selected.execution_mode_explicit=true;selected.require_native_api=true;selected.api_service=std::move(prepared);
    return next(selected);
}

int api_service_command(const Options& options,const ApiServiceDispatch& next){
    command_options(options);
    CurrentDirectory directory(options.api_directory);
    Project project(fs::current_path());
    const auto alias=options.selector.empty()?project.current:options.selector;
    if(!project.dirs.contains(alias))service_error("api.package","unknown selected workspace member");
    const auto declared=check_manifest(read_manifest(project.dirs.at(alias)),project.dirs.at(alias)/"cx.toml",false);
    const auto compiler=options.compiler.empty()?declared.value("toolchain",Json::object()).value("compiler",string{}):options.compiler;
    const auto target=options.target.empty()?(compiler=="msvc"?machine("windows-x64-msvc"):host()):machine(options.target);
    const auto current=host();
    if(target.os!=current.os||target.arch!=current.arch)
        service_error("api","the selected project's compiler target cannot serve on this local host");
    const auto configuration=project.package(alias,target,options.cpp,options.experiment,options.features);
    require_native_api_application(configuration);
    return native_api_service_dispatch(configuration.at("native"),options,next);
}

int api_service_command(const Options& options){
    return api_service_command(options,[](const Options& selected){return dispatch(selected);});
}

std::expected<api::WorkerPlan,api::WorkerPlanError>
native_api_service_worker(const Path& application,const NativeApiService& service,
                          const std::map<string,string>& complete_environment, const Path& cwd){
    api::WorkerProgram program;program.executable=u8(application);program.arguments=service.arguments;
    if (!cwd.empty()) program.working_directory = u8(fs::absolute(cwd));
    for(const auto& [name,value]:complete_environment)program.environment.push_back({name,value});
    return native_api_worker_plan(Json{{"kind","app"},{"api",service.configuration}},service.request,program,service.shutdown_timeout);
}

internal::ProcessResult native_api_service_process(const Path& application,const Path& program,
                                                   const Strings& arguments,const Path& cwd,
                                                   const Options& options,
                                                   const std::map<string,string>& base_environment, Json* worker_report){
    if(!options.api_service)service_error("api.launch","missing owning service configuration");
    auto environment=inherited_environment();
    for(const auto& [name,value]:base_environment)overlay(environment,name,value);
    environment=native_api_service_environment(*options.api_service,std::move(environment));
    for(const auto& argument:arguments)if(argument.find('\0')!=string::npos)
        service_error("api.launch","NUL in a process argument");
    if(options.api_service->operation=="serve"){
        const auto& service = *options.api_service;
        const bool managed = service.process_count > 1 || service.proxy_endpoint.has_value();
        const auto worker=native_api_service_worker(managed ? fs::absolute(application) : application, service, environment, cwd);
        if(!worker)service_error("api.worker",worker.error().detail);
        if (managed) {
#if defined(CX_HAS_API_WORKER_CONTROL)
            const auto group = api::launch_native_worker_group(*worker, "cxapi-" + nonce(),
                service.startup_timeout, std::chrono::seconds{options.timeout},
                [](std::size_t index, std::string_view endpoint) {
                    std::cerr << "CX API worker " << index << " ready at " << endpoint << '\n' << std::flush;
                }, service.proxy_endpoint, [](std::string_view endpoint) {
                    std::cerr << "CX API proxy ready at " << endpoint << '\n' << std::flush;
                });
            if (!group) service_error("api.worker", group.error());
            if (worker_report) *worker_report = group->report;
            if (!options.json) { std::cout << group->out; std::cerr << group->err; }
            return {group->status, group->out, group->err};
#else
            service_error("api.worker", "this host product was built without the local worker control component");
#endif
        }
        environment.clear();
        for(const auto& entry:worker->workers().front().program.environment)environment[entry.name]=entry.value;
    }
    // input=0 preserves the caller's stdin even for structured output, matching
    // the normal run_capture path. Environment values never enter argv/logs.
    return child::run(program,arguments,cwd,options.json,options.json?0:-1,&environment);
}
}
