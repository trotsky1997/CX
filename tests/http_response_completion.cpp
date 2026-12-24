// SPDX-License-Identifier: Apache-2.0
#include <cx/http/exchange.hpp>
#include <cx/net/endpoint.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using namespace cx;
using namespace cx::http;
template<class T> void require(const T& value) { if (!value) throw std::runtime_error("response completion expectation failed"); }
static_assert(std::is_aggregate_v<Response>);

void shared_one_shot_and_aggregate() {
    Response old{200, "OK", "HTTP/1.1", Headers{}, std::vector<std::byte>{}, std::nullopt};
    require(!old.completion && old.completion.status() == CompletionStatus::absent);
    require(!ResponseCompletion::own(static_cast<void(*)()>(nullptr)));
    int calls = 0;
    auto completion = ResponseCompletion::own([&] { ++calls; });
    auto copy = completion;
    require(completion.complete() && !copy.complete() && !copy.cancel());
    require(calls == 1 && copy.status() == CompletionStatus::completed);
    completion = ResponseCompletion::own([&] {
        require(completion.status() == CompletionStatus::running);
        require(!completion.complete() && !completion.cancel());
        ++calls;
        throw 42;
    });
    require(completion.complete() && calls == 2 && completion.status() == CompletionStatus::completed);
    completion = ResponseCompletion::own([&] { ++calls; });
    copy = completion;
    { ResponseDelivery unsuccessful(completion); }
    require(copy.status() == CompletionStatus::cancelled && !copy.complete() && calls == 2);
}

void retained_lifetime_and_concurrent_consumers() {
    for (bool success : {false, true}) {
        std::vector<std::string> events;
        struct Owner {
            std::vector<std::string>& events;
            explicit Owner(std::vector<std::string>& value) : events(value) {}
            ~Owner() { events.push_back("owner.release"); }
        };
        struct Capture {
            std::weak_ptr<Owner> owner;
            std::vector<std::string>& events;
            Capture(std::weak_ptr<Owner> value, std::vector<std::string>& log) : owner(value), events(log) {}
            ~Capture() { require(!owner.expired()); events.push_back("capture.release"); }
        };
        auto owner = std::make_shared<Owner>(events);
        std::weak_ptr<Owner> weak = owner;
        auto completion = ResponseCompletion::own([capture = std::make_unique<Capture>(owner, events), &events] {
            events.push_back("run");
        });
        require(completion.retain(owner));
        owner.reset();
        auto copy = completion;
        require(success ? completion.complete() : completion.cancel());
        require(weak.expired() && !copy.complete());
        require(events == (success ? std::vector<std::string>{"run", "capture.release", "owner.release"}
                                  : std::vector<std::string>{"capture.release", "owner.release"}));
    }
    std::atomic<unsigned> calls = 0;
    auto completion = ResponseCompletion::own([&] { ++calls; });
    std::jthread first([completion] { static_cast<void>(completion.complete()); });
    std::jthread second([completion] { static_cast<void>(completion.complete()); });
    first.join(); second.join();
    require(calls == 1 && completion.status() == CompletionStatus::completed);
}

struct Pair { net::Listener listener; net::TcpStream client, server; };
Pair loopback() {
    auto listener = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listener);
    auto endpoint = listener->local_endpoint(); require(endpoint);
    auto client = net::connect(*endpoint); require(client);
    require(client->set_read_timeout(std::chrono::seconds(3)));
    require(client->set_write_timeout(std::chrono::seconds(3)));
    auto server = listener->accept(); require(server);
    return {std::move(*listener), std::move(*client), std::move(*server)};
}
struct DeliveryResult { Result<void, ExchangeError> outcome; std::string wire; };
DeliveryResult exchange(Handler handler, std::string_view requests, std::size_t count = 1) {
    auto pair = loopback();
    ServerOptions options;
    options.max_requests_per_connection = count;
    options.read_timeout = options.write_timeout = std::chrono::seconds(3);
    DeliveryResult result;
    std::jthread server([&] { result.outcome = serve_connection(std::move(pair.server), handler, options); });
    auto bytes = std::as_bytes(std::span(requests.data(), requests.size()));
    while (!bytes.empty()) {
        auto written = pair.client.write_some(bytes);
        require(written && *written && *written <= bytes.size());
        bytes = bytes.subspan(*written);
    }
    for (;;) {
        std::array<std::byte, 256> buffer;
        auto read = pair.client.read_some(MutableBytes(buffer.data(), buffer.size()));
        require(read && read->count <= buffer.size());
        for (std::size_t i = 0; i < read->count; ++i)
            result.wire.push_back(static_cast<char>(std::to_integer<unsigned char>(buffer[i])));
        if (read->eof) break;
        require(read->count);
    }
    server.join();
    return result;
}
std::vector<std::byte> bytes(std::string_view value) {
    std::vector<std::byte> result;
    for (char c : value) result.push_back(static_cast<std::byte>(c));
    return result;
}

