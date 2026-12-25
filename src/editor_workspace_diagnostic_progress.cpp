// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_diagnostic_progress.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace cx::editor {
namespace {
bool progress_token(const Json& token) {
    if (token.is_string()) return true;
    if (token.is_number_unsigned())
        return token.get<std::uint64_t>() <= static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)());
    if (token.is_number_integer()) {
        const auto n = token.get<std::int64_t>();
        return n >= (std::numeric_limits<std::int32_t>::min)() &&
               n <= (std::numeric_limits<std::int32_t>::max)();
    }
    return false;
}

void check_cancelled(const WorkspaceDiagnosticCancelled& cancelled) {
    if (cancelled && cancelled()) throw RpcFault(-32800, "Workspace diagnostic request cancelled");
}

void send_progress(const WorkspaceDiagnosticNotify& notify, const Json& token, Json value) {
    notify(Json{{"jsonrpc", "2.0"}, {"method", "$/progress"},
                {"params", {{"token", token}, {"value", std::move(value)}}}});
}

// The native handler updates its result cache while constructing the report.
// Publish that cache only after the complete response has been accepted.
class ResultCacheTransaction {
    Session& session;
    Json original;
    bool committed = false;
public:
    explicit ResultCacheTransaction(Session& s)
        : session(s), original(s.workspace_diagnostic_results) {}
    ResultCacheTransaction(const ResultCacheTransaction&) = delete;
    ResultCacheTransaction& operator=(const ResultCacheTransaction&) = delete;
    ~ResultCacheTransaction() {
        if (!committed) session.workspace_diagnostic_results.swap(original);
    }
    void commit() noexcept { committed = true; }
};
}

Json native_workspace_diagnostics_with_progress(
    Session& session, const Json& params,
    const WorkspaceDiagnosticNotify& notify,
    const WorkspaceDiagnosticCancelled& cancelled,
    std::size_t batch_size) {
    if (!params.is_object()) throw RpcFault(-32602, "Workspace diagnostics require object parameters");
    if (batch_size == 0) throw RpcFault(-32602, "Workspace diagnostic batch size must be positive");
    const bool work = params.contains("workDoneToken");
    const bool partial = params.contains("partialResultToken");
    if ((work && !progress_token(params.at("workDoneToken"))) ||
        (partial && !progress_token(params.at("partialResultToken"))))
        throw RpcFault(-32602, "Invalid workspace diagnostic progress token");
    if (work && partial && params.at("workDoneToken") == params.at("partialResultToken"))
        throw RpcFault(-32602, "Workspace diagnostic progress tokens must differ");
    if ((work || partial) && !notify) throw RpcFault(-32603, "Workspace diagnostic progress requires a notification sink");
    check_cancelled(cancelled);
    ResultCacheTransaction cache(session);
    bool begun = false;
    try {
        if (work) {
            send_progress(notify, params.at("workDoneToken"),
                {{"kind", "begin"}, {"title", "Workspace diagnostics"}, {"cancellable", true}, {"percentage", 0}});
            begun = true;
            check_cancelled(cancelled);
        }
        // Use the existing synchronous provider once so previous IDs, closed
        // documents and result IDs have exactly the native handler's semantics.
        Json report = native_workspace_diagnostics(session, params);
        const auto& items = report.at("items");
        if (!items.is_array()) throw RpcFault(-32603, "Invalid native workspace diagnostic report");
        const std::size_t total = items.size();
        std::size_t sent = 0;
        while (sent < total) {
            check_cancelled(cancelled);
            const auto count = (std::min)(batch_size, total - sent);
            if (partial) {
                Json batch = Json::array();
                for (std::size_t i = 0; i < count; ++i) batch.push_back(items.at(sent + i));
                send_progress(notify, params.at("partialResultToken"), {{"items", std::move(batch)}});
                check_cancelled(cancelled);
            }
            sent += count;
            if (work) {
                // Floating point avoids overflowing size_t for large reports.
                const auto percentage = static_cast<unsigned>(100.0 * static_cast<double>(sent) / static_cast<double>(total));
                send_progress(notify, params.at("workDoneToken"),
                    {{"kind", "report"}, {"cancellable", true}, {"percentage", percentage}});
            }
        }
        check_cancelled(cancelled);
        if (work) {
            send_progress(notify, params.at("workDoneToken"), {{"kind", "end"}});
            begun = false;
        }
        Json result = partial ? Json{{"items", Json::array()}} : std::move(report);
        cache.commit();
        return result;
    } catch (...) {
        if (begun) {
            // Preserve the original failure if the notification sink also fails.
            try { send_progress(notify, params.at("workDoneToken"), {{"kind", "end"}}); }
            catch (...) {}
        }
        throw;
    }
}
} // namespace cx::editor
