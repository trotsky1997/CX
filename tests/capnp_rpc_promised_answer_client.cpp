// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>

#include <array>
#include <cassert>
#include <cstdint>
#include <span>
#include <utility>
#include <variant>
#include <vector>

using namespace cx::model::capnp::rpc::standard;

namespace {
struct Application {
    std::vector<Message> messages;
    bool fail = false;

    bool send(const Message& message) {
        if (fail) return false;
        if(const auto* call=std::get_if<Call>(&message)) {
            Call owned;
            owned.question=call->question;
            owned.target=call->target;
            owned.interface_id=call->interface_id;
            owned.method_id=call->method_id;
            owned.no_promise_pipelining=call->no_promise_pipelining;
            owned.parameters.content=call->parameters.content.clone();
            owned.parameters.content_is_capability=call->parameters.content_is_capability;
            owned.parameters.capability_index=call->parameters.capability_index;
            owned.parameters.capabilities=call->parameters.capabilities;
            messages.emplace_back(std::move(owned));
        } else if(const auto* bootstrap=std::get_if<Bootstrap>(&message)) messages.emplace_back(*bootstrap);
        else if(const auto* finish=std::get_if<Finish>(&message)) messages.emplace_back(*finish);
        else if(const auto* release=std::get_if<Release>(&message)) messages.emplace_back(*release);
        else return false;
        return true;
    }

    const Call& last_call() const { return std::get<Call>(messages.back()); }
    const Finish& last_finish() const { return std::get<Finish>(messages.back()); }

    void bootstrap(StandardClient& client) {
        auto started = client.bootstrap();
        assert(started);
        assert(std::get<Bootstrap>(messages.back()).question == 0);
        Return response;
        response.answer = 0;
        response.results.content_is_capability = true;
        response.results.capabilities.push_back({CapabilityKind::sender_hosted, 42, {}});
        auto received = client.receive(std::move(response));
        assert(received);
        assert(last_finish().question == 0 && !last_finish().release_result_caps);
    }

    void return_cap(StandardClient& client, StandardClient::Question question, std::uint32_t id) {
        Return response;
        response.answer = question;
        response.results.content_is_capability = true;
        response.results.capabilities.push_back({CapabilityKind::sender_hosted, id, {}});
        auto received = client.receive(std::move(response));
        assert(received);
    }
};

void pending_and_returned_parents() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    app.bootstrap(client);
    auto parent = client.submit(123, 7, {});
    assert(parent);
    assert(app.last_call().target.kind == TargetKind::imported);
    assert(app.last_call().target.id == 42);
    assert(!app.last_call().no_promise_pipelining);

    std::array<std::uint16_t, 3> fields{2, 0, 5};
    auto child = client.submit_pipelined(*parent, fields, 456, 9, {});
    assert(child && *child != *parent);
    fields[0] = 99;
    {
        const auto& call = app.last_call();
        assert(call.question == *child);
        assert(call.target.kind == TargetKind::promised_answer && call.target.id == *parent);
        assert((call.target.pointer_fields == std::vector<std::uint16_t>{2, 0, 5}));
        assert(call.interface_id == 456 && call.method_id == 9);
        assert(!call.no_promise_pipelining);
    }
    auto waiting = client.consume(*parent);
    assert(!waiting && waiting.error().code == ClientErrorCode::not_ready);

    app.return_cap(client, *parent, 99);
    const auto before = app.messages.size();
    auto root_child = client.submit_pipelined(*parent, {}, 789, 3, {});
    assert(root_child && app.messages.size() == before + 1);
    assert(app.last_call().target.kind == TargetKind::promised_answer);
    assert(app.last_call().target.id == *parent && app.last_call().target.pointer_fields.empty());
    assert(client.pending() == 3);
    auto result = client.consume(*parent);
    assert(result && result->capabilities[0].id == 99);
    assert(app.last_finish().question == *parent && !app.last_finish().release_result_caps);

    const auto after_finish = app.messages.size();
    auto rejected = client.submit_pipelined(*parent, {}, 1, 1, {});
    assert(!rejected && rejected.error().code == ClientErrorCode::invalid_message);
    assert(app.messages.size() == after_finish);

    app.return_cap(client, *child, 100);
    auto grandchild = client.submit_pipelined(*child, {}, 10, 4, {});
    assert(grandchild && app.last_call().target.id == *child);
    auto child_result = client.consume(*child);
    assert(child_result && child_result->capabilities[0].id == 100);
    auto released = client.release(99);
    assert(released && std::get<Release>(app.messages.back()).id == 99);
    assert(client.release(100));
    client.close();
    assert(client.pending() == 0);
}

