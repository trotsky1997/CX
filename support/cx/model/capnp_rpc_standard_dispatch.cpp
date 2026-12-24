// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_dispatch.hpp>
#include <utility>
#include <exception>

namespace cx::model::capnp::rpc::standard {
namespace {
Error question_error(Questions::Error error) {
    if (error == Questions::Error::capacity) return {ErrorCode::limit, "Incoming answer limit reached"};
    if (error == Questions::Error::closed) return {ErrorCode::closed, "Connection closed"};
    return {ErrorCode::failed, "Unexpected RPC question or Finish"};
}
}

std::expected<::cx::Buffer, Error> ExportingCapability::call(
    std::uint64_t interface_id, std::uint16_t method_id, ::cx::Bytes parameters, std::stop_token stop) {
    auto result = call_exported(interface_id, method_id, parameters, stop);
    if (!result) return std::unexpected(result.error());
    if (result->root_capability || !result->capabilities.empty())
        return std::unexpected(Error{ErrorCode::unsupported_method, "Capability results require standard RPC"});
    return std::move(result->content);
}

StandardServer::StandardServer(CapabilityTable& table, CapabilityId capability, Send send)
    : StandardServer(table, capability, std::move(send), Limits{}) {}

StandardServer::StandardServer(CapabilityTable& table, CapabilityId capability, Send send, Limits limits)
    : table_(table), limits_(limits), bootstrap_(capability), send_(std::move(send)), questions_(0, limits.max_pending),
      references_(table, 0, limits.max_exports), exporter_(references_, PayloadExporter::Limits{2}), dispatcher_(table, limits.dispatch) {}

std::expected<void, Error> StandardServer::protocol_error(Error error) {
    close();
    return std::unexpected(std::move(error));
}

std::expected<void, Error> StandardServer::reply(Questions::Handle handle, Return result, bool allow_pipeline) {
    Message message{std::move(result)};
    try {
        if (!send_ || !send_(message))
            return protocol_error({ErrorCode::closed, "RPC response delivery failed"});
    } catch (...) {
        return protocol_error({ErrorCode::closed, "RPC response delivery failed"});
    }
    auto& returned = std::get<Return>(message);
    auto sent = questions_.sent(handle, returned);
    if (sent != Questions::Error::none) return protocol_error(question_error(sent));
    if (allow_pipeline && returned.kind == ReturnKind::results && !returned.no_finish_needed &&
        !returned.results.capabilities.empty())
        pipeline_answers_.emplace(handle.id, std::move(returned.results));
    return {};
}

std::expected<void, Error> StandardServer::reject(Questions::Handle handle, Error error) {
    Return response;
    response.answer = handle.id;
    if (error.code == ErrorCode::cancelled) response.kind = ReturnKind::canceled;
    else {
        response.kind = ReturnKind::exception;
        response.exception.reason = std::move(error.message);
        switch (error.code) {
        case ErrorCode::limit: response.exception.type = 1; break;
        case ErrorCode::closed: response.exception.type = 2; break;
        case ErrorCode::unsupported_method: response.exception.type = 3; break;
        default: response.exception.type = 0; break;
        }
    }
    return reply(handle, std::move(response));
}

std::expected<void, Error> StandardServer::bootstrap(const Bootstrap& message) {
    auto answer = questions_.begin(message);
    if (!answer) return protocol_error(question_error(answer.error));
    auto payload = exporter_.export_capability_payload_with_id(message.question, {bootstrap_wire_id, bootstrap_});
    if (!payload) return reject(*answer.handle, payload.error());
    Return response;
    response.answer = message.question;
    response.results = std::move(*payload);
    return reply(*answer.handle, std::move(response));
}

std::expected<CapabilityId, Error> StandardServer::target(const Target& selected) const {
    if (selected.kind == TargetKind::imported) {
        auto ref = references_.lookup(ReferenceDirection::export_, selected.id);
        if (!ref) return std::unexpected(ref.error());
        return references_.resolve(*ref);
    }
    if (selected.kind != TargetKind::promised_answer)
        return std::unexpected(Error{ErrorCode::invalid_capability, "Invalid target kind"});
    const auto answer = pipeline_answers_.find(selected.id);
    if (answer == pipeline_answers_.end())
        return std::unexpected(Error{ErrorCode::invalid_capability, "Capability answer is unavailable"});
    auto capability = select_result_capability(answer->second, selected.pointer_fields, limits_.result_path);
    if (!capability)
        return std::unexpected(Error{ErrorCode::invalid_capability, "Invalid result capability path"});
    auto ref = references_.lookup(ReferenceDirection::export_, capability->sender_hosted_id);
    if (!ref) return std::unexpected(ref.error());
    return references_.resolve(*ref);
}

std::expected<void, Error> StandardServer::call(const Call& message, std::stop_token stop) {
    auto answer = questions_.begin(message);
    if (!answer) return protocol_error(question_error(answer.error));
    if (message.parameters.content_is_capability || !message.parameters.capabilities.empty())
        return reject(*answer.handle, {ErrorCode::unsupported_method, "Only data-only method parameters are supported"});
    auto local = target(message.target);
    if (!local) return reject(*answer.handle, local.error());
    Return response;
    response.answer = message.question;
    auto service = table_.resolve(*local);
    if (!service) return reject(*answer.handle, service.error());
    if (auto* exporting = dynamic_cast<ExportingCapability*>(service->get())) {
        if (message.parameters.content.bytes().size() > limits_.dispatch.max_request_bytes)
            return reject(*answer.handle, {ErrorCode::limit, "Request exceeds local dispatch limit"});
        if (stop.stop_requested()) return reject(*answer.handle, {ErrorCode::cancelled, "Call cancelled before execution"});
        try {
            auto result = exporting->call_exported(message.interface_id, message.method_id, message.parameters.content.bytes(), stop);
            if (!result) return reject(*answer.handle, result.error());
            if (stop.stop_requested()) return reject(*answer.handle, {ErrorCode::cancelled, "Call cancelled before publication"});
            if (result->content.bytes().size() > limits_.dispatch.max_response_bytes ||
                result->capabilities.size() > limits_.max_result_capabilities)
                return reject(*answer.handle, {ErrorCode::limit, "Result exceeds local dispatch limit"});
            if (result->root_capability) {
                if (result->capabilities.size() != 1 || result->content.bytes().size() != 0)
                    return reject(*answer.handle, {ErrorCode::failed, "Root capability result requires one capability and no data"});
                auto payload = exporter_.export_capability_payload(message.question, result->capabilities.front());
                if (!payload) return reject(*answer.handle, payload.error());
                response.results = std::move(*payload);
            } else {
                auto payload = exporter_.export_payload(message.question, std::move(result->content), result->capabilities);
                if (!payload) return reject(*answer.handle, payload.error());
                response.results = std::move(*payload);
            }
        } catch (const std::exception& error) {
            return reject(*answer.handle, {ErrorCode::failed, error.what()});
        } catch (...) {
            return reject(*answer.handle, {ErrorCode::failed, "Exporting capability failed"});
        }
    } else {
        auto result = dispatcher_.dispatch(*local, message.interface_id, message.method_id, message.parameters.content.bytes(), stop);
        if (!result) return reject(*answer.handle, result.error());
        response.results.content = std::move(*result);
    }
    return reply(*answer.handle, std::move(response), !message.no_promise_pipelining);
}

std::expected<void, Error> StandardServer::finish(const Finish& message) {
    auto state = questions_.receive(message);
    if (state != Questions::Error::none) return protocol_error(question_error(state));
    pipeline_answers_.erase(message.question);
    auto released = exporter_.finish(message);
    if (!released) return protocol_error(released.error());
    return {};
}

std::expected<void, Error> StandardServer::release(const Release& message) {
    auto ref = references_.lookup(ReferenceDirection::export_, message.id);
    if (!ref) return protocol_error(ref.error());
    auto released = references_.release(*ref, message.reference_count);
    if (!released) return protocol_error(released.error());
    return {};
}

std::expected<void, Error> StandardServer::receive(const Message& message, std::stop_token stop) {
    if (closed()) return std::unexpected(Error{ErrorCode::closed, "Connection closed"});
    if (const auto* item = std::get_if<Bootstrap>(&message)) return bootstrap(*item);
    if (const auto* item = std::get_if<Call>(&message)) return call(*item, stop);
    if (const auto* item = std::get_if<Finish>(&message)) return finish(*item);
    if (const auto* item = std::get_if<Release>(&message)) return release(*item);
    if (const auto* item = std::get_if<RemoteException>(&message))
        return protocol_error({ErrorCode::closed, item->reason});
    return protocol_error({ErrorCode::failed, "Unexpected return on a service-only connection"});
}

void StandardServer::close() noexcept {
    pipeline_answers_.clear();
    exporter_.close();
    references_.close();
    questions_.close();
}
}
