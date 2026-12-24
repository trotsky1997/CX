// SPDX-License-Identifier: Apache-2.0
#include "../src/native_api_worker_inputs.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void expect(bool value,const char* message){if(!value)throw std::runtime_error(message);}
}
int main(){
    try{
        using namespace cx;
        const Json native={{"kind","app"},{"api",{{"host","127.0.0.1"},{"port",0},{"workers",3},
            {"maxConnections",20},{"ioTimeout",800},{"keepAliveRequests",4},{"maxRequestBytes",100},
            {"maxResponseBytes",200},{"maxHeadBytes",4096},{"maxHeaderFields",12},{"protocol","h2c"}}}};
        const auto arguments=native_app_arguments(native,{"--workers","7"});
        std::vector<std::string_view> views;for(const auto& argument:arguments)views.push_back(argument);
        const auto request=api::parse_runner_arguments(views);expect(bool(request),"real runner consumes project arguments");
        api::WorkerProgram program;program.executable="service executable";program.arguments=arguments;
        program.environment={{"SERVICE_NAME","owned"},{"EMPTY",""}};
        const auto plan=native_api_worker_plan(native,*request,program,std::chrono::milliseconds{700});
        expect(bool(plan),"project worker adapter constructs an actual owning plan");
        expect(plan->workers().size()==1,"native.api.workers remains request concurrency, not process count");
        const auto& worker=plan->workers().front();
        expect(worker.program.executable==program.executable&&worker.program.arguments==arguments,"program and argv remain explicit");
        expect(worker.request.options.workers==7&&worker.server_options.max_in_flight==7,"CLI-selected runner concurrency reaches the worker");
        expect(worker.server_options.max_accepted==20&&worker.server_options.connection.max_requests_per_connection==4,
            "connection limits survive worker construction");
        expect(worker.server_options.connection.body.max_decoded_bytes==100&&worker.server_options.connection.max_response_bytes==200&&
            worker.server_options.connection.head.max_head_bytes==4096&&worker.server_options.connection.head.max_fields==12,
            "HTTP body/head budgets survive worker construction");
        expect(plan->shutdown_budget()==std::chrono::milliseconds{700},"shutdown budget remains explicit metadata");
        expect(!native_api_worker_plan(native,*request,program,std::chrono::milliseconds{-1}),"negative shutdown metadata is rejected");
        auto multiple = native;
        multiple["api"]["process-count"] = 3;
        multiple["api"]["startup-timeout"] = 1200;
        multiple["api"]["shutdown-timeout"] = 900;
        const auto many = native_api_worker_plan(multiple,*request,program);
        expect(many && many->workers().size() == 3, "explicit process-count controls independent service processes");
        expect(many->shutdown_budget() == std::chrono::milliseconds{900}, "manifest owns the shutdown budget");
        auto fixed = *request;
        fixed.options.endpoint = *api::runner_endpoint("127.0.0.1", "8080");
        expect(!native_api_worker_plan(multiple,fixed,program), "independent workers must request ephemeral ports");
        auto invalid=program;invalid.executable.clear();expect(!native_api_worker_plan(native,*request,invalid),"missing executable cannot form a worker");
        invalid=program;invalid.environment.push_back({"SERVICE_NAME","duplicate"});
        expect(!native_api_worker_plan(native,*request,invalid),"duplicate complete environment names are rejected");
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
