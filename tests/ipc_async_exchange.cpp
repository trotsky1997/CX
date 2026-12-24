// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_exchange.hpp>

#include <chrono>
#include <filesystem>
#include <future>
#include <random>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
using namespace cx::ipc;

Result<Endpoint> test_endpoint() {
    std::random_device random;
    const auto name = "cx-exchange-" + std::to_string(random()) + "-" + std::to_string(random());
#ifdef _WIN32
    return Endpoint::named_pipe(name);
#else
    return Endpoint::unix_socket((std::filesystem::temp_directory_path() / name).string());
#endif
}

Frame request_frame() {
    Frame request;
    request.kind = FrameKind::request;
    request.id = 42;
    return request;
}

bool round_trip(FrameKind kind, bool matching) {
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    auto listener = Listener::listen(*endpoint);
    if (!listener) return false;
    std::promise<bool> server_result;
    auto server_done = server_result.get_future();
    std::jthread server([listener = std::move(*listener), kind, matching,
                         result = std::move(server_result)](std::stop_token stop) mutable {
        bool ok = false;
        try {
            auto connection = listener.accept_for(3s, stop);
            if (connection) {
                MessageStream stream(std::move(*connection));
                auto incoming = stream.receive_for(3s, stop);
                if (incoming && *incoming && (**incoming).kind == FrameKind::request) {
                    Frame reply;
                    reply.kind = kind;
                    reply.id = (**incoming).id + (matching ? 0 : 1);
                    ok = static_cast<bool>(stream.send_for(reply, 3s, stop));
                }
            }
        } catch (...) {
            ok = false;
        }
        result.set_value(ok);
    });
    auto executor = cx::async::Executor::create(1, 2);
    if (!executor) return false;
    ExchangeOptions options;
    options.timeout = 3s;
    auto submitted = try_submit_exchange(**executor, *endpoint, request_frame(), options);
    if (!submitted) return false;
    auto& future = *submitted;
    if (future.wait_for(5s) != std::future_status::ready) {
        (*executor)->request_stop();
        return false;
    }
    auto reply = future.get();
    const bool correct = matching ? (reply && reply->kind == kind && reply->id == 42)
                                  : (!reply && reply.error().code == ErrorCode::invalid_frame);
    const bool served = server_done.wait_for(4s) == std::future_status::ready && server_done.get();
    return correct && served;
}

bool cancelled(bool executor_cancel) {
    auto executor = cx::async::Executor::create(1, 2);
    if (!executor) return false;
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    std::stop_source source;
    if (executor_cancel) (*executor)->request_stop();
    else source.request_stop();
    auto submitted = try_submit_exchange(**executor, *endpoint, request_frame(), {}, source.get_token());
    if (!submitted) return false;
    if (submitted->wait_for(2s) != std::future_status::ready) return false;
    auto reply = submitted->get();
    return !reply && reply.error().code == ErrorCode::interrupted;
}

bool queue_timeout() {
    auto executor = cx::async::Executor::create(1, 2);
    if (!executor) return false;
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    std::promise<void> started;
    auto ready = started.get_future();
    std::promise<void> release;
    auto gate = release.get_future().share();
    auto blocker = (*executor)->try_submit([&started, gate](std::stop_token) {
        started.set_value();
        gate.wait_for(3s);
    });
    if (!blocker || ready.wait_for(2s) != std::future_status::ready) return false;
    ExchangeOptions options;
    options.timeout = 1ms;
    auto submitted = try_submit_exchange(**executor, *endpoint, request_frame(), options);
    std::this_thread::sleep_for(10ms);
    release.set_value();
    if (!submitted || submitted->wait_for(2s) != std::future_status::ready) return false;
    auto reply = submitted->get();
    return !reply && reply.error().code == ErrorCode::timeout;
}

bool backpressure() {
    auto executor = cx::async::Executor::create(1, 1);
    if (!executor) return false;
    auto endpoint = test_endpoint();
    if (!endpoint) return false;
    std::promise<void> started;
    auto ready = started.get_future();
    std::promise<void> release;
    auto gate = release.get_future().share();
    auto blocker = (*executor)->try_submit([&started, gate](std::stop_token) {
        started.set_value();
        gate.wait_for(3s);
    });
    if (!blocker || ready.wait_for(2s) != std::future_status::ready) return false;
    std::stop_source stop;
    stop.request_stop();
    auto queued = try_submit_exchange(**executor, *endpoint, request_frame(), {}, stop.get_token());
    auto full = try_submit_exchange(**executor, *endpoint, request_frame());
    release.set_value();
    return queued && !full && full.error() == cx::async::ExecutorError::full;
}

} // namespace

int main() {
    if (!round_trip(FrameKind::response, true)) return 1;
    if (!round_trip(FrameKind::error, true)) return 2;
    if (!round_trip(FrameKind::response, false)) return 3;
    if (!round_trip(FrameKind::notification, true)) return 4;
    if (!cancelled(false)) return 5;
    if (!cancelled(true)) return 6;
    if (!queue_timeout()) return 7;
    if (!backpressure()) return 8;
    return 0;
}
