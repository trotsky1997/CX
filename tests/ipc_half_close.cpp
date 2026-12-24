// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/endpoint.hpp>
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <future>
#include <string>
#include <thread>

namespace {
using namespace std::chrono_literals;
using namespace cx::ipc;

Result<Endpoint> fixture_endpoint() {
    const auto id=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
    return Endpoint::named_pipe("cx-half-close-"+id);
#else
    return Endpoint::unix_socket((std::filesystem::temp_directory_path()/
        ("cx-half-close-"+id+".sock")).string());
#endif
}

bool send_all(Connection& connection,cx::Bytes bytes) {
    while(!bytes.empty()) {
        auto written=connection.write_some_for(bytes,2s);
        if(!written || !*written || *written>bytes.size()) return false;
        bytes=bytes.subspan(*written);
    }
    return true;
}

bool receive_all(Connection& connection,cx::MutableBytes bytes) {
    while(!bytes.empty()) {
        auto read=connection.read_some_for(bytes,2s);
        if(!read || !*read || *read>bytes.size()) return false;
        bytes=bytes.subspan(*read);
    }
    return true;
}

void exercise() {
    auto endpoint=fixture_endpoint();
    assert(endpoint);
    auto listener=Listener::listen(*endpoint);
    assert(listener);
    std::promise<bool> outcome;
    auto completed=outcome.get_future();
    std::jthread server([listener=std::move(*listener),outcome=std::move(outcome)]() mutable {
        auto accepted=listener.accept_for(2s);
        if(!accepted) { outcome.set_value(false); return; }
        std::array<std::byte,3> input{};
        const std::array<std::byte,3> message{std::byte{'e'},std::byte{'n'},std::byte{'d'}};
        if(!receive_all(*accepted,input) || input!=message) { outcome.set_value(false); return; }
#if defined(__linux__)
        std::array<std::byte,1> eof_buffer{};
        auto eof=accepted->read_some_for(eof_buffer,2s);
        if(!eof || *eof!=0) { outcome.set_value(false); return; }
#endif
        const std::array<std::byte,2> reply{std::byte{'o'},std::byte{'k'}};
        outcome.set_value(send_all(*accepted,reply));
    });
    auto client=Connection::connect(*endpoint);
    assert(client);
    const std::array<std::byte,3> message{std::byte{'e'},std::byte{'n'},std::byte{'d'}};
    assert(send_all(*client,message));
    auto shutdown=client->shutdown_write();
#if defined(__linux__)
    assert(supports_write_shutdown() && shutdown && client->shutdown_write());
    auto late=client->write_some_for(message,1s);
    assert(!late && late.error().code==ErrorCode::closed);
#else
    assert(!supports_write_shutdown() && !shutdown && shutdown.error().code==ErrorCode::unsupported);
#endif
    std::array<std::byte,2> reply{};
    assert(receive_all(*client,reply));
    assert((reply==std::array<std::byte,2>{std::byte{'o'},std::byte{'k'}}));
    assert(completed.wait_for(3s)==std::future_status::ready && completed.get());
}
}

int main() {
#if defined(__linux__) || defined(_WIN32)
    exercise();
#endif
}
