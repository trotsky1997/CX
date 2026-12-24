// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_standard_transport.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
namespace ipc = ::cx::ipc;
namespace cap = ::cx::model::capnp::impl;
namespace rpc = ::cx::model::capnp::rpc::standard;
using namespace std::chrono_literals;

void require(bool condition) {
    if (!condition) std::abort();
}

template<class T> T take(ipc::Result<T> result) {
    require(result.has_value());
    return std::move(*result);
}

ipc::Endpoint temporary_endpoint() {
    std::random_device random;
    auto name = std::string("cx-capnp-") + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return take(ipc::Endpoint::named_pipe(name));
#else
    auto path = std::filesystem::absolute(std::filesystem::temp_directory_path() / (name + ".sock"));
    return take(ipc::Endpoint::unix_socket(path.string()));
#endif
}

// A peer using only the raw local stream and the shared wire codec. Sending
// one byte at a time exercises incremental segment-table and body decoding.
void raw_peer(ipc::Connection connection) {
    cap::FrameDecoder decoder(false);
    std::array<std::byte, 13> bytes{};
    for (;;) {
        auto frame = decoder.next();
        require(frame.has_value());
        if (*frame) {
            auto decoded = rpc::decode_message((*frame)->bytes());
            require(decoded.has_value());
            auto bootstrap = std::get_if<rpc::Bootstrap>(&*decoded);
            require(bootstrap && bootstrap->question == 37);
            break;
        }
        auto count = connection.read_some_for(::cx::MutableBytes(bytes.data(), bytes.size()), 5s);
        require(count.has_value() && *count > 0);
        auto fed = decoder.feed(::cx::Bytes(bytes.data(), *count));
        require(fed.has_value());
    }
    rpc::Release release;
    release.id = 19;
    release.reference_count = 2;
    auto frame = rpc::encode_message(rpc::Message{release});
    require(frame.has_value());
    auto data = frame->bytes();
    for (std::size_t i = 0; i < data.size(); ++i) {
        auto written = connection.write_some_for(data.subspan(i, 1), 5s);
        require(written.has_value() && *written == 1);
    }
}

void test_exchange() {
    auto endpoint = temporary_endpoint();
    auto listener = take(ipc::Listener::listen(endpoint, ipc::ListenOptions{16, true}));
    auto connection = take(ipc::Connection::connect(endpoint, ipc::ConnectOptions{5s, true}));
    auto accepted = take(listener.accept_for(5s));
    std::jthread peer([c = std::move(accepted)]() mutable { raw_peer(std::move(c)); });
    auto transport = take(ipc::CapnpStandardTransport::from_connection(std::move(connection)));
    std::stop_source canceled;
    canceled.request_stop();
    auto interrupted = transport.receive(5s, canceled.get_token());
    require(!interrupted && interrupted.error().code == ipc::ErrorCode::interrupted);
    auto timed = transport.receive(10ms);
    require(!timed && timed.error().code == ipc::ErrorCode::timeout);
    auto sent = transport.send(rpc::Message{rpc::Bootstrap{37}}, 5s);
    require(sent.has_value());
    auto response = transport.receive(5s);
    require(response.has_value());
    auto release = std::get_if<rpc::Release>(&*response);
    require(release && release->id == 19 && release->reference_count == 2);
    auto eof = transport.receive(5s);
    require(!eof && eof.error().code == ipc::ErrorCode::closed);
    require(!transport.open());
}

void test_truncated_frame() {
    auto endpoint = temporary_endpoint();
    auto listener = take(ipc::Listener::listen(endpoint, ipc::ListenOptions{16, true}));
    auto connection = take(ipc::Connection::connect(endpoint, ipc::ConnectOptions{5s, true}));
    auto accepted = take(listener.accept_for(5s));
    std::array<std::byte, 3> partial{};
    std::size_t offset = 0;
    while (offset < partial.size()) {
        auto written = accepted.write_some_for(::cx::Bytes(partial.data() + offset, partial.size() - offset), 5s);
        require(written.has_value() && *written > 0);
        offset += *written;
    }
    accepted.close();
    auto transport = take(ipc::CapnpStandardTransport::from_connection(std::move(connection)));
    auto received = transport.receive(5s);
    require(!received && received.error().code == ipc::ErrorCode::invalid_frame);
    require(!transport.open());
}
}

int main() {
    test_exchange();
    test_truncated_frame();
}
