// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_dispatch.hpp>
#include <cx/model/capnp_rpc_refs.hpp>
#include <cx/model/capnp_rpc_standard_questions.hpp>
#include <cx/model/capnp_rpc_standard_export_payload.hpp>
#include <cx/model/capnp_rpc_result_capability_path.hpp>
#include <functional>
#include <map>

namespace cx::model::capnp::rpc::standard {

// An application can explicitly return existing local capability IDs.
// Its original table references remain caller-owned.
struct ExportedCallResult {
    ::cx::Buffer content;
    std::vector<CapabilityId> capabilities;
    bool root_capability = false;
};

class ExportingCapability : public Capability {
public:
    virtual std::expected<ExportedCallResult, Error> call_exported(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) = 0;
    std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) final;
};

// One caller-owned, serialized, two-party connection. The application owns
// the table and bootstrap capability; Send must consume or copy the message
// synchronously and must not reenter the server.
class StandardServer {
public:
    using Send = std::function<bool(const Message&)>;
    struct Limits {
        std::size_t max_pending = 128;
        LocalDispatcher::Limits dispatch{};
        std::size_t max_exports = 128;
        std::size_t max_result_capabilities = 64;
        wire::Limits result_path{};
    };

    StandardServer(CapabilityTable&, CapabilityId bootstrap, Send);
    StandardServer(CapabilityTable&, CapabilityId bootstrap, Send, Limits);
    ~StandardServer() { close(); }
    StandardServer(const StandardServer&) = delete;
    StandardServer& operator=(const StandardServer&) = delete;

    [[nodiscard]] std::expected<void, Error> receive(const Message&, std::stop_token = {});
    [[nodiscard]] std::size_t pending() const { return questions_.incoming_count(); }
    [[nodiscard]] std::size_t exports() const { return references_.export_count(); }
    [[nodiscard]] bool closed() const { return questions_.closed(); }
    void close() noexcept;

private:
    static constexpr std::uint32_t bootstrap_wire_id = 1;
    CapabilityTable& table_;
    Limits limits_;
    CapabilityId bootstrap_;
    Send send_;
    Questions questions_;
    CapabilityRefs references_;
    PayloadExporter exporter_;
    LocalDispatcher dispatcher_;
    // Own the published payload and its descriptor indices until Finish.
    // Export references themselves are managed by the exporter.
    std::map<std::uint32_t, Payload> pipeline_answers_;

    [[nodiscard]] std::expected<void, Error> bootstrap(const Bootstrap&);
    [[nodiscard]] std::expected<void, Error> call(const Call&, std::stop_token);
    [[nodiscard]] std::expected<void, Error> finish(const Finish&);
    [[nodiscard]] std::expected<void, Error> release(const Release&);
    [[nodiscard]] std::expected<CapabilityId, Error> target(const Target&) const;
    [[nodiscard]] std::expected<void, Error> reply(Questions::Handle, Return, bool allow_pipeline = true);
    [[nodiscard]] std::expected<void, Error> reject(Questions::Handle, Error);
    [[nodiscard]] std::expected<void, Error> protocol_error(Error);
};
}
