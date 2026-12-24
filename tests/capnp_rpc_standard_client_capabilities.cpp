// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>

#include <cassert>
#include <cstdint>
#include <utility>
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

    void answer_bootstrap(StandardClient& client, std::uint32_t id = 42) {
        Return response;
        response.answer = bootstraps.back().question;
        response.results.content_is_capability = true;
        response.results.capabilities.push_back({CapabilityKind::sender_hosted, id, {}});
        auto received = client.receive(std::move(response));
        assert(received);
    }

    void answer_caps(StandardClient& client, StandardClient::Question question,
                     std::vector<CapabilityDescriptor> caps) {
        Return response;
        response.answer = question;
        response.results.capabilities = std::move(caps);
        auto received = client.receive(std::move(response));
        assert(received);
    }
};

void owned_results() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    auto started = client.bootstrap();
    assert(started);
    app.answer_bootstrap(client);
    auto root = client.submit(123, 7, {});
    assert(root && app.calls.back().target.id == 42);
    auto unowned = client.submit_to(99, 123, 8, {});
    assert(!unowned && unowned.error().code == ClientErrorCode::invalid_message);
    app.answer_caps(client, *root, {{CapabilityKind::sender_hosted, 99, {}},
                                 {CapabilityKind::sender_hosted, 99, {}},
                                 {CapabilityKind::sender_hosted, 100, {}}});
    auto premature = client.submit_to(99, 123, 8, {});
    assert(!premature);
    auto result = client.consume(*root);
    assert(result && result->capabilities.size() == 3);
    assert(!app.finishes.back().release_result_caps);
    auto call = client.submit_to(99, 456, 9, {});
    assert(call && app.calls.back().target.kind == TargetKind::imported);
    assert(app.calls.back().target.id == 99 && app.calls.back().target.pointer_fields.empty());
    assert(app.calls.back().interface_id == 456 && app.calls.back().method_id == 9);
    auto excessive = client.release(99, 3);
    assert(!excessive && app.releases.empty());
    auto zero = client.release(99, 0);
    assert(!zero);
    auto released = client.release(99);
    assert(released && app.releases.back().reference_count == 1);
    auto canceled = client.cancel(*call);
    assert(canceled && app.finishes.back().release_result_caps);
    released = client.release(99);
    assert(released);
    auto gone = client.submit_to(99, 1, 1, {});
    assert(!gone);
    client.close();
    assert(app.releases.size() == 4);
    assert(app.releases[2].id == 100 && app.releases[2].reference_count == 1);
    assert(app.releases[3].id == 42 && app.releases[3].reference_count == 1);
}

void pending_bootstrap() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); }, {1});
    auto idle = client.submit_to_bootstrap(1, 2, {});
    assert(!idle && idle.error().code == ClientErrorCode::not_ready);
    auto started = client.bootstrap();
    assert(started);
    auto normal = client.submit(1, 2, {});
    assert(!normal && normal.error().code == ClientErrorCode::not_ready);
    auto pipelined = client.submit_to_bootstrap(17, 3, {});
    assert(pipelined && app.calls.back().target.kind == TargetKind::promised_answer);
    assert(app.calls.back().target.id == 0 && app.calls.back().target.pointer_fields.empty());
    assert(!app.calls.back().no_promise_pipelining);
    auto full = client.submit_to_bootstrap(17, 4, {});
    assert(!full && full.error().code == ClientErrorCode::busy);
    app.answer_bootstrap(client);
    auto ready = client.submit_to_bootstrap(17, 4, {});
    assert(!ready && ready.error().code == ClientErrorCode::not_ready);
    app.answer_caps(client, *pipelined, {{CapabilityKind::sender_hosted, 42, {}}});
    auto result = client.consume(*pipelined);
    assert(result);
    client.close();
    assert(app.releases.size() == 2);
    assert(app.releases[0].id == 42 && app.releases[1].id == 42);
}

void canceled_and_failed_results() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    auto started = client.bootstrap();
    assert(started);
    app.answer_bootstrap(client);
    auto question = client.submit(1, 2, {});
    assert(question);
    app.answer_caps(client, *question, {{CapabilityKind::sender_hosted, 77, {}}});
    auto canceled = client.cancel(*question);
    assert(canceled && app.finishes.back().release_result_caps);
    assert(!client.release(77));
    auto next = client.submit(1, 3, {});
    assert(next);
    Return failure;
    failure.answer = *next;
    failure.kind = ReturnKind::exception;
    failure.exception.reason = "application rejected request";
    failure.results.capabilities.push_back({CapabilityKind::sender_hosted, 88, {}});
    auto received = client.receive(std::move(failure));
    assert(received);
    auto result = client.consume(*next);
    assert(!result && result.error().code == ClientErrorCode::remote);
    assert(result.error().reason == "application rejected request");
    assert(app.finishes.back().release_result_caps && !client.release(88));
    client.close();
    assert(app.releases.size() == 1 && app.releases[0].id == 42);
}

void send_failure() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    auto started = client.bootstrap();
    assert(started);
    app.answer_bootstrap(client);
    auto question = client.submit(1, 2, {});
    assert(question);
    app.answer_caps(client, *question, {{CapabilityKind::sender_hosted, 99, {}}});
    auto result = client.consume(*question);
    assert(result);
    app.fail = true;
    auto released = client.release(99);
    assert(!released && released.error().code == ClientErrorCode::transport);
    assert(client.state() == StandardClient::State::closed);
    client.close();
    assert(client.pending() == 0);
}
}

int main() {
    owned_results();
    pending_bootstrap();
    canceled_and_failed_results();
    send_failure();
}
