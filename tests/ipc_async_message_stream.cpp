// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_message_stream.hpp>

#include <chrono>
#include <filesystem>
#include <future>
#include <random>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
using namespace cx::ipc;

Result<Endpoint> test_endpoint() {
    std::random_device random;
    const auto name = "cx-async-stream-" + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return Endpoint::named_pipe(name);
#else
    return Endpoint::unix_socket((std::filesystem::temp_directory_path() / name).string());
#endif
}

bool round_trip() {
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    auto listener = Listener::listen(*endpoint);
    if (!listener) return false;
    std::promise<bool> server_result;
    auto server_done = server_result.get_future();
    std::jthread server([listener = std::move(*listener), result = std::move(server_result)](std::stop_token stop) mutable {
        bool ok = false;
        auto connection = listener.accept_for(3s, stop);
        if (connection) {
            MessageStream stream(std::move(*connection));
            auto incoming = stream.receive_for(3s, stop);
            if (incoming && *incoming && (**incoming).kind == FrameKind::request && (**incoming).payload.size() == 3) {
                Frame reply;
                reply.kind = FrameKind::response;
                reply.id = (**incoming).id;
                reply.payload = (**incoming).payload;
                ok = static_cast<bool>(stream.send_for(reply, 3s, stop));
            }
        }
        result.set_value(ok);
    });

    auto client = Connection::connect(*endpoint, ConnectOptions{3s});
    auto executor = cx::async::Executor::create(1, 4);
    if (!client || !executor) return false;
    AsyncMessageStream stream(std::move(*client));
    Frame request;
    request.kind = FrameKind::request;
    request.id = 71;
    request.payload = ::cx::Buffer(3);
    auto sent = stream.try_send(**executor, std::move(request), 3s);
    auto received = stream.try_receive(**executor, 3s);
    if (!sent || !received || sent->wait_for(4s) != std::future_status::ready ||
        received->wait_for(4s) != std::future_status::ready) return false;
    const auto send_result = sent->get();
    const auto reply = received->get();
    const bool served = server_done.wait_for(4s) == std::future_status::ready && server_done.get();
    return send_result && reply && *reply && (**reply).kind == FrameKind::response &&
           (**reply).id == 71 && served;
}

bool cancellation_and_close() {
    auto endpoint = test_endpoint();
    auto executor = cx::async::Executor::create(1, 2);
    if (!endpoint || !executor) return false;
    auto listener = Listener::listen(*endpoint);
    if (!listener) return false;
    auto client = Connection::connect(*endpoint, ConnectOptions{3s});
    if (!client) return false;
    AsyncMessageStream stream(std::move(*client));
    auto pending = stream.try_receive(**executor, 5s);
    if (!pending) return false;
    stream.close();
    if (pending->wait_for(1s) != std::future_status::ready) return false;
    auto result = pending->get();
    return !result && result.error().code == ErrorCode::closed;
}
} // namespace

int main() {
    if (!round_trip()) return 1;
    if (!cancellation_and_close()) return 2;
    return 0;
}
