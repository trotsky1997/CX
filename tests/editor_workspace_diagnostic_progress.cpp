// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_workspace_diagnostic_progress.hpp"
#include <cassert>
#include <vector>

using namespace cx::editor;

namespace {
Session closed_documents() {
    Session session;
    session.snapshot = 7;
    for (int i = 0; i < 5; ++i) {
        const string uri = "file:///workspace/file" + std::to_string(i) + ".cpp";
        session.workspace_diagnostic_results[document_uri_key(uri)] =
            {{"resultId", "old"}, {"closed", false}};
    }
    return session;
}

void streaming_matches_native() {
    auto baseline = closed_documents();
    const Json expected = native_workspace_diagnostics(baseline, Json::object());
    auto session = closed_documents();
    std::vector<Json> notifications;
    const auto result = native_workspace_diagnostics_with_progress(session,
        {{"workDoneToken", "work"}, {"partialResultToken", 42}},
        [&](const Json& message) { notifications.push_back(message); }, [] { return false; }, 2);
    assert(result.at("items").empty());
    Json collected = Json::array();
    std::vector<unsigned> percentages;
    std::vector<std::size_t> sizes;
    assert(notifications.front().at("params").at("value").at("kind") == "begin");
    assert(notifications.back().at("params").at("value").at("kind") == "end");
    for (const auto& message : notifications) {
        assert(message.at("jsonrpc") == "2.0");
        assert(message.at("method") == "$/progress");
        const auto& params = message.at("params");
        const auto& value = params.at("value");
        if (params.at("token") == 42) {
            const auto& items = value.at("items");
            sizes.push_back(items.size());
            for (const auto& item : items) collected.push_back(item);
        } else if (value.at("kind") == "report") {
            percentages.push_back(value.at("percentage").get<unsigned>());
        }
    }
    assert((sizes == std::vector<std::size_t>{2, 2, 1}));
    assert((percentages == std::vector<unsigned>{40, 80, 100}));
    assert(collected == expected.at("items"));
    assert(session.workspace_diagnostic_results == baseline.workspace_diagnostic_results);
}

void ordinary_response() {
    auto session = closed_documents();
    auto baseline = session;
    const auto expected = native_workspace_diagnostics(baseline, Json::object());
    const auto result = native_workspace_diagnostics_with_progress(session, Json::object(), {}, {});
    assert(result == expected);
    assert(session.workspace_diagnostic_results == baseline.workspace_diagnostic_results);
}

void cancellation_rolls_back() {
    auto session = closed_documents();
    const auto original = session.workspace_diagnostic_results;
    bool cancel = false, ended = false, caught = false;
    int batches = 0;
    try {
        native_workspace_diagnostics_with_progress(session,
            {{"workDoneToken", "work"}, {"partialResultToken", "partial"}},
            [&](const Json& message) {
                const auto& params = message.at("params");
                if (params.at("token") == "partial") { ++batches; cancel = true; }
                else if (params.at("value").at("kind") == "end") ended = true;
            }, [&] { return cancel; }, 2);
    } catch (const RpcFault& fault) { caught = fault.code == -32800; }
    assert(caught && ended && batches == 1);
    assert(session.workspace_diagnostic_results == original);
}

void empty_and_invalid() {
    Session session;
    std::vector<Json> notifications;
    const auto sink = [&](const Json& message) { notifications.push_back(message); };
    const auto result = native_workspace_diagnostics_with_progress(session,
        {{"workDoneToken", 0}, {"partialResultToken", "p"}}, sink, {});
    assert(result.at("items").empty());
    assert(notifications.size() == 2);
    bool caught = false;
    try {
        native_workspace_diagnostics_with_progress(session, {{"partialResultToken", nullptr}}, sink, {});
    } catch (const RpcFault& fault) { caught = fault.code == -32602; }
    assert(caught);
    caught = false;
    try {
        native_workspace_diagnostics_with_progress(session, Json::object(), sink, {}, 0);
    } catch (const RpcFault& fault) { caught = fault.code == -32602; }
    assert(caught);
}
}

int main() {
    streaming_matches_native();
    ordinary_response();
    cancellation_rolls_back();
    empty_and_invalid();
}
