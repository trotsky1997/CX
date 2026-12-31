// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_message_stream.hpp>

#include <array>
#include <cerrno>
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
                reply.payload = std::move((**incoming).payload);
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
    request.payload = ::cx::Buffer::with_size(3);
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

#if defined(__linux__)
enum class Stop { close, user, executor };

// Fill a real Unix socket before starting the read. Progress on a subsequent
// write proves the receiver consumed bytes. Keep the frame incomplete, so
// neither the exact kernel queue size nor a sleep determines the interleaving.
bool active_receive(Stop how) {
    auto endpoint = test_endpoint();
    auto executor = cx::async::Executor::create(2, 4);
    if (!endpoint || !executor) return false;
    auto listener = Listener::listen(*endpoint);
    if (!listener) return false;
    auto client = Connection::connect(*endpoint, ConnectOptions{3s});
    auto peer = listener->accept_for(3s);
    if (!client || !peer) return false;

    Frame frame;
    frame.id = 82;
    frame.payload = cx::Buffer::with_size(1024 * 1024);
    auto encoded = encode_frame(frame);
    if (!encoded) return false;
    const cx::Bytes bytes = encoded->bytes();
    std::size_t offset = 0;
    for (;;) {
        if (offset + 2 >= bytes.size()) return false;
        auto written = peer->write_some_for(bytes.subspan(offset, bytes.size() - offset - 2), 50ms);
        if (!written) {
            if (written.error().code != ErrorCode::timeout || offset == 0) return false;
            break;
        }
        if (!*written) return false;
        offset += *written;
    }

    AsyncMessageStream stream(std::move(*client));
    std::stop_source user;
    auto pending = stream.try_receive(**executor, 5s, user.get_token());
    if (!pending) return false;
    auto marker = peer->write_some_for(bytes.subspan(offset, 1), 1s);
    if (!marker || *marker != 1) return false;
    ++offset;
    if (how == Stop::close) {
        auto queued = stream.try_receive(**executor, 4s);
        if (!queued) return false;
        const auto start = std::chrono::steady_clock::now();
        stream.close();
        stream.close();
        if (std::chrono::steady_clock::now() - start >= 1s || stream.open() ||
            pending->wait_for(1s) != std::future_status::ready ||
            queued->wait_for(1s) != std::future_status::ready) return false;
        auto active = pending->get();
        auto waiting = queued->get();
        if (active || active.error().code != ErrorCode::closed ||
            waiting || waiting.error().code != ErrorCode::closed) return false;
        std::array<std::byte, 1> scratch{};
        auto eof = peer->read_some_for(scratch, 1s);
        // The peer can still have unread bytes at close.
        return eof ? *eof == 0 : eof.error().native_code == ECONNRESET;
    }
    if (how == Stop::executor) {
        (*executor)->request_stop();
    } else {
        // A waiter has its own submission deadline and cancellation even
        // while an earlier operation retains exclusive decoder access.
        auto expired = stream.try_receive(**executor, 30ms);
        if (!expired || expired->wait_for(1s) != std::future_status::ready) return false;
        auto late = expired->get();
        if (late || late.error().code != ErrorCode::timeout) return false;
        std::stop_source writer;
        auto queued = stream.try_send(**executor, Frame{}, 4s, writer.get_token());
        writer.request_stop();
        if (!queued || queued->wait_for(1s) != std::future_status::ready) return false;
        auto cancelled = queued->get();
        if (cancelled || cancelled.error().code != ErrorCode::interrupted) return false;
        user.request_stop();
    }
    if (pending->wait_for(1s) != std::future_status::ready) return false;
    auto stopped = pending->get();
    if (stopped || stopped.error().code != ErrorCode::interrupted || !stream.open()) return false;
    if (how == Stop::executor) return static_cast<bool>((*executor)->shutdown());

    // Cancelling a read must preserve the decoder's partial frame.
    auto resume = stream.try_receive(**executor, 4s);
    if (!resume) return false;
    while (offset < bytes.size()) {
        auto written = peer->write_some_for(bytes.subspan(offset), 1s);
        if (!written || !*written) return false;
        offset += *written;
    }
    if (resume->wait_for(4s) != std::future_status::ready) return false;
    auto result = resume->get();
    return result && *result && (**result).id == frame.id &&
           (**result).payload.size() == frame.payload.size();
}
#endif
} // namespace

int main() {
    if (!round_trip()) return 1;
    if (!cancellation_and_close()) return 2;
#if defined(__linux__)
    if (!active_receive(Stop::close)) return 3;
    if (!active_receive(Stop::user)) return 4;
    if (!active_receive(Stop::executor)) return 5;
#endif
    return 0;
}