void canceled_and_unknown_parents() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    app.bootstrap(client);
    auto parent = client.submit(1, 2, {});
    assert(parent);
    auto child = client.submit_pipelined(*parent, {}, 3, 4, {});
    assert(child);
    auto canceled = client.cancel(*parent);
    assert(canceled && app.last_finish().question == *parent && app.last_finish().release_result_caps);
    const auto before = app.messages.size();
    auto rejected = client.submit_pipelined(*parent, {}, 5, 6, {});
    assert(!rejected && rejected.error().code == ClientErrorCode::invalid_message);
    auto unknown = client.submit_pipelined(0, {}, 5, 6, {});
    assert(!unknown && unknown.error().code == ClientErrorCode::invalid_message);
    auto future = client.submit_pipelined(0xffffffffu, {}, 5, 6, {});
    assert(!future && future.error().code == ClientErrorCode::invalid_message);
    assert(app.messages.size() == before);
    app.return_cap(client, *parent, 123);
    assert(app.messages.size() == before);
    app.return_cap(client, *child, 124);
    auto result = client.consume(*child);
    assert(result && result->capabilities[0].id == 124);
    assert(client.release(124));

    auto returned = client.submit(1, 2, {});
    assert(returned);
    app.return_cap(client, *returned, 125);
    assert(client.cancel(*returned));
    assert(app.last_finish().question == *returned && app.last_finish().release_result_caps);
    const auto after_cancel = app.messages.size();
    auto rejected_returned = client.submit_pipelined(*returned, {}, 1, 2, {});
    assert(!rejected_returned && rejected_returned.error().code == ClientErrorCode::invalid_message);
    assert(app.messages.size() == after_cancel);
}

void limits_and_transport() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); }, {1});
    app.bootstrap(client);
    auto parent = client.submit(1, 2, {});
    assert(parent);
    const auto before = app.messages.size();
    const std::array<std::uint16_t, 1> fields{1};
    auto full = client.submit_pipelined(*parent, fields, 3, 4, {});
    assert(!full && full.error().code == ClientErrorCode::busy);
    assert(app.messages.size() == before && client.pending() == 1);
    assert(client.cancel(*parent));
    auto next = client.submit(1, 2, {});
    assert(next);
    app.fail = true;
    auto busy = client.submit_pipelined(*next, fields, 3, 4, {});
    assert(!busy && busy.error().code == ClientErrorCode::busy);
    auto canceled = client.cancel(*next);
    assert(!canceled && canceled.error().code == ClientErrorCode::transport);
    auto closed = client.submit_pipelined(*next, fields, 3, 4, {});
    assert(!closed && closed.error().code == ClientErrorCode::closed);
    client.close();
    assert(client.pending() == 0);

    Application failing;
    StandardClient other([&](const Message& m) { return failing.send(m); });
    failing.bootstrap(other);
    auto p = other.submit(1, 2, {});
    assert(p);
    failing.fail = true;
    auto failed = other.submit_pipelined(*p, fields, 3, 4, {});
    assert(!failed && failed.error().code == ClientErrorCode::transport);
    assert(other.state() == StandardClient::State::closed && other.pending() == 1);
    other.close();
    assert(other.pending() == 0);
}

void bootstrap_pipeline() {
    Application app;
    StandardClient client([&](const Message& m) { return app.send(m); });
    assert(client.bootstrap());
    auto parent = client.submit_to_bootstrap(11, 12, {});
    assert(parent && !app.last_call().no_promise_pipelining);
    assert(app.last_call().target.kind == TargetKind::promised_answer && app.last_call().target.id == 0);
    const std::array<std::uint16_t, 2> fields{0, 3};
    auto child = client.submit_pipelined(*parent, fields, 13, 14, {});
    assert(child && app.last_call().target.id == *parent);
    assert((app.last_call().target.pointer_fields == std::vector<std::uint16_t>{0, 3}));
    Return bootstrap;
    bootstrap.answer = 0;
    bootstrap.results.content_is_capability = true;
    bootstrap.results.capabilities.push_back({CapabilityKind::sender_hosted, 42, {}});
    assert(client.receive(std::move(bootstrap)));
    assert(client.state() == StandardClient::State::ready);
    Return failure;
    failure.answer = *parent;
    failure.kind = ReturnKind::exception;
    failure.exception.reason = "remote failure";
    assert(client.receive(std::move(failure)));
    auto result = client.consume(*parent);
    assert(!result && result.error().code == ClientErrorCode::remote);
    assert(result.error().reason == "remote failure");
    const auto before = app.messages.size();
    auto rejected = client.submit_pipelined(*parent, fields, 1, 2, {});
    assert(!rejected && rejected.error().code == ClientErrorCode::invalid_message);
    assert(app.messages.size() == before);
    assert(client.cancel(*child));
}
}

int main() {
    pending_and_returned_parents();
    canceled_and_unknown_parents();
    limits_and_transport();
    bootstrap_pipeline();
}
