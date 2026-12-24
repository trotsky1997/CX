// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/standard_rpc_owned_pump.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <utility>

namespace {
namespace ipc = ::cx::ipc;
using namespace std::chrono_literals;

void require(bool condition) { if (!condition) std::abort(); }

template<class T> T take(ipc::Result<T> result) {
    require(result.has_value());
    return std::move(*result);
}

ipc::Endpoint temporary_endpoint() {
    std::random_device random;
    auto name = std::string("cx-owned-pump-") + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return take(ipc::Endpoint::named_pipe(name));
#else
    auto path = std::filesystem::absolute(std::filesystem::temp_directory_path() / (name + ".sock"));
    return take(ipc::Endpoint::unix_socket(path.string()));
#endif
}

void test_timeout_is_a_nonfatal_step_result() {
    auto endpoint = temporary_endpoint();
    auto listener = take(ipc::Listener::listen(endpoint, ipc::ListenOptions{16, true}));
    auto connection = take(ipc::Connection::connect(endpoint, ipc::ConnectOptions{5s, true}));
    auto accepted = take(listener.accept_for(5s));
    accepted.close();
    auto transport = take(ipc::CapnpStandardTransport::from_connection(std::move(connection)));
    auto client = ::cx::model::capnp::rpc::standard::StandardClient(
        [](const ::cx::model::capnp::rpc::standard::Message&) { return true; });
    auto step = ipc::pump_standard_rpc_once(transport, client, 5s);
    require(step.has_value());
    require(step->status == ipc::StandardRpcPumpResult::Status::closed);
    require(!transport.open());
}

void test_cancellation_is_distinct_from_close() {
    auto endpoint = temporary_endpoint();
    auto listener = take(ipc::Listener::listen(endpoint, ipc::ListenOptions{16, true}));
    auto connection = take(ipc::Connection::connect(endpoint, ipc::ConnectOptions{5s, true}));
    auto accepted = take(listener.accept_for(5s));
    auto transport = take(ipc::CapnpStandardTransport::from_connection(std::move(connection)));
    auto client = ::cx::model::capnp::rpc::standard::StandardClient(
        [](const ::cx::model::capnp::rpc::standard::Message&) { return true; });
    std::stop_source stop;
    stop.request_stop();
    auto step = ipc::pump_standard_rpc_once(transport, client, 5s, stop.get_token());
    require(step.has_value());
    require(step->status == ipc::StandardRpcPumpResult::Status::canceled);
    require(transport.open());
    accepted.close();
}
}

int main() {
    test_timeout_is_a_nonfatal_step_result();
    test_cancellation_is_distinct_from_close();
}
