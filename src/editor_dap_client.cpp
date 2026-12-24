// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_client.hpp"

#include <limits>
#include <utility>

namespace cx::editor {
namespace {
[[noreturn]] void dap_error(const string& code, const string& message) {
    cx::fail(code, message);
}

bool is_integer_field(const Json& value, const char* key) {
    return value.is_object() && value.contains(key) && value[key].is_number_integer();
}

string string_field(const Json& value, const char* key) {
    if (value.is_object() && value.contains(key) && value[key].is_string())
        return value[key].get<string>();
    return {};
}
} // namespace

DapClient::DapClient(std::istream& input, std::ostream& output)
    : DapClient(input, output, Options{}) {}

DapClient::DapClient(std::istream& input, std::ostream& output, Options options)
    : input_(input), output_(output), options_(options) {
    if (options_.max_queued_events == 0)
        dap_error("dap.options", "max_queued_events must be greater than zero");
}

std::int64_t DapClient::allocate_seq() {
    if (next_seq_ <= 0 || next_seq_ == std::numeric_limits<std::int64_t>::max())
        dap_error("dap.sequence", "DAP sequence number space exhausted");
    return next_seq_++;
}

void DapClient::enqueue_event(Json event) {
    if (options_.max_queued_events == 0) return;
    if (events_.size() == options_.max_queued_events) events_.pop_front();
    events_.push_back(std::move(event));
}

Json DapClient::receive_message() {
    auto message = read_message(input_, options_.wire);
    if (!message) dap_error("dap.eof", "debug adapter stream ended while awaiting a message");
    if (!message->is_object()) dap_error("dap.protocol", "DAP message must be a JSON object");
    return std::move(*message);
}

void DapClient::handle_reverse_request(const Json& message) {
    const auto seq = is_integer_field(message, "seq")
        ? message["seq"].get<std::int64_t>() : 0;
    const string command = string_field(message, "command");
    Json arguments = message.value("arguments", Json::object());
    Json event = {{"type", "reverseRequest"}, {"request", message}};
    enqueue_event(std::move(event));

    Json response = {{"seq", allocate_seq()}, {"type", "response"},
                     {"request_seq", seq}, {"command", command}, {"success", false},
                     {"message", "Reverse request is unsupported"}};
    if (reverse_handler_) {
        auto result = reverse_handler_(command, arguments);
        if (result) {
            response["success"] = true;
            response["body"] = std::move(*result);
            response.erase("message");
        }
    }
    write_message(output_, response, options_.wire);
}

DapClient::Reply DapClient::make_reply(const Json& message) {
    Reply reply;
    reply.raw = message;
    if (is_integer_field(message, "request_seq"))
        reply.request_seq = message["request_seq"].get<std::int64_t>();
    reply.command = string_field(message, "command");
    reply.success = message.value("success", false);
    reply.message = string_field(message, "message");
    if (message.contains("body")) reply.body = message["body"];
    return reply;
}

DapClient::Reply DapClient::request_with_seq(const string& command, Json arguments,
                                               std::int64_t seq) {
    Json outgoing = {{"seq", seq}, {"type", "request"}, {"command", command},
                     {"arguments", std::move(arguments)}};
    write_message(output_, outgoing, options_.wire);
    return receive_response(seq);
}

DapClient::Reply DapClient::receive_response(std::int64_t seq) {
    for (;;) {
        Json incoming = receive_message();
        const string type = string_field(incoming, "type");
        if (type == "event") {
            enqueue_event(std::move(incoming));
            continue;
        }
        if (type == "request") {
            handle_reverse_request(incoming);
            continue;
        }
        if (type != "response") {
            enqueue_event(Json{{"type", "unrecognizedMessage"}, {"message", std::move(incoming)}});
            continue;
        }
        if (!is_integer_field(incoming, "request_seq")) {
            enqueue_event(Json{{"type", "unmatchedResponse"}, {"message", std::move(incoming)}});
            continue;
        }
        if (incoming["request_seq"].get<std::int64_t>() != seq) {
            if (launch_sequence_ && incoming["request_seq"].get<std::int64_t>() == *launch_sequence_) {
                if (launch_reply_) dap_error("dap.protocol", "Adapter returned a duplicate outstanding launch response");
                launch_reply_ = make_reply(incoming);
                apply_launch_reply(*launch_reply_);
                continue;
            }
            enqueue_event(Json{{"type", "unmatchedResponse"}, {"message", std::move(incoming)}});
            continue;
        }
        return make_reply(incoming);
    }
}
void DapClient::apply_launch_reply(const Reply& reply) {
    target_started_ = reply.success;
    if (reply.success) configuring_ = !configured_;
    else { configuring_ = false; configured_ = false; }
}

Json DapClient::object_arguments(Json arguments, const string& command) {
    if (!arguments.is_object())
        dap_error("dap.arguments", "Arguments for DAP command '" + command + "' must be an object");
    return arguments;
}

void DapClient::require_initialized(const string& command) const {
    if (!initialized_)
        dap_error("dap.lifecycle", "DAP command '" + command + "' requires a successful initialize request");
    if (disconnected_)
        dap_error("dap.lifecycle", "DAP command '" + command + "' cannot be sent after disconnect");
}

void DapClient::require_live_target(const string& command) const {
    require_initialized(command);
    if (!target_started_)
        dap_error("dap.lifecycle", "DAP command '" + command + "' requires launch or attach to succeed");
}

DapClient::Reply DapClient::request(const string& command, Json arguments) {
    arguments = object_arguments(std::move(arguments), command);
    if (command == "initialize") return initialize(std::move(arguments));
    if (command == "launch" || command == "attach") {
        require_initialized(command);
        if (target_started_ || launch_sequence_) dap_error("dap.lifecycle", "launch or attach has already succeeded or is pending");
    } else if (command == "configurationDone") {
        require_initialized(command);
        if (!target_started_ && !launch_sequence_) dap_error("dap.lifecycle", "configurationDone requires a started or explicitly pending launch");
    } else if (command == "disconnect" || command == "terminate") {
        require_initialized(command);
    } else {
        require_initialized(command);
    }
    const auto seq = allocate_seq();
    Reply reply = request_with_seq(command, std::move(arguments), seq);
    if (reply.success) {
        if (command == "launch" || command == "attach") {
            target_started_ = true;
            configuring_ = true;
            configured_ = false;
        } else if (command == "configurationDone") {
            configuring_ = false;
            configured_ = true;
        } else if (command == "disconnect") {
            disconnected_ = true;
        } else if (command == "terminate") {
            target_started_ = false;
            configured_ = false; configuring_ = false;
        }
    }
    return reply;
}

DapClient::Reply DapClient::initialize(Json arguments) {
    arguments = object_arguments(std::move(arguments), "initialize");
    if (initialized_ || initialize_in_progress_)
        dap_error("dap.lifecycle", "initialize may only be issued once");
    initialize_in_progress_ = true;
    try {
        Reply reply = request_with_seq("initialize", std::move(arguments), allocate_seq());
        if (reply.success) {
            initialized_ = true;
            capabilities_ = reply.body.is_object()
                ? (reply.body.contains("capabilities") ? reply.body["capabilities"] : reply.body) : Json::object();
            if (!capabilities_.is_object()) capabilities_ = Json::object();
        }
        initialize_in_progress_ = false;
        return reply;
    } catch (...) {
        initialize_in_progress_ = false;
        throw;
    }
}

DapClient::Reply DapClient::launch(Json arguments) {
    return request("launch", std::move(arguments));
}
std::int64_t DapClient::begin_launch(Json arguments) {
    arguments = object_arguments(std::move(arguments), "launch");
    require_initialized("launch");
    if (target_started_ || launch_sequence_) dap_error("dap.lifecycle", "a target is already started or a launch result is outstanding");
    const auto seq = allocate_seq();
    write_message(output_, {{"seq", seq}, {"type", "request"}, {"command", "launch"}, {"arguments", std::move(arguments)}}, options_.wire);
    launch_sequence_ = seq; launch_reply_.reset(); configuring_ = true; configured_ = false;
    return seq;
}
DapClient::Reply DapClient::await_launch() {
    if (!launch_sequence_) dap_error("dap.lifecycle", "there is no outstanding launch result");
    auto reply = launch_reply_ ? std::move(*launch_reply_) : receive_response(*launch_sequence_);
    apply_launch_reply(reply);
    launch_reply_.reset(); launch_sequence_.reset();
    return reply;
}
std::optional<std::int64_t> DapClient::pending_launch_sequence() const noexcept { return launch_sequence_; }
DapClient::Reply DapClient::attach(Json arguments) {
    return request("attach", std::move(arguments));
}
DapClient::Reply DapClient::configurationDone(Json arguments) {
    return request("configurationDone", std::move(arguments));
}
DapClient::Reply DapClient::setBreakpoints(Json arguments) {
    require_live_target("setBreakpoints");
    return request("setBreakpoints", std::move(arguments));
}
DapClient::Reply DapClient::threads(Json arguments) {
    require_live_target("threads");
    return request("threads", std::move(arguments));
}
DapClient::Reply DapClient::modules(Json arguments) { return request("modules", std::move(arguments)); }
DapClient::Reply DapClient::exceptionInfo(Json arguments) { return request("exceptionInfo", std::move(arguments)); }
DapClient::Reply DapClient::stackTrace(Json arguments) {
    require_live_target("stackTrace");
    return request("stackTrace", std::move(arguments));
}
DapClient::Reply DapClient::scopes(Json arguments) {
    require_live_target("scopes");
    return request("scopes", std::move(arguments));
}
DapClient::Reply DapClient::variables(Json arguments) {
    require_live_target("variables");
    return request("variables", std::move(arguments));
}
DapClient::Reply DapClient::evaluate(Json arguments) {
    require_live_target("evaluate");
    return request("evaluate", std::move(arguments));
}
DapClient::Reply DapClient::continueExecution(Json arguments) {
    require_live_target("continue");
    return request("continue", std::move(arguments));
}
DapClient::Reply DapClient::next(Json arguments) {
    require_live_target("next");
    return request("next", std::move(arguments));
}
DapClient::Reply DapClient::stepIn(Json arguments) {
    require_live_target("stepIn");
    return request("stepIn", std::move(arguments));
}
DapClient::Reply DapClient::stepOut(Json arguments) {
    require_live_target("stepOut");
    return request("stepOut", std::move(arguments));
}
DapClient::Reply DapClient::pause(Json arguments) {
    require_live_target("pause");
    return request("pause", std::move(arguments));
}
DapClient::Reply DapClient::disconnect(Json arguments) {
    return request("disconnect", std::move(arguments));
}
DapClient::Reply DapClient::terminate(Json arguments) {
    return request("terminate", std::move(arguments));
}

std::optional<DapClient::Reply> DapClient::cancel(std::int64_t request_seq) {
    require_initialized("cancel");
    if (!capabilities_.value("supportsCancelRequest", false)) return std::nullopt;
    Json args = {{"requestId", request_seq}};
    return request_with_seq("cancel", std::move(args), allocate_seq());
}

std::optional<Json> DapClient::pop_event() {
    if (events_.empty()) return std::nullopt;
    Json result = std::move(events_.front());
    events_.pop_front();
    return result;
}

std::size_t DapClient::queued_event_count() const noexcept { return events_.size(); }
const Json& DapClient::capabilities() const noexcept { return capabilities_; }
bool DapClient::is_initialized() const noexcept { return initialized_; }
bool DapClient::has_started_target() const noexcept { return target_started_; }
bool DapClient::is_configured() const noexcept { return configured_; }
bool DapClient::is_disconnected() const noexcept { return disconnected_; }
void DapClient::set_reverse_request_handler(ReverseRequestHandler handler) {
    reverse_handler_ = std::move(handler);
}

} // namespace cx::editor
