// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_client.hpp"
#include <cassert>
#include <sstream>
using namespace cx;
using namespace cx::editor;
namespace {
Json reply(int server, int request, const char* command, bool success, Json body = Json::object()) {
    return {{"seq", server}, {"type", "response"}, {"request_seq", request}, {"command", command}, {"success", success}, {"body", std::move(body)}};
}
string framed(const std::vector<Json>& messages) {
    std::ostringstream wire; for (const auto& message : messages) write_message(wire, message); return wire.str();
}
Json initialize() { return reply(1, 1, "initialize", true, {{"supportsCancelRequest", true}, {"supportsConfigurationDoneRequest", true}, {"supportsModulesRequest", true}, {"supportsExceptionInfoRequest", true}}); }
void ordinary_deferred_startup() {
    std::istringstream input(framed({initialize(), {{"seq", 2}, {"type", "event"}, {"event", "initialized"}},
        reply(3, 2, "launch", true), reply(4, 3, "configurationDone", true),
        {{"seq", 5}, {"type", "event"}, {"event", "module"}, {"body", {{"reason", "new"}, {"module", {{"id", "owned-main"}, {"name", "program"}}}}}},
        reply(6, 4, "modules", true, {{"modules", Json::array({{{"id", "owned-main"}, {"name", "program"}}})}, {"totalModules", 1}}),
        reply(7, 5, "exceptionInfo", true, {{"exceptionId", "signal:11"}, {"breakMode", "always"}})}));
    std::ostringstream output; DapClient client(input, output);
    assert(client.initialize().success && client.capabilities().at("supportsCancelRequest") == true);
    const auto id = client.begin_launch({{"program", "explicit-local-program"}});
    assert(id == 2 && client.pending_launch_sequence() == id && !client.has_started_target());
    assert(client.configurationDone().success);
    const auto launched = client.await_launch();
    assert(launched.success && launched.request_seq == id && client.has_started_target() && client.is_configured() && !client.pending_launch_sequence());
    assert(client.modules().body.at("totalModules") == 1);
    assert(client.exceptionInfo({{"threadId", 7}}).body.at("exceptionId") == "signal:11");
    assert(client.queued_event_count() == 2);
    std::istringstream sent(output.str());
    assert(read_message(sent)->at("command") == "initialize");
    assert(read_message(sent)->at("command") == "launch");
    assert(read_message(sent)->at("command") == "configurationDone");
    assert(read_message(sent)->at("command") == "modules");
    assert(read_message(sent)->at("command") == "exceptionInfo");
    assert(!read_message(sent));
}
void cancel_pending_startup() {
    auto cancelled = reply(2, 2, "launch", false); cancelled["message"] = "cancelled";
    std::istringstream input(framed({initialize(), cancelled, reply(3, 3, "cancel", true, {{"cxdbg", {{"cancelledPendingLaunch", true}}}})}));
    std::ostringstream output; DapClient client(input, output);
    client.initialize(); const auto id = client.begin_launch({{"program", "explicit-local-program"}});
    const auto answer = client.cancel(id);
    assert(answer && answer->success && answer->body.at("cxdbg").at("cancelledPendingLaunch") == true);
    const auto original = client.await_launch();
    assert(!original.success && original.message == "cancelled" && !client.has_started_target() && !client.is_configured());
    std::istringstream sent(output.str());
    read_message(sent); read_message(sent);
    assert(read_message(sent)->at("command") == "cancel" && !read_message(sent));
}
void response_order_is_independent() {
    std::istringstream input(framed({initialize(), reply(2, 3, "configurationDone", true), reply(3, 2, "launch", true)}));
    std::ostringstream output; DapClient client(input, output);
    client.initialize(); client.begin_launch();
    assert(client.configurationDone().success && !client.has_started_target());
    assert(client.await_launch().success && client.has_started_target() && client.is_configured());
}
}
int main() { ordinary_deferred_startup(); cancel_pending_startup(); response_order_is_independent(); }
