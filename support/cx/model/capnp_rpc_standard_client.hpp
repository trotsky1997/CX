// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_rpc_wire_contract.hpp>
#include <cx/model/capnp_service_binding.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace cx::model::capnp::rpc::standard {

enum class ClientErrorCode { closed, not_ready, busy, invalid_message, transport, canceled, remote, encoding, exhausted };
struct ClientError {
    ClientErrorCode code;
    std::string reason;
};
template<class T> using ClientResult = std::expected<T, ClientError>;

// Caller-pumped and serialized. The callback must consume or copy the message
// before returning and must not reenter this client. False indicates send failure.
class StandardClient {
public:
    using Send = std::function<bool(const Message&)>;
    using Question = std::uint32_t;
    struct Limits { std::size_t max_pending = 128; };
    enum class State { idle, bootstrapping, ready, closed };

    explicit StandardClient(Send send);
    StandardClient(Send send, Limits limits);
    ~StandardClient();
    StandardClient(const StandardClient&) = delete;
    StandardClient& operator=(const StandardClient&) = delete;

    [[nodiscard]] ClientResult<void> bootstrap();
    [[nodiscard]] ClientResult<Question> submit(std::uint64_t interface_id,
        std::uint16_t method_id, Payload parameters);
    // The ID must be a sender-hosted capability from a consumed successful result.
    [[nodiscard]] ClientResult<Question> submit_to(std::uint32_t capability_id,
        std::uint64_t interface_id, std::uint16_t method_id, Payload parameters);
    // Submit to the root answer while bootstrap is pending.
    [[nodiscard]] ClientResult<Question> submit_to_bootstrap(std::uint64_t interface_id,
        std::uint16_t method_id, Payload parameters);
    // Target a capability in an outstanding answer. Each field selects a
    // pointer field in the preceding struct; an empty path targets the root.
    // The parent may be awaiting its return or have an unconsumed return.
    // The path is copied before this function returns.
    [[nodiscard]] ClientResult<Question> submit_pipelined(Question parent,
        std::span<const std::uint16_t> pointer_fields, std::uint64_t interface_id,
        std::uint16_t method_id, Payload parameters);
    [[nodiscard]] ClientResult<void> receive(Message message);
    // A pending question remains available after a not_ready result.
    [[nodiscard]] ClientResult<Payload> consume(Question question);
    [[nodiscard]] ClientResult<void> cancel(Question question);
    // Release owned result references. Bootstrap ownership is held by the client.
    [[nodiscard]] ClientResult<void> release(std::uint32_t id, std::uint32_t count = 1);
    void close() noexcept;
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] std::size_t pending() const noexcept { return calls_.size(); }

private:
    Send send_;
    Limits limits_;
    State state_ = State::idle;
    std::uint64_t next_ = 1;
    std::optional<std::uint32_t> bootstrap_cap_;
    std::map<std::uint32_t, std::uint64_t> owned_caps_;
    std::map<Question, std::optional<Return>> calls_;
    [[nodiscard]] ClientResult<void> transmit(Message message);
    [[nodiscard]] ClientResult<Question> submit_target(Target target, std::uint64_t interface_id,
        std::uint16_t method_id, Payload parameters);
    [[nodiscard]] ClientResult<void> finish(Question question, const Return* result, bool release_caps);
};

// Request encoding uses the project's model binding. The response decoder
// receives an owning wire payload and determines the application's response type.
template<binding_impl::BoundModel Request, class Response>
class TypedStandardClient {
public:
    using Decode = std::function<ClientResult<Response>(Payload)>;
    TypedStandardClient(StandardClient& client, Decode decode,
                        binding_impl::CodecOptions options = {})
        : client_(client), decode_(std::move(decode)), options_(options) {}

    [[nodiscard]] ClientResult<StandardClient::Question> submit(
        std::uint64_t interface_id, std::uint16_t method_id, const Request& request) {
        auto encoded = binding_impl::encode_model(request, options_);
        if (!encoded) return std::unexpected(ClientError{ClientErrorCode::encoding, encoded.error().json()});
        Payload parameters;
        parameters.content = std::move(*encoded);
        return client_.submit(interface_id, method_id, std::move(parameters));
    }

    [[nodiscard]] ClientResult<Response> consume(StandardClient::Question question) {
        if (!decode_) return std::unexpected(ClientError{ClientErrorCode::encoding, "Response decoder is empty"});
        auto result = client_.consume(question);
        if (!result) return std::unexpected(result.error());
        return decode_(std::move(*result));
    }
private:
    StandardClient& client_;
    Decode decode_;
    binding_impl::CodecOptions options_;
};

} // namespace cx::model::capnp::rpc::standard
