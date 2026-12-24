// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <istream>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cx::editor {

// A DAP client with synchronous waits and explicit deferred launch over streams
// owned by the caller. It does not start,
// stop, or otherwise manage the process that owns those streams.
class DapClient {
public:
    struct Options {
        WireOptions wire{};
        std::size_t max_queued_events = 256;
    };

    struct Reply {
        std::int64_t request_seq = 0;
        bool success = false;
        string command;
        string message;
        Json body = nullptr;
        Json raw;
    };

    using ReverseRequestHandler = std::function<std::optional<Json>(
        const string& command, const Json& arguments)>;

    DapClient(std::istream& input, std::ostream& output);
    DapClient(std::istream& input, std::ostream& output, Options options);

    // Sends one request and waits for the response with its matching request_seq.
    // A DAP unsuccessful response is returned as a Reply, not thrown away.
    Reply request(const string& command, Json arguments = Json::object());

    Reply initialize(Json arguments = Json::object());
    Reply launch(Json arguments = Json::object());
    // Deferred adapters (including CXDAP) need configuration requests while
    // launch is outstanding. These do not fabricate an early successful Reply.
    std::int64_t begin_launch(Json arguments = Json::object());
    Reply await_launch();
    std::optional<std::int64_t> pending_launch_sequence() const noexcept;
    Reply attach(Json arguments = Json::object());
    Reply configurationDone(Json arguments = Json::object());
    Reply setBreakpoints(Json arguments);
    Reply threads(Json arguments = Json::object());
    Reply modules(Json arguments = Json::object());
    Reply exceptionInfo(Json arguments);
    Reply stackTrace(Json arguments);
    Reply scopes(Json arguments);
    Reply variables(Json arguments);
    Reply evaluate(Json arguments);
    Reply continueExecution(Json arguments);
    Reply next(Json arguments);
    Reply stepIn(Json arguments);
    Reply stepOut(Json arguments);
    Reply pause(Json arguments);
    Reply disconnect(Json arguments = Json::object());
    Reply terminate(Json arguments = Json::object());

    // Sends DAP's cancel request only when initialize capabilities advertise
    // supportsCancelRequest. The caller supplies the sequence of the request to
    // cancel; this does not interrupt a request() already blocked on the stream.
    std::optional<Reply> cancel(std::int64_t request_seq);

    // Events are returned exactly as received. The queue is bounded; when full,
    // the oldest queued event is discarded before appending a newer event.
    std::optional<Json> pop_event();
    std::size_t queued_event_count() const noexcept;
    const Json& capabilities() const noexcept;
    bool is_initialized() const noexcept;
    bool has_started_target() const noexcept;
    bool is_configured() const noexcept;
    bool is_disconnected() const noexcept;

    // A handler can answer reverse requests with a result body. Returning nullopt
    // or leaving the handler unset sends an explicit unsupported response. The
    // reverse request is also queued as an event with type "reverseRequest".
    void set_reverse_request_handler(ReverseRequestHandler handler);

private:
    std::istream& input_;
    std::ostream& output_;
    Options options_;
    std::int64_t next_seq_ = 1;
    Json capabilities_ = Json::object();
    std::deque<Json> events_;
    ReverseRequestHandler reverse_handler_;
    bool initialized_ = false;
    bool initialize_in_progress_ = false;
    bool target_started_ = false;
    bool configuring_ = false;
    bool configured_ = false;
    bool disconnected_ = false;
    std::optional<std::int64_t> launch_sequence_;
    std::optional<Reply> launch_reply_;

    std::int64_t allocate_seq();
    void enqueue_event(Json event);
    void handle_reverse_request(const Json& message);
    Json receive_message();
    Reply receive_response(std::int64_t seq);
    void apply_launch_reply(const Reply&);
    Reply request_with_seq(const string& command, Json arguments, std::int64_t seq);
    void require_initialized(const string& command) const;
    void require_live_target(const string& command) const;
    static Json object_arguments(Json arguments, const string& command);
    static Reply make_reply(const Json& message);
};

} // namespace cx::editor
