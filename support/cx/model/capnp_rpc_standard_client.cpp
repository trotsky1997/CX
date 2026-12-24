// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>

#include <limits>
#include <utility>
#include <vector>

namespace cx::model::capnp::rpc::standard {
namespace {
ClientError error(ClientErrorCode code, const char* reason) { return {code, reason}; }
}

StandardClient::StandardClient(Send send) : StandardClient(std::move(send), Limits{}) {}
StandardClient::StandardClient(Send send, Limits limits) : send_(std::move(send)), limits_(limits) {}
StandardClient::~StandardClient() { close(); }

ClientResult<void> StandardClient::transmit(Message message) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    try {
        if (send_ && send_(message)) return {};
    } catch (...) {}
    state_ = State::closed;
    return std::unexpected(error(ClientErrorCode::transport, "Message send failed"));
}

ClientResult<void> StandardClient::bootstrap() {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (state_ != State::idle) return std::unexpected(error(ClientErrorCode::busy, "Bootstrap already started"));
    state_ = State::bootstrapping;
    return transmit(Bootstrap{0});
}

ClientResult<StandardClient::Question> StandardClient::submit_target(
    Target target, std::uint64_t interface_id, std::uint16_t method_id, Payload parameters) {
    if (calls_.size() >= limits_.max_pending) return std::unexpected(error(ClientErrorCode::busy, "Pending call limit reached"));
    if (next_ > std::numeric_limits<Question>::max()) return std::unexpected(error(ClientErrorCode::exhausted, "Question IDs exhausted"));
    const auto id = static_cast<Question>(next_++);
    Call call;
    call.question = id;
    call.target = std::move(target);
    call.interface_id = interface_id;
    call.method_id = method_id;
    // Keep the answer available for calls targeting its promised capabilities.
    call.no_promise_pipelining = false;
    call.parameters = std::move(parameters);
    calls_.emplace(id, std::nullopt);
    auto sent = transmit(std::move(call));
    if (!sent) { calls_.erase(id); return std::unexpected(sent.error()); }
    return id;
}

ClientResult<StandardClient::Question> StandardClient::submit(
    std::uint64_t interface_id, std::uint16_t method_id, Payload parameters) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (state_ != State::ready) return std::unexpected(error(ClientErrorCode::not_ready, "Bootstrap is incomplete"));
    return submit_target(Target{TargetKind::imported, *bootstrap_cap_, {}}, interface_id, method_id, std::move(parameters));
}

ClientResult<StandardClient::Question> StandardClient::submit_to(
    std::uint32_t capability_id, std::uint64_t interface_id, std::uint16_t method_id, Payload parameters) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (state_ != State::ready) return std::unexpected(error(ClientErrorCode::not_ready, "Bootstrap is incomplete"));
    if (!owned_caps_.contains(capability_id)) return std::unexpected(error(ClientErrorCode::invalid_message, "Capability is not owned"));
    return submit_target(Target{TargetKind::imported, capability_id, {}}, interface_id, method_id, std::move(parameters));
}

ClientResult<StandardClient::Question> StandardClient::submit_to_bootstrap(
    std::uint64_t interface_id, std::uint16_t method_id, Payload parameters) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (state_ != State::bootstrapping) return std::unexpected(error(ClientErrorCode::not_ready, "Bootstrap is not pending"));
    return submit_target(Target{TargetKind::promised_answer, 0, {}}, interface_id, method_id, std::move(parameters));
}

ClientResult<StandardClient::Question> StandardClient::submit_pipelined(
    Question parent, std::span<const std::uint16_t> pointer_fields,
    std::uint64_t interface_id, std::uint16_t method_id, Payload parameters) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (!calls_.contains(parent)) return std::unexpected(error(ClientErrorCode::invalid_message, "Unknown question"));
    Target target{TargetKind::promised_answer, parent,
        std::vector<std::uint16_t>(pointer_fields.begin(), pointer_fields.end())};
    return submit_target(std::move(target), interface_id, method_id, std::move(parameters));
}

ClientResult<void> StandardClient::finish(Question question, const Return* result, bool release_caps) {
    if (result && result->no_finish_needed) return {};
    return transmit(Finish{question, release_caps, true});
}

