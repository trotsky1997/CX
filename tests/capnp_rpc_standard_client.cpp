// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>

#include <cassert>
#include <cstdint>
#include <variant>
#include <vector>

using namespace cx::model::capnp::rpc::standard;

namespace {
struct Application {
    std::vector<Bootstrap> bootstraps;
    std::vector<Call> calls;
    std::vector<Finish> finishes;
    std::vector<Release> releases;
    bool fail = false;

    bool send(const Message& message) {
        if (fail) return false;
        if (auto p = std::get_if<Bootstrap>(&message)) bootstraps.push_back(*p);
        else if (auto p = std::get_if<Call>(&message)) {
            Call owned;
            owned.question=p->question;
            owned.target=p->target;
            owned.interface_id=p->interface_id;
            owned.method_id=p->method_id;
            owned.no_promise_pipelining=p->no_promise_pipelining;
            owned.parameters.content=p->parameters.content.clone();
            owned.parameters.content_is_capability=p->parameters.content_is_capability;
            owned.parameters.capability_index=p->parameters.capability_index;
            owned.parameters.capabilities=p->parameters.capabilities;
            calls.push_back(std::move(owned));
        }
        else if (auto p = std::get_if<Finish>(&message)) finishes.push_back(*p);
        else if (auto p = std::get_if<Release>(&message)) releases.push_back(*p);
        else return false;
        return true;
    }
    void answer_bootstrap(StandardClient& client) {
        Return response;
        response.answer = bootstraps.back().question;
        response.results.content_is_capability = true;
        response.results.capabilities.push_back({CapabilityKind::sender_hosted, 42, {}});
        auto received = client.receive(std::move(response));
        assert(received);
    }
};

void lifecycle() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); }, {1});
    auto early = client.submit(123, 7, {});
    assert(!early && early.error().code == ClientErrorCode::not_ready);
    auto started = client.bootstrap();
    assert(started && app.bootstraps.size() == 1 && app.bootstraps[0].question == 0);
    app.answer_bootstrap(client);
    assert(client.state() == StandardClient::State::ready);
    assert(app.finishes.size() == 1 && !app.finishes[0].release_result_caps);

    auto question = client.submit(123, 7, {});
    assert(question && app.calls.size() == 1);
    assert(app.calls[0].target.kind == TargetKind::imported && app.calls[0].target.id == 42);
    assert(app.calls[0].interface_id == 123 && app.calls[0].method_id == 7);
    auto full = client.submit(123, 8, {});
    assert(!full && full.error().code == ClientErrorCode::busy);
    auto waiting = client.consume(*question);
    assert(!waiting && waiting.error().code == ClientErrorCode::not_ready);

    Return response;
    response.answer = *question;
    response.results.capabilities.push_back({CapabilityKind::sender_hosted, 99, {}});
    auto received = client.receive(std::move(response));
    assert(received);
    auto result = client.consume(*question);
    assert(result && result->capabilities.size() == 1 && result->capabilities[0].id == 99);
    assert(app.finishes.back().question == *question && !app.finishes.back().release_result_caps);
    auto released = client.release(result->capabilities[0].id);
    assert(released && app.releases.back().id == 99);
    client.close();
    assert(app.releases.back().id == 42 && app.releases.back().reference_count == 1);
    assert(!client.submit(123, 7, {}));
}

void cancellation_and_errors() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); }, {1});
    assert(client.bootstrap());
    app.answer_bootstrap(client);
    auto first = client.submit(1, 2, {});
    assert(first);
    assert(client.cancel(*first));
    assert(app.finishes.back().question == *first && app.finishes.back().release_result_caps);
    Return late;
    late.answer = *first;
    assert(client.receive(std::move(late)));
    auto second = client.submit(1, 3, {});
    assert(second && *second != *first);
    Return failure;
    failure.answer = *second;
    failure.kind = ReturnKind::exception;
    failure.exception.reason = "application rejected request";
    assert(client.receive(std::move(failure)));
    auto result = client.consume(*second);
    assert(!result && result.error().code == ClientErrorCode::remote);
    assert(result.error().reason == "application rejected request");
    auto third = client.submit(1, 4, {});
    assert(third);
    app.fail = true;
    auto canceled = client.cancel(*third);
    assert(!canceled && canceled.error().code == ClientErrorCode::transport);
    assert(client.state() == StandardClient::State::closed);
    client.close();
    assert(client.pending() == 0);
}

void invalid_bootstrap() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    assert(client.bootstrap());
    Return malformed;
    malformed.answer = 0;
    auto result = client.receive(std::move(malformed));
    assert(!result && result.error().code == ClientErrorCode::invalid_message);
    assert(client.state() == StandardClient::State::closed);
    assert(app.finishes.size() == 1 && app.finishes[0].release_result_caps);
}
}

int main() {
    lifecycle();
    cancellation_and_errors();
    invalid_bootstrap();
}
