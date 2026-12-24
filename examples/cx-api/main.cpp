#include <cx/api.hpp>
#ifdef CX_API_MANAGED_WORKERS
#include <cx/api/controlled_worker_runner.hpp>
#endif
#include <cx/api_logging.hpp>
#include <cx/logging.hpp>
#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct Echo {
    std::string message;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Echo::message>("message"));
    }
};

int main(int argc,char** argv) {
    cx::api::App app;
    cx::api::RouteSpec route;
    route.method="POST"; route.path="/echo"; route.operation_id="echo";
    route.summary="Echo a typed JSON message";
    auto registered=cx::api::add_typed<Echo,Echo>(app,std::move(route),[](Echo input) {
        return input;
    });
    if(!registered) { std::cerr<<registered.error().detail<<'\n'; return 2; }
    const auto* configured_name=std::getenv("CX_API_SERVICE_NAME");
    const std::string service_name=configured_name&&*configured_name?configured_name:"CX API example";
    const cx::api::OpenApiInfo info{service_name,"1.0","Typed JSON echo"};
    if(!cx::api::expose_openapi(app,info)) return 2;
    if(!cx::api::mount_docs(app,info,true,true)) return 2;
    std::vector<std::string_view> arguments;
    for(int i=1;i<argc;++i) arguments.emplace_back(argv[i]);
    auto request=cx::api::parse_runner_arguments(arguments);
    if(!request) { std::cerr<<request.error().detail<<'\n'; return 2; }
    auto logger=std::make_shared<cx::logging::Logger>();
    if(!logger->add_sink(std::make_shared<cx::logging::StreamSink>(std::cerr,cx::logging::Format::text))) return 2;
    auto access=cx::api::access_log(logger);
    if(!access || !app.use(std::move(*access))) return 2;
    // Each service run owns its cleanup action. It runs even if startup or serving fails.
    if(!app.lifespan().add([logger] {
        return [logger] { (void)logger->flush(); };
    })) return 2;
    cx::api::RunnerCallbacks callbacks;
    callbacks.startup=[&](const cx::net::Endpoint& endpoint) {
        std::array<char,128> text{};
        auto result=endpoint.format_into(text);
        if(result.written<=text.size()) {
            const std::array fields{cx::logging::Field{"endpoint",std::string(text.data(),result.written)}};
            (void)logger->log(cx::logging::Level::info,"cx.api","service started",fields);
        }
    };
    callbacks.shutdown=[&](const cx::api::ServerReport& report) {
        const std::array fields{cx::logging::Field{"accepted",static_cast<std::uint64_t>(report.accepted)},
                                cx::logging::Field{"succeeded",static_cast<std::uint64_t>(report.succeeded)}};
        (void)logger->log(cx::logging::Level::info,"cx.api","service stopped",fields);
        (void)logger->flush();
    };
    auto result=
#ifdef CX_API_MANAGED_WORKERS
        cx::api::run_managed(app,*request,std::move(callbacks),info);
#else
        cx::api::run_interruptible(app,*request,std::move(callbacks),info);
#endif
    if(!result) { std::cerr<<result.error().detail<<'\n'; return 1; }
    if(request->emit_openapi || request->emit_openapi_client) std::cout<<*result<<'\n';
    return 0;
}
