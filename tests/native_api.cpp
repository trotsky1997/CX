// SPDX-License-Identifier: Apache-2.0
#include "../src/native_api.hpp"
#include "../src/backend_extensions.hpp"
#include "../src/msvc_backend.hpp"
#include "../src/manifest.hpp"
#include <cx/api/runner.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using namespace cx;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Action> string rejected(Action action) {
    try { action(); }
    catch (const internal::Failure& error) {
        expect(error.code == "native-api", "configuration errors retain native-api category"); return error.what();
    }
    throw std::runtime_error("expected an unsupported API startup configuration");
}
auto parse(const Strings& arguments) {
    std::vector<std::string_view> views;
    for (const auto& argument : arguments) views.push_back(argument);
    return api::parse_runner_arguments(views);
}
Json declared_native() {
    return {{"kind", "app"}, {"api", {{"host", "::1"}, {"port", 0}, {"workers", 3},
        {"maxConnections", 20}, {"ioTimeout", 800}, {"keepAliveRequests", 4}}}};
}
void actual_runner_contract_and_precedence() {
    const auto native = declared_native();
    const auto args = native_app_arguments(native, {});
    expect(args == Strings({"--host", "::1", "--port", "0", "--workers", "3", "--max-connections", "20", "--io-timeout", "800", "--keep-alive-requests", "4"}),
        "explicit fields map to the existing cx-api argv contract without shell concatenation");
    const auto actual = parse(args);
    expect(actual && actual->options.endpoint.family() == net::AddressFamily::ipv6 && actual->options.endpoint.port() == 0 &&
        actual->options.workers == 3 && actual->options.max_connections == 20 && actual->options.io_timeout.count() == 800 &&
        actual->options.max_requests_per_connection == 4, "the actual API parser consumes generated field values and units");
    auto overrides = native;
    overrides["arguments"] = {"--port", "9001", "--workers", "5", "--keep-alive-requests", "6"};
    const auto ordered = native_app_arguments(overrides, {"--port", "0", "--workers", "2", "--openapi"});
    const auto selected = parse(ordered);
    expect(selected && selected->options.endpoint.port() == 0 && selected->options.workers == 2 &&
        selected->options.max_requests_per_connection == 6 && selected->emit_openapi,
        "native.arguments override fields and CLI tail values override native.arguments in the real parser");
    expect(ordered.back() == "--openapi", "application-owned tail flag stays intact");
    Options options; options.command = "run"; options.passthrough = {"--port", "0", "--openapi"};
    const auto launch = native_app_run_options(overrides, options);
    const auto launched = parse(launch.passthrough);
    expect(launched && launched->options.endpoint.port() == 0 && launch.command == "run",
        "the real normal native launch-options boundary consumes API configuration");
    for (const auto* command : {"test", "bench", "debug", "profile", "build"}) {
        options.command = command;
        expect(native_app_run_options(overrides, options).passthrough == options.passthrough,
            "API startup configuration never injects parameters into unrelated commands");
    }
    auto empty = Json{{"kind", "app"}, {"api", Json::object()}};
    const auto defaults = parse(native_app_arguments(empty, {}));
    expect(defaults && defaults->options.endpoint.port() == 8080 && defaults->options.workers == 16 &&
        native_api_configuration(empty).empty(), "an empty opt-in table preserves actual runner defaults rather than generating invented values");
}
void opt_in_and_local_errors() {
    const Json legacy{{"kind", "app"}, {"arguments", {"legacy-default"}}};
    expect(native_api_configuration(legacy).is_null() && native_app_arguments(legacy, {"caller-only"}) == Strings{"caller-only"},
        "ordinary GNU/CXC applications retain the preexisting caller-only argument path");
    auto raw = declared_native();
    raw["api"] = {{"max-connections", 40}, {"io-timeout", 1200}, {"keep-alive-requests", 8}};
    const auto normalized = native_api_configuration(raw);
    expect(normalized == Json{{"maxConnections", 40}, {"ioTimeout", 1200}, {"keepAliveRequests", 8}},
        "raw TOML and normalized project field spellings have the same consumer contract");
    for (const auto& invalid : std::vector<Json>{
            Json{{"kind", "test"}, {"api", Json::object()}}, Json{{"kind", "static"}, {"api", Json::object()}},
            Json{{"kind", "app"}, {"api", true}}, Json{{"kind", "app"}, {"api", {{"port", 65536}}}},
            Json{{"kind", "app"}, {"api", {{"workers", 0}}}}, Json{{"kind", "app"}, {"api", {{"ioTimeout", -1}}}},
            Json{{"kind", "app"}, {"api", {{"workers", 2.0}}}}, Json{{"kind", "app"}, {"api", {{"host", ""}}}},
            Json{{"kind", "app"}, {"api", {{"host", string("127.0.0.1\0ignored", 17)}}}},
            Json{{"kind", "app"}, {"api", {{"keep-alive-requests", 1}, {"keepAliveRequests", 2}}}},
            Json{{"kind", "app"}, {"api", {{"unknown", 1}}}}})
        (void)rejected([&] { native_api_configuration(invalid); });
    auto malformed = declared_native(); malformed["arguments"] = {42};
    (void)rejected([&] { native_app_arguments(malformed, {}); });
    malformed = declared_native();
    (void)rejected([&] { native_app_arguments(malformed, {string("bad\0tail", 8)}); });
    malformed["api"]["host"] = "localhost";
    expect(!parse(native_app_arguments(malformed, {})), "the actual numeric endpoint parser rejects DNS names; the adapter never resolves one");
}
void explicit_api_command_contract() {
    const auto native=declared_native();
    require_native_api_application(Json{{"native",native}});
    (void)rejected([&] { require_native_api_application(Json::object()); });
    (void)rejected([&] { require_native_api_application(Json{{"native",{{"kind","app"}}}}); });
    const auto cli=native_api_cli_arguments("openapi",{"--port","0","--workers","2"},{"--workers","5"});
    expect(cli==Strings({"--port","0","--workers","2","--workers","5","--openapi"}),
        "explicit API command forwards direct flags followed by caller tail and the document action");
    const auto parsed=parse(native_app_arguments(native,cli));
    expect(parsed && parsed->emit_openapi && parsed->options.endpoint.port()==0 &&
        parsed->options.workers==5,"explicit command reaches the actual runner parser");
    const auto serve=native_api_cli_arguments("serve",{},{"--workers","1"});
    const auto serving=parse(native_app_arguments(native,serve));
    expect(serve==Strings({"--workers","1"}) && serving && !serving->emit_openapi,
        "serve uses ordinary runner startup arguments");
    (void)rejected([&] { native_api_cli_arguments("other",{},{}); });
}
void transport_budget_configuration() {
    auto native=declared_native();
    native["api"]["max-request-bytes"]=32;
    native["api"]["max-response-bytes"]=2048;
    native["api"]["max-head-bytes"]=1024;
    native["api"]["max-header-fields"]=12;
    native["api"]["listen-backlog"]=7;
    const auto normalized=native_api_configuration(native);
    expect(normalized.at("maxRequestBytes")==32 && normalized.at("maxResponseBytes")==2048 &&
        normalized.at("maxHeadBytes")==1024 && normalized.at("maxHeaderFields")==12 &&
        normalized.at("listenBacklog")==7,"native.api normalizes actual transport budget fields");
    const auto cli=native_api_cli_arguments("serve",{"--max-request-bytes","64"},{"--listen-backlog","9"});
    const auto parsed=parse(native_app_arguments(native,cli));
    expect(parsed && parsed->options.max_request_bytes==64 && parsed->options.max_response_bytes==2048 &&
        parsed->options.max_head_bytes==1024 && parsed->options.max_header_fields==12 &&
        parsed->options.listen_backlog==9,"runner consumes configuration and explicit budget overrides");
    native["api"]["listen-backlog"]=std::numeric_limits<int>::max();
    expect(native_api_configuration(native).contains("listenBacklog"),"representable socket backlog limit");
    native["api"]["listen-backlog"]=static_cast<std::uint64_t>(std::numeric_limits<int>::max())+1;
    (void)rejected([&] { native_api_configuration(native); });
}
Json descriptor() {
    // Declarative planner input only. These tool paths are never executed by this unit.
    return {{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.40.33807"}, {"sdkVersion", "10.0.22621.0"},
        {"tools", {{"cl", "C:/declared-msvc/bin/cl.exe"}, {"link", "C:/declared-msvc/bin/link.exe"}, {"lib", "C:/declared-msvc/bin/lib.exe"}}},
        {"capabilities", {{"sourceDependencies", true}, {"cxx23Preview", true}}},
        {"environment", Json::object()}, {"includeDirectories", Json::array()}, {"libraryDirectories", Json::array()}};
}
void actual_project_models_and_msvc_run_action(const Path& fixtures) {
    const auto root = fixtures / "project";
    auto cfg = check_manifest(read_manifest(root), root / "cx.toml", false);
    const auto& api = cfg.at("native").at("api");
    expect(api.contains("maxConnections") && api.contains("ioTimeout") && api.contains("keepAliveRequests"),
        "actual schema normalizes all hyphenated startup fields");
    const auto tc = descriptor(); Options options; options.command = "run";
    const auto input = msvc::project_input(root, cfg, options, &tc);
    expect(input.at("target").at("api") == api && input.at("target").at("arguments") == cfg.at("native").at("arguments"),
        "normal MSVC project input carries the same explicit configuration and native argv");
    const auto plan = msvc::make_plan(root, input, false);
    const auto action = msvc::run_action(tc, plan.at("target"), {"--port", "0", "--workers", "2", "--openapi"});
    const auto argv = action.at("arguments").get<Strings>();
    const auto actual = parse(argv);
    expect(actual && actual->options.endpoint.port() == 0 && actual->options.workers == 2 && actual->emit_openapi,
        "normal MSVC run action consumes real API arguments with tail precedence");
    expect(action.at("kind") == "program" && action.at("program") == plan.at("target").at("output"),
        "arguments are assigned to the actual selected executable action");
    auto legacy_target = plan.at("target"); legacy_target.erase("api");
    legacy_target["arguments"] = {"configured"};
    expect(msvc::run_action(tc, legacy_target, {}).at("arguments") == Json({"configured"}) &&
        msvc::run_action(tc, legacy_target, {"caller"}).at("arguments") == Json({"caller"}),
        "MSVC's preexisting non-opt-in configured-or-caller semantics remain intact");
    auto shared = cfg; shared["native"]["kind"] = "shared";
    (void)rejected([&] { msvc::project_input(root, shared, options, &tc); });
}
}
int main(int argc, char** argv) {
    try {
        const auto fixtures = argc > 1 ? cx::path(argv[1]) : cx::path(__FILE__).parent_path() / "fixtures/native-api";
        actual_runner_contract_and_precedence(); opt_in_and_local_errors(); explicit_api_command_contract(); transport_budget_configuration(); actual_project_models_and_msvc_run_action(fixtures);
        std::cout << "native API startup units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