void real_buffered_stream_and_keep_alive_completion() {
    unsigned completed = 0;
    auto result = exchange([&](const Request& request) {
        require(completed == (request.target == "/first" ? 0u : 1u));
        Response response;
        response.body = bytes(request.target);
        response.completion = ResponseCompletion::own([&] { ++completed; });
        return response;
    }, "GET /first HTTP/1.1\r\nHost: local\r\n\r\nGET /second HTTP/1.1\r\nHost: local\r\nConnection: close\r\n\r\n", 2);
    require(result.outcome && completed == 2 && result.wire.find("/first") < result.wire.find("/second"));

    unsigned calls = 0;
    ResponseCompletion observer;
    result = exchange([&](const Request&) {
        Response response;
        response.stream = ResponseStream::own([&]() -> ChunkResult {
            ++calls;
            if (calls == 1) return std::optional<std::vector<std::byte>>{bytes("one")};
            if (calls == 2) return std::optional<std::vector<std::byte>>{bytes("two")};
            return std::optional<std::vector<std::byte>>{};
        });
        require(response.stream->trailers.set("X-Finished", "yes"));
        response.completion = ResponseCompletion::own([&] { require(calls == 3); ++completed; });
        observer = response.completion;
        return response;
    }, "GET /stream HTTP/1.1\r\nHost: local\r\n\r\n");
    require(result.outcome && completed == 3 && observer.status() == CompletionStatus::completed);
    require(result.wire.find("3\r\none\r\n3\r\ntwo\r\n0\r\n") != result.wire.npos);
    require(result.wire.find("X-Finished: yes\r\n") != result.wire.npos && result.wire.ends_with("\r\n\r\n"));
}

void failed_send_pipeline_cancels_shared_work() {
    for (bool invalid_response : {false, true}) {
        unsigned ran = 0;
        std::weak_ptr<int> captured;
        ResponseCompletion observer;
        auto result = exchange([&](const Request&) {
            Response response;
            auto owned = std::make_shared<int>(1);
            captured = owned;
            response.completion = ResponseCompletion::own([owned = std::move(owned), &ran] { ++ran; });
            observer = response.completion;
            response.stream = ResponseStream::own([]() -> ChunkResult {
                return std::unexpected(ProducerError{"local fixture failure", 7});
            });
            if (invalid_response) response.body = bytes("body-and-stream");
            return response;
        }, "GET /failed HTTP/1.1\r\nHost: local\r\n\r\n");
        require(!result.outcome && ran == 0 && captured.expired());
        require(observer.status() == CompletionStatus::cancelled && !observer.complete());
    }
    unsigned producer_calls = 0, completed = 0;
    auto result = exchange([&](const Request&) {
        Response response;
        response.stream = ResponseStream::own([&]() -> ChunkResult { ++producer_calls; return std::optional<std::vector<std::byte>>{}; });
        response.completion = ResponseCompletion::own([&] { require(producer_calls == 0); ++completed; });
        return response;
    }, "HEAD /metadata HTTP/1.1\r\nHost: local\r\n\r\n");
    require(result.outcome && producer_calls == 0 && completed == 1);
}
} // namespace

int main() {
    shared_one_shot_and_aggregate();
    retained_lifetime_and_concurrent_consumers();
    real_buffered_stream_and_keep_alive_completion();
    failed_send_pipeline_cancels_shared_work();
}
