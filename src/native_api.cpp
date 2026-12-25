// SPDX-License-Identifier: Apache-2.0
#include "native_api.hpp"
#include "native_api_service.hpp"
#include <cstdint>
#include <limits>

namespace cx {
namespace {
[[noreturn]] void api_error(const string& field, const string& detail) {
    internal::Failure error("native-api", "native.api" + (field.empty() ? string{} : "." + field) + ": " + detail);
    error.evidence = {{"field", "native.api" + (field.empty() ? string{} : "." + field)}, {"provider", "cx-api"}};
    throw error;
}
const Json* field(const Json& object, const char* canonical, const char* spelling) {
    if (object.contains(canonical)) {
        if (string(canonical) != spelling && object.contains(spelling) && object.at(canonical) != object.at(spelling))
            api_error(spelling, "conflicting field spellings");
        return &object.at(canonical);
    }
    return object.contains(spelling) ? &object.at(spelling) : nullptr;
}
void number(Json& result, const Json& source, const char* canonical, const char* spelling,
            std::uint64_t minimum, std::uint64_t maximum) {
    const auto* value = field(source, canonical, spelling);
    if (!value) return;
    std::uint64_t parsed = 0;
    if (value->is_number_unsigned()) parsed = value->get<std::uint64_t>();
    else if (value->is_number_integer() && value->get<std::int64_t>() >= 0) parsed = static_cast<std::uint64_t>(value->get<std::int64_t>());
    else api_error(spelling, "expected an integer");
    if (parsed < minimum || parsed > maximum)
        api_error(spelling, "expected an integer from " + std::to_string(minimum) + " through " + std::to_string(maximum));
    result[canonical] = parsed;
}
void append(Strings& result, const Strings& values, const char* origin) {
    for (const auto& value : values) {
        if (value.find('\0') != string::npos) api_error({}, string(origin) + " contains an embedded NUL");
        result.push_back(value);
    }
}
}
Json native_api_configuration(const Json& native) {
    if (!native.contains("api")) return nullptr;
    if (!native.is_object() || !native.contains("kind") || native.at("kind") != "app")
        api_error({}, "cx-api startup configuration requires native.kind = 'app'");
    const auto& api = native.at("api");
    if (!api.is_object()) api_error({}, "expected an explicit configuration table");
    for (const auto& [name, value] : api.items()) {
        (void)value;
        if (name != "host" && name != "port" && name != "workers" && name != "protocol" &&
            name != "processCount" && name != "process-count" &&
            name != "proxyPort" && name != "proxy-port" &&
            name != "startupTimeout" && name != "startup-timeout" &&
            name != "shutdownTimeout" && name != "shutdown-timeout" &&
            name != "maxConnections" && name != "max-connections" &&
            name != "ioTimeout" && name != "io-timeout" &&
            name != "keepAliveRequests" && name != "keep-alive-requests" &&
            name != "maxRequestBytes" && name != "max-request-bytes" &&
            name != "maxResponseBytes" && name != "max-response-bytes" &&
            name != "maxHeadBytes" && name != "max-head-bytes" &&
            name != "maxHeaderFields" && name != "max-header-fields" &&
            name != "listenBacklog" && name != "listen-backlog" && name != "environment")
            api_error(name, "unsupported cx-api runner field");
    }
    Json result = Json::object();
    // Service environment is consumed by its owning launch context. Its values
    // never become runner flags or public normalized configuration reports.
    if(api.contains("environment")) (void)native_api_environment_configuration(api.at("environment"));
    if(api.contains("protocol")) {
        if(!api.at("protocol").is_string() || (api.at("protocol")!="http1" && api.at("protocol")!="h2c"))
            api_error("protocol","expected http1 or h2c");
        result["protocol"]=api.at("protocol");
    }
    if (api.contains("host")) {
        if (!api.at("host").is_string()) api_error("host", "expected a numeric IPv4 or IPv6 address string");
        const auto host = api.at("host").get<string>();
        if (host.empty() || host.find('\0') != string::npos || host.find_first_of("\r\n") != string::npos)
            api_error("host", "expected a nonempty address without NUL or line breaks");
        // Numeric address parsing belongs to the actual cx-api runner. This
        // project adapter never resolves a hostname or opens a listener.
        result["host"] = host;
    }
    constexpr auto limit = static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)());
    number(result, api, "port", "port", 0, 65535);
    number(result, api, "workers", "workers", 1, limit);
    number(result, api, "processCount", "process-count", 1, cx::api::max_worker_control_workers);
    number(result, api, "proxyPort", "proxy-port", 0, 65535);
    number(result, api, "startupTimeout", "startup-timeout", 1, limit);
    number(result, api, "shutdownTimeout", "shutdown-timeout", 0, limit);
    number(result, api, "maxConnections", "max-connections", 1, limit);
    number(result, api, "ioTimeout", "io-timeout", 1, limit);
    number(result,api,"keepAliveRequests","keep-alive-requests",1,limit);
    number(result,api,"maxRequestBytes","max-request-bytes",1,limit);
    number(result,api,"maxResponseBytes","max-response-bytes",1,limit);
    number(result,api,"maxHeadBytes","max-head-bytes",1,limit);
    number(result,api,"maxHeaderFields","max-header-fields",1,limit);
    number(result,api,"listenBacklog","listen-backlog",1,static_cast<std::uint64_t>((std::numeric_limits<int>::max)()));
    return result;
}
Strings native_app_arguments(const Json& native, const Strings& tail) {
    const auto api = native_api_configuration(native);
    if (api.is_null()) return tail;
    Strings result;
    for (const auto& [key, flag] : std::vector<std::pair<string,string>>{
            {"host", "--host"}, {"port", "--port"}, {"workers", "--workers"}, {"protocol","--protocol"},
            {"maxConnections", "--max-connections"}, {"ioTimeout", "--io-timeout"},
            {"keepAliveRequests", "--keep-alive-requests"},
            {"maxRequestBytes","--max-request-bytes"}, {"maxResponseBytes","--max-response-bytes"},
            {"maxHeadBytes","--max-head-bytes"},{"maxHeaderFields","--max-header-fields"},
            {"listenBacklog","--listen-backlog"}}) {
        if (!api.contains(key)) continue;
        result.push_back(flag);
        result.push_back(api.at(key).is_string() ? api.at(key).get<string>() : api.at(key).dump());
    }
    if (native.contains("arguments")) {
        const auto& arguments = native.at("arguments");
        if (!arguments.is_array()) api_error({}, "native.arguments must be an array of strings");
        Strings values;
        for (const auto& value : arguments) {
            if (!value.is_string()) api_error({}, "native.arguments must contain strings");
            values.push_back(value.get<string>());
        }
        append(result, values, "native.arguments");
    }
    append(result, tail, "CLI arguments");
    return result;
}
Options native_app_run_options(const Json& native, const Options& options) {
    if(options.command=="run"&&options.api_service)return native_api_service_run_options(native,options);
    auto selected = options;
    if (options.command == "run") selected.passthrough = native_app_arguments(native, options.passthrough);
    return selected;
}

void require_native_api_application(const Json& configuration) {
    if(!configuration.contains("native") ||
       native_api_configuration(configuration.at("native")).is_null())
        api_error({},"cx interop api requires a native application with [native.api]");
}

Strings native_api_cli_arguments(const string& operation,const Strings& flags,const Strings& tail) {
    if(operation!="serve" && operation!="openapi" && operation!="client")
        api_error({},"expected cx interop api serve, openapi, or client");
    Strings result;
    append(result,flags,"API command options");
    append(result,tail,"CLI arguments");
    if(operation=="openapi") result.emplace_back("--openapi");
    if(operation=="client") result.emplace_back("--openapi-client");
    return result;
}
} // namespace cx
