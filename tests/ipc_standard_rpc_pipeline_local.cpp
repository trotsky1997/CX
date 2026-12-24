// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/standard_rpc_owned_pump.hpp>
#include <cx/model/capnp_rpc_standard_local_session.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <iostream>
#include <source_location>
#include <random>
#include <stop_token>
#include <string>
#include <utility>

namespace {
namespace ipc = ::cx::ipc;
namespace capnp = ::cx::model::capnp;
namespace bind = capnp::binding_impl;
namespace rpc = capnp::rpc;
namespace standard = rpc::standard;
using namespace std::chrono_literals;

constexpr std::uint64_t greeting_interface = 0x8f342d1100000001ULL;
constexpr std::uint64_t factory_interface = 0x8f342d1100000002ULL;

void require(bool condition, std::source_location location=std::source_location::current()) {
    if(!condition) { std::cerr<<"IPC pipeline case failed at "<<location.line()<<'\n'; std::abort(); }
}

template<class T, class E> T take(std::expected<T, E> result) {
    require(result.has_value());
    return std::move(*result);
}

ipc::Endpoint temporary_endpoint() {
    std::random_device random;
    auto name = std::string("cx-pipeline-") + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return take(ipc::Endpoint::named_pipe(name));
#else
    auto path = std::filesystem::absolute(std::filesystem::temp_directory_path() / (name + ".sock"));
    return take(ipc::Endpoint::unix_socket(path.string()));
#endif
}

struct Greeting {
    std::string message;
    static constexpr auto cx_capnp() {
        return bind::wire_schema(capnp::impl::StructLayout{0, 1},
            bind::pointer_field<&Greeting::message>(0, 0, ::cx::model::field<&Greeting::message>("message")));
    }
};

class Greeter final : public rpc::Capability {
public:
    std::expected<::cx::Buffer, rpc::Error> call(std::uint64_t interface_id,
            std::uint16_t method, ::cx::Bytes parameters, std::stop_token) override {
        if (interface_id != greeting_interface || method != 0)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown greeting method"});
        auto request = bind::decode_model<Greeting>(parameters);
        if (!request) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Malformed greeting"});
        auto response = bind::encode_model(Greeting{"Hello, " + request->message + "!"});
        if (!response) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Greeting encoding failed"});
        return std::move(*response);
    }
};

class Factory final : public standard::ExportingCapability {
    rpc::CapabilityId greeter_;
public:
    explicit Factory(rpc::CapabilityId greeter) : greeter_(greeter) {}
    std::expected<standard::ExportedCallResult, rpc::Error> call_exported(
            std::uint64_t interface_id, std::uint16_t method, ::cx::Bytes,
            std::stop_token) override {
        if (interface_id != factory_interface || method != 0)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown factory method"});
        standard::ExportedCallResult result;
        result.root_capability = true;
        result.capabilities.push_back(greeter_);
        return result;
    }
};

template<class Endpoint>
void pump(ipc::CapnpStandardTransport& transport, Endpoint& endpoint) {
    auto step = ipc::pump_standard_rpc_once(transport, endpoint, 5s);
    require(step.has_value() && step->status == ipc::StandardRpcPumpResult::Status::processed);
}

void test_pipeline() {
    auto endpoint = temporary_endpoint();
    auto listener = take(ipc::Listener::listen(endpoint, ipc::ListenOptions{16, true}));
    auto connection = take(ipc::Connection::connect(endpoint, ipc::ConnectOptions{5s, true}));
    auto accepted = take(listener.accept_for(5s));
    auto client_transport = take(ipc::CapnpStandardTransport::from_connection(std::move(connection)));
    auto server_transport = take(ipc::CapnpStandardTransport::from_connection(std::move(accepted)));

    rpc::CapabilityTable services(4);
    auto greeter = take(services.insert(std::make_shared<Greeter>()));
    auto factory = take(services.insert(std::make_shared<Factory>(greeter)));
    standard::StandardServer server(services, factory, [&](const standard::Message& message) {
        return server_transport.send(message, 5s).has_value();
    });
    standard::StandardClient client([&](const standard::Message& message) {
        return client_transport.send(message, 5s).has_value();
    });

    require(client.bootstrap().has_value());
    pump(server_transport, server);
    pump(client_transport, client);
    pump(server_transport, server);

    standard::Payload factory_parameters;
    factory_parameters.content=take(bind::encode_model(Greeting{""}));
    auto parent=take(client.submit(factory_interface,0,std::move(factory_parameters)));
    standard::Payload parameters;
    parameters.content = take(bind::encode_model(Greeting{"pipeline"}));
    auto child = take(client.submit_pipelined(parent, {}, greeting_interface, 0, std::move(parameters)));

    pump(server_transport, server);
    pump(server_transport, server);
    pump(client_transport, client);
    pump(client_transport, client);

    auto answer = take(client.consume(child));
    auto greeting = take(bind::decode_model<Greeting>(answer.content.bytes()));
    require(greeting.message == "Hello, pipeline!");
    auto exported = take(client.consume(parent));
    require(exported.content_is_capability && exported.capabilities.size() == 1);
    require(client.release(exported.capabilities.front().id).has_value());
    pump(server_transport, server);
    pump(server_transport, server);
    pump(server_transport, server);
    client.close();
    pump(server_transport, server);
    server.close();
    // The transports own the connected ends and close them on destruction.
}
}

int main() {
    test_pipeline();
}