ClientResult<void> StandardClient::receive(Message message) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    auto* result = std::get_if<Return>(&message);
    if (!result) {
        if (auto* abort = std::get_if<RemoteException>(&message)) {
            auto reason = abort->reason;
            close();
            return std::unexpected(ClientError{ClientErrorCode::remote, std::move(reason)});
        }
        return std::unexpected(error(ClientErrorCode::invalid_message, "Expected a return"));
    }
    if (result->answer == 0) {
        if (state_ != State::bootstrapping) return std::unexpected(error(ClientErrorCode::invalid_message, "Unexpected bootstrap return"));
        if (result->kind != ReturnKind::results) {
            auto sent = finish(0, result, true);
            state_ = State::closed;
            if (!sent) return sent;
            if (result->kind == ReturnKind::canceled) return std::unexpected(error(ClientErrorCode::canceled, "Bootstrap canceled"));
            return std::unexpected(ClientError{ClientErrorCode::remote, result->exception.reason});
        }
        const auto& p = result->results;
        if (!p.content_is_capability || p.capability_index >= p.capabilities.size() ||
            p.capabilities[p.capability_index].kind != CapabilityKind::sender_hosted ||
            p.capabilities.size() != 1) {
            auto sent = finish(0, result, true);
            state_ = State::closed;
            if (!sent) return sent;
            return std::unexpected(error(ClientErrorCode::invalid_message, "Bootstrap did not return a hosted capability"));
        }
        bootstrap_cap_ = p.capabilities[p.capability_index].id;
        auto sent = finish(0, result, false);
        if (!sent) { bootstrap_cap_.reset(); return sent; }
        state_ = State::ready;
        return {};
    }
    auto it = calls_.find(result->answer);
    if (it == calls_.end()) {
        // Canceled questions may still return. Their Finish already requested
        // release of result capabilities, and IDs are never reused.
        if (result->answer < next_) return {};
        return std::unexpected(error(ClientErrorCode::invalid_message, "Unknown answer"));
    }
    if (it->second) return std::unexpected(error(ClientErrorCode::invalid_message, "Duplicate return"));
    it->second.emplace(std::move(*result));
    return {};
}

ClientResult<Payload> StandardClient::consume(Question question) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    auto it = calls_.find(question);
    if (it == calls_.end()) return std::unexpected(error(ClientErrorCode::invalid_message, "Unknown question"));
    if (!it->second) return std::unexpected(error(ClientErrorCode::not_ready, "Return has not arrived"));
    auto& result = *it->second;
    // Prepare accounting before committing ownership with Finish. Each
    // sender-hosted descriptor contributes one reference, including repeated IDs.
    std::map<std::uint32_t, std::uint64_t> acquired;
    if (result.kind == ReturnKind::results) {
        for (const auto& cap : result.results.capabilities) {
            if (cap.kind != CapabilityKind::sender_hosted) continue;
            auto& count = acquired[cap.id];
            const auto existing = owned_caps_.find(cap.id);
            const auto previous = existing == owned_caps_.end() ? 0 : existing->second;
            // Leave room for the independently owned bootstrap reference.
            const auto maximum = std::numeric_limits<std::uint64_t>::max() - (bootstrap_cap_ == cap.id ? 1u : 0u);
            if (count >= maximum - previous) {
                auto sent = finish(question, &result, true);
                calls_.erase(it);
                if (!sent) return std::unexpected(sent.error());
                return std::unexpected(error(ClientErrorCode::exhausted, "Capability reference count exhausted"));
            }
            ++count;
        }
    }
    auto sent = finish(question, &result, result.kind != ReturnKind::results);
    if (!sent) { calls_.erase(it); return std::unexpected(sent.error()); }
    Return owned = std::move(result);
    calls_.erase(it);
    if (owned.kind == ReturnKind::canceled) return std::unexpected(error(ClientErrorCode::canceled, "Call canceled"));
    if (owned.kind == ReturnKind::exception) return std::unexpected(ClientError{ClientErrorCode::remote, std::move(owned.exception.reason)});
    for (const auto& [id, count] : acquired) owned_caps_[id] += count;
    return std::move(owned.results);
}

ClientResult<void> StandardClient::cancel(Question question) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    auto it = calls_.find(question);
    if (it == calls_.end()) return std::unexpected(error(ClientErrorCode::invalid_message, "Unknown question"));
    auto sent = finish(question, it->second ? &*it->second : nullptr, true);
    calls_.erase(it);
    return sent;
}

ClientResult<void> StandardClient::release(std::uint32_t id, std::uint32_t count) {
    if (state_ == State::closed) return std::unexpected(error(ClientErrorCode::closed, "Client is closed"));
    if (count == 0) return std::unexpected(error(ClientErrorCode::invalid_message, "Release count must be positive"));
    auto it = owned_caps_.find(id);
    if (it == owned_caps_.end() || count > it->second)
        return std::unexpected(error(ClientErrorCode::invalid_message, "Capability reference count is not owned"));
    auto sent = transmit(Release{id, count});
    if (!sent) return sent;
    it->second -= count;
    if (it->second == 0) owned_caps_.erase(it);
    return {};
}

void StandardClient::close() noexcept {
    try {
        if (state_ != State::closed) {
            if (state_ == State::bootstrapping) (void)finish(0, nullptr, true);
            for (const auto& [id, result] : calls_) {
                if (state_ == State::closed) break;
                (void)finish(id, result ? &*result : nullptr, true);
            }
            for (const auto& [id, count] : owned_caps_) {
                auto remaining = count;
                while (remaining && state_ != State::closed) {
                    const auto part = static_cast<std::uint32_t>(remaining > std::numeric_limits<std::uint32_t>::max()
                        ? std::numeric_limits<std::uint32_t>::max() : remaining);
                    if (!transmit(Release{id, part})) break;
                    remaining -= part;
                }
            }
            if (bootstrap_cap_ && state_ != State::closed) (void)transmit(Release{*bootstrap_cap_, 1});
        }
    } catch (...) {}
    state_ = State::closed;
    calls_.clear();
    owned_caps_.clear();
    bootstrap_cap_.reset();
}

} // namespace cx::model::capnp::rpc::standard
