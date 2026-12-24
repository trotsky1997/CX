// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_local_session.hpp>
#include <iostream>
#include <memory>
#include <string>

namespace capnp = cx::model::capnp;
namespace bind = capnp::binding_impl;
namespace rpc = capnp::rpc;
namespace standard = rpc::standard;

namespace {
constexpr std::uint64_t greeting_interface = 0x8f342d1100000001ULL;
constexpr std::uint64_t factory_interface = 0x8f342d1100000002ULL;

struct Greeting {
    std::string message;
    static constexpr auto cx_capnp() {
        return bind::wire_schema(capnp::impl::StructLayout{0, 1},
            bind::pointer_field<&Greeting::message>(0, 0, cx::model::field<&Greeting::message>("message")));
    }
};

class Greeter final : public rpc::Capability {
public:
    std::expected<cx::Buffer, rpc::Error> call(std::uint64_t interface_id, std::uint16_t method,
            cx::Bytes parameters, std::stop_token) override {
        if (interface_id != greeting_interface || method != 0)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown greeting method"});
        auto request = bind::decode_model<Greeting>(parameters);
        if (!request) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Malformed greeting"});
        auto response = bind::encode_model(Greeting{"Hello, " + request->message + "!"});
        if (!response) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Greeting encoding failed"});
        return std::move(*response);
    }
};

class GreeterFactory final : public standard::ExportingCapability {
    rpc::CapabilityId greeter_;
public:
    explicit GreeterFactory(rpc::CapabilityId greeter) : greeter_(greeter) {}
    std::expected<standard::ExportedCallResult, rpc::Error> call_exported(
            std::uint64_t interface_id, std::uint16_t method, cx::Bytes, std::stop_token) override {
        if (interface_id != factory_interface || method != 0)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown factory method"});
        standard::ExportedCallResult result;
        result.root_capability = true;
        result.capabilities.push_back(greeter_);
        return result;
    }
};
}

int main() {
    rpc::CapabilityTable services(4);
    auto service = services.insert(std::make_shared<Greeter>());
    if (!service) return 1;
    auto factory = services.insert(std::make_shared<GreeterFactory>(*service));
    if (!factory) return 1;

    standard::StandardLocalSession session(services, *factory);
    auto& client = session.client();
    if (!client.bootstrap() || !session.pump(16)) return 1;

    auto factory_request=bind::encode_model(Greeting{""});
    if(!factory_request) return 1;
    standard::Payload factory_parameters;
    factory_parameters.content=std::move(*factory_request);
    auto parent=client.submit(factory_interface,0,std::move(factory_parameters));
    if(!parent) { std::cerr<<parent.error().reason<<'\n'; return 1; }
    auto bytes = bind::encode_model(Greeting{"local CX developer"});
    if (!bytes) return 1;
    standard::Payload payload;
    payload.content = std::move(*bytes);
    auto child = client.submit_pipelined(*parent, {}, greeting_interface, 0, std::move(payload));
    if (!child) { std::cerr<<child.error().reason<<'\n'; return 1; }
    auto delivered=session.pump(16);
    if(!delivered) { std::cerr<<delivered.error().reason<<'\n'; return 1; }

    auto answer = client.consume(*child);
    if (!answer) { std::cerr<<answer.error().reason<<'\n'; return 1; }
    auto result = bind::decode_model<Greeting>(answer->content.bytes());
    if (!result) { std::cerr<<result.error().json()<<'\n'; return 1; }
    auto exported = client.consume(*parent);
    if (!exported || !exported->content_is_capability || exported->capabilities.size() != 1) return 1;
    if (!client.release(exported->capabilities.front().id) || !session.pump(16)) return 1;
    std::cout << result->message << '\n';
    session.close();
}
