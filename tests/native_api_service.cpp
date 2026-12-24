// SPDX-License-Identifier: Apache-2.0
#include "../src/native_api_service.hpp"
#include "../src/manifest.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void expect(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
template<class Action> void rejected(Action action){
    try{action();}catch(const internal::Failure& error){
        expect(error.code=="native-api"||error.code=="native-api-service","API failures keep an API error category");
        return;
    }
    throw std::runtime_error("expected an API service argument/configuration failure");
}
Json application(){
    return {{"kind","app"},{"arguments",{"--port","9001","--workers","5"}},
        {"api",{{"host","127.0.0.1"},{"port",8080},{"workers",3},{"maxConnections",24},
            {"ioTimeout",600},{"keepAliveRequests",8},{"maxRequestBytes",1000},
            {"maxResponseBytes",2000},{"maxHeadBytes",4096},{"maxHeaderFields",30},
            {"listenBacklog",7},{"protocol","h2c"},
            {"environment",{{"SERVICE_NAME","manifest"},{"EMPTY_VALUE",""},{"PRIVATE_VALUE","not-reported-value"}}}}}};
}
Options arguments(){
    Options options;options.command="api";options.api_operation="serve";
    options.api_arguments={"--port","9002","--workers","4"};
    options.passthrough={"--port","0","--workers","2"};
    options.api_environment={"SERVICE_NAME=command line","EQUALS=a=b","EMPTY_VALUE="};
    return options;
}
void actual_configuration_and_precedence(){
    const auto options=arguments();const auto service=native_api_service_plan(application(),options);
    expect(service.request.options.endpoint.port()==0&&service.request.options.workers==2,
        "CLI tail wins over explicit service flags, native.arguments and native.api fields");
    expect(service.request.options.max_connections==24&&service.request.options.max_requests_per_connection==8,
        "actual runner consumes connection and keep-alive limits");
    expect(service.request.options.protocol==http::ServerProtocol::http2_prior_knowledge&&service.request.options.listen_backlog==7,
        "actual runner consumes protocol and listen backlog");
    expect(service.environment.at("SERVICE_NAME")=="command line"&&service.environment.at("EQUALS")=="a=b"&&service.environment.at("EMPTY_VALUE").empty(),
        "environment values preserve spaces, equals and empty values with CLI precedence");
    expect(service.arguments.back()=="2"&&service.tail==options.passthrough,"argv boundaries and original tail are owned");
    const auto report=native_api_service_report(service);
    expect(report.at("processes")==1&&report.at("workers")==2,"OS process count is distinct from request concurrency");
    expect(report.dump().find("not-reported-value")==string::npos&&report.dump().find("PRIVATE_VALUE")!=string::npos,
        "public report lists environment names without their values");
    expect(!report.at("shutdown").at("hardDeadlineEnforced").get<bool>(),"runner shutdown metadata does not claim a supervisor deadline");
    Json defaults={{"kind","app"},{"api",Json::object()}};Options plain;plain.command="api";
    const auto default_service=native_api_service_plan(defaults,plain);
    expect(default_service.request.options.endpoint.port()==8080&&default_service.request.options.workers==16,
        "an empty explicit table uses actual runner defaults");
}
void local_binding_and_mode_errors(){
    Options options;options.command="api";
    for(const char* host:{"0.0.0.0","::","192.0.2.5","localhost"}){
        auto native=application();native["api"]["host"]=host;rejected([&]{native_api_service_plan(native,options);});
    }
    for(const char* host:{"127.9.8.7","::1"}){
        auto native=application();native["api"]["host"]=host;
        expect(native_api_service_plan(native,options).operation=="serve","numeric IPv4 and IPv6 loopback are accepted without DNS");
    }
    auto local=application();options.passthrough={"--host","0.0.0.0"};
    rejected([&]{native_api_service_plan(local,options);});
    options.passthrough={"--openapi"};rejected([&]{native_api_service_plan(local,options);});
    options.passthrough.clear();options.api_operation="openapi";
    expect(native_api_service_plan(local,options).request.emit_openapi,"openapi uses the real application mode flag");
    options.api_operation="client";
    expect(native_api_service_plan(local,options).request.emit_openapi_client,"client uses the real application mode flag");
    options.passthrough={"--openapi"};rejected([&]{native_api_service_plan(local,options);});
    options.passthrough.clear();options.api_operation="serve";options.api_arguments={"--port","65536"};
    rejected([&]{native_api_service_plan(local,options);});
    options.api_arguments={"--workers","0"};rejected([&]{native_api_service_plan(local,options);});
    options.api_arguments={"--unknown","value"};rejected([&]{native_api_service_plan(local,options);});
    options.api_arguments.clear();options.workspace=true;rejected([&]{native_api_service_plan(local,options);});
    options.workspace=false;options.isolated=true;rejected([&]{native_api_service_plan(local,options);});
    options.isolated=false;options.arg="standalone.cpp";rejected([&]{native_api_service_plan(local,options);});
}
void child_environment_ownership_and_errors(){
    auto options=arguments();auto service=native_api_service_plan(application(),options);
    const std::map<string,string> inherited{{"INHERITED","kept"},{"SERVICE_NAME","parent"}};
    auto selected=native_api_service_environment(service,inherited);
    expect(selected.at("INHERITED")=="kept"&&selected.at("SERVICE_NAME")=="command line"&&inherited.at("SERVICE_NAME")=="parent",
        "owned child overlay preserves inherited values and does not mutate the supplied parent environment");
    for(const string& entry:Strings{"missing-separator","9INVALID=value","BAD-NAME=value",string("NAME=a\0b",8)}){
        options.api_environment={entry};rejected([&]{native_api_service_plan(application(),options);});
    }
    auto malformed=application();malformed["api"]["environment"]={{"NUMBER",7}};
    options.api_environment.clear();rejected([&]{native_api_service_plan(malformed,options);});
    malformed["api"]["environment"]={{"BAD=NAME","value"}};rejected([&]{native_api_service_plan(malformed,options);});
    options.api_environment={"Path=first","PATH=last"};service=native_api_service_plan(application(),options);
#ifdef _WIN32
    expect(!service.environment.contains("Path")&&service.environment.at("PATH")=="last","Windows overlays environment names case-insensitively");
#else
    expect(service.environment.at("Path")=="first"&&service.environment.at("PATH")=="last","POSIX preserves environment name case");
#endif
}
void real_worker_inputs_preserve_all_runner_limits(){
    const auto service=native_api_service_plan(application(),arguments());
    const auto environment=native_api_service_environment(service,{{"INHERITED","kept"}});
    const auto plan=native_api_service_worker(path("service application"),service,environment);
    expect(bool(plan),"the actual worker plan consumes the service's owning inputs");
    expect(plan->workers().size()==1,"a service starts one OS process even with multiple request workers");
    const auto& worker=plan->workers().front();
    expect(worker.program.executable=="service application"&&worker.program.arguments==service.arguments,
        "worker executable and argument boundaries are exact");
    expect(worker.server_options.max_in_flight==2&&worker.server_options.max_accepted==24,
        "server concurrency and acceptance budgets remain separate");
    expect(worker.server_options.connection.max_requests_per_connection==8&&worker.server_options.connection.body.max_decoded_bytes==1000&&
        worker.server_options.connection.max_response_bytes==2000&&worker.server_options.connection.head.max_head_bytes==4096&&
        worker.server_options.connection.head.max_fields==30,"worker plan retains actual HTTP limits");
    expect(worker.server_options.connection.protocol==http::ServerProtocol::http2_prior_knowledge,"worker plan retains the selected protocol");
    std::map<string,string> received;for(const auto& entry:worker.program.environment)received[entry.name]=entry.value;
    expect(received==environment,"worker owns the complete child environment rather than an argv shell assignment");
}
void process_count_and_deadline_configuration(){
    auto native = application();
    native["api"]["process-count"] = 2;
    native["api"]["startup-timeout"] = 12000;
    native["api"]["shutdown-timeout"] = 1700;
    auto options = arguments();
    const auto group = native_api_service_plan(native,options);
    expect(group.process_count == 2 && group.startup_timeout.count() == 12000 && group.shutdown_timeout.count() == 1700, "process and timeout fields reach the service");
    const auto report = native_api_service_report(group);
    expect(report.at("processes") == 2 && report.at("workers") == 2 && report.at("shutdown").at("hardDeadlineEnforced") == true, "group reports separate process and request concurrency");
    auto plan = native_api_service_worker(path("worker"),group,{},fs::current_path());
    expect(plan && plan->workers().size() == 2 && plan->shutdown_budget().count() == 1700, "group plan owns configured count and budget");
    expect(plan->workers()[0].program.working_directory == u8(fs::current_path()), "group retains launch directory");
    native["api"]["proxy-port"] = 0;
    rejected([&]{native_api_service_plan(native,options);});
    native["api"]["protocol"] = "http1";
    const auto proxied = native_api_service_plan(native,options);
    expect(proxied.proxy_endpoint.has_value() && proxied.proxy_endpoint->port() == 0, "proxy listener has an explicit local endpoint");
    expect(native_api_service_report(proxied).contains("proxyRequestedEndpoint"), "service report preserves the requested front endpoint");
    options.passthrough.clear();
    rejected([&]{native_api_service_plan(native,options);});
    options.api_operation = "openapi";
    const auto document = native_api_service_plan(native,options);
    expect(native_api_service_report(document).at("processes") == 1, "document export starts one application");
    options = arguments();
    native["api"]["process-count"] = 0;
    rejected([&]{native_api_service_plan(native,options);});
}
void normal_dispatch_is_called_once_and_retains_compile_options(){
    auto options=arguments();options.compiler="cxc";options.release=true;options.jobs=3;options.locked=true;
    int calls=0;
    const int status=native_api_service_dispatch(application(),options,[&](const Options& selected){
        ++calls;expect(selected.command=="run"&&selected.execution_mode=="compile"&&selected.execution_mode_explicit&&selected.require_native_api,
            "the explicit command enters the normal compiled native app path");
        expect(selected.compiler=="cxc"&&selected.release&&selected.jobs==3&&selected.locked,"existing build settings are retained");
        expect(selected.api_service&&selected.api_service->request.options.endpoint.port()==0,"dispatch owns the effective service plan");
        const auto launch=native_app_run_options(application(),selected);
        const auto repeated=native_app_run_options(application(),launch);
        expect(launch.passthrough==selected.api_service->arguments&&repeated.passthrough==launch.passthrough,
            "normal launcher consumes service argv once without repeating configured flags");
        return 17;
    });
    expect(status==17&&calls==1,"child/build failure status is propagated by the normal dispatcher boundary");
    auto ordinary=options;ordinary.command="run";ordinary.api_service.reset();
    expect(native_app_run_options(application(),ordinary).passthrough==native_app_arguments(application(),ordinary.passthrough),
        "ordinary cx run preserves its established non-service adapter");
}
void authored_manifest_and_actual_project_entry(const Path& fixture){
    const auto manifest=check_manifest(read_manifest(fixture),fixture/"cx.toml",false);
    Options options;options.command="api";options.api_arguments={"--port","0"};
    const auto prepared=native_api_service_plan(manifest.at("native"),options);
    expect(prepared.environment.at("CX_API_TEST_VALUE")=="manifest value"&&prepared.request.options.max_connections==32,
        "authored TOML environment and native runner fields reach the service plan");
    const auto selected_root=fs::absolute(fixture);
    options.api_directory=u8(selected_root);
    const auto original=fs::current_path();int calls=0;
    expect(api_service_command(options,[&](const Options& selected){
        ++calls;expect(fs::current_path()==selected_root,"--cwd selects the real project before native dispatch");
        expect(selected.api_service&&selected.api_service->environment.contains("CX_API_TEST_VALUE"),"project entry forwards its authored environment");
        return 23;
    })==23&&calls==1,"the actual project entry accepts a mock native command boundary");
    expect(fs::current_path()==original,"project working directory is restored on return");
    try{api_service_command(options,[](const Options&)->int{throw std::runtime_error("dispatcher failure");});}
    catch(const std::runtime_error&){}
    expect(fs::current_path()==original,"project working directory is restored on exception");
}
}

int main(int argc,char** argv){
    try{
        actual_configuration_and_precedence();local_binding_and_mode_errors();child_environment_ownership_and_errors();
        real_worker_inputs_preserve_all_runner_limits();process_count_and_deadline_configuration();normal_dispatch_is_called_once_and_retains_compile_options();
        const auto fixture=argc>1?cx::path(argv[1]):cx::path(__FILE__).parent_path()/"fixtures/native-api-service";
        authored_manifest_and_actual_project_entry(fixture);
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
