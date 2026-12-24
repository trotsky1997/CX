// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_snapshot_invalidation.hpp"
#include "editor_current.hpp"
#include "editor_cxtsp.hpp"
#include <limits>
#include <stdexcept>
#include <utility>

namespace cx::editor {
namespace {
Json query_snapshot(const Session& session, const Json& params) {
    return session.native_tsp ? cxtsp_snapshot_query(session, params) : native_snapshot_query(session, params);
}
}

SnapshotHandleStore::SnapshotHandleStore(Session& session)
    : SnapshotHandleStore(session, Options{}) {}

SnapshotHandleStore::SnapshotHandleStore(Session& session, Options options)
    : session_(session), options_(options) {
    if (options_.capacity == 0 || options_.lifetime.count() <= 0)
        throw std::invalid_argument("Snapshot handle capacity and lifetime must be positive");
}

Json SnapshotHandleStore::context() const {
    // Document contents and query results are compared separately.
    return Json{{"root", session_.root.generic_string()},
                {"configuration", session_.configuration},
                {"projectContext", session_.project_context},
                {"localProvider", session_.local_provider},{"nativeTsp",session_.native_tsp},{"snapshot",session_.snapshot}};
}

std::optional<Json> SnapshotHandleStore::document(const string& uri) const {
    const auto* value = editor_document(session_.documents, uri);
    if (!value || !value->is_object()) return std::nullopt;
    return Json{{"version",value->value("version",Json{})},
                {"text",value->value("text",Json{})}};
}

std::optional<Json> SnapshotHandleStore::fact_document(const string& uri) const {
    const auto& facts = session_.native_tsp ? session_.provider_facts : session_.facts;
    if (!facts.is_object() || !facts.contains("documents"))
        return std::nullopt;
    const auto* value = editor_document(facts.at("documents"), uri);
    if (!value || !value->is_object()) return std::nullopt;
    return Json{{"version",value->value("version",Json{})},{"snapshot",value->value("snapshot",Json{})}};
}

void SnapshotHandleStore::synchronize() {
    if (entries_.empty()) {
        context_.reset();
        return;
    }
    const Json current = context();
    if (!context_ || *context_ != current) {
        clear();
        return;
    }
    const auto now = Clock::now();
    // Compare each source once per synchronization, even when many handles
    // refer to the same document. Do not retain copies of complete fact reports.
    struct Binding {
        std::optional<Json> document;
        std::optional<Json> facts;
    };
    std::map<string, Binding> bindings;
    for (auto it = entries_.begin(); it != entries_.end();) {
        const auto& entry = it->second;
        bool invalid = now >= entry.expires || entry.snapshot != session_.snapshot;
        if (!invalid) {
            auto binding = bindings.find(entry.uri);
            if (binding == bindings.end()) {
                binding = bindings.emplace(entry.uri, Binding{document(entry.uri),
                                                             fact_document(entry.uri)}).first;
            }
            const auto& doc = binding->second.document;
            invalid = !doc || !entry.document || *entry.document != *doc ||
                      entry.fact_document != binding->second.facts;
        }
        if (!invalid) {
            // The native query owns selection and type normalization. Comparing
            // its result detects same-version changes at this exact range and
            // leaves other ranges and other documents usable.
            try {
                invalid = query_snapshot(session_, entry.params) != entry.result;
            } catch (const RpcFault&) {
                // A previously valid query can become invalid after an update.
                invalid = true;
            }
        }
        if (invalid) it = entries_.erase(it);
        else ++it;
    }
    if (entries_.empty()) context_.reset();
}

SnapshotHandleStore::Handle SnapshotHandleStore::acquire(const Json& params) {
    synchronize();
    Json result = query_snapshot(session_, params);
    if (result.is_object() && result.contains("status") && result.at("status") == "staleSnapshot")
        throw RpcFault(-32001, "Stale snapshot", result);
    // The native query has validated the URI and that the document is open.
    const string uri = document_uri_key(params.at("textDocument").at("uri").get<string>());
    if (next_ == 0) throw RpcFault(-32002, "Snapshot handle space exhausted");
    auto current_context = context();
    std::shared_ptr<const Json> doc;
    // synchronize() has already removed handles with an obsolete source.
    for (const auto& item : entries_) {
        if (item.second.uri == uri) {
            doc = item.second.document;
            break;
        }
    }
    if (!doc) {
        auto current_doc = document(uri);
        if (!current_doc) throw RpcFault(-32602, "The document is not open");
        doc = std::make_shared<const Json>(std::move(*current_doc));
    }
    auto facts = fact_document(uri);
    const auto now = Clock::now();
    // Saturate rather than overflow the clock's duration for large options.
    const auto remaining = Clock::time_point::max() - now;
    const auto max_ms = std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
    const auto expires = options_.lifetime >= max_ms ? Clock::time_point::max()
        : now + std::chrono::duration_cast<Clock::duration>(options_.lifetime);
    const Handle handle = next_++;
    entries_.emplace(handle, Entry{uri, session_.snapshot, std::move(doc),
                                  std::move(facts), params, std::move(result), expires});
    context_ = std::move(current_context);
    while (entries_.size() > options_.capacity) entries_.erase(entries_.begin());
    return handle;
}

void SnapshotHandleStore::stale(Handle handle) const {
    throw RpcFault(-32001, "Stale or unknown snapshot handle",
                   Json{{"handle", handle}, {"snapshot", session_.snapshot}});
}

Json SnapshotHandleStore::get(Handle handle) {
    synchronize();
    const auto it = entries_.find(handle);
    if (it == entries_.end()) stale(handle);
    return it->second.result;
}

bool SnapshotHandleStore::release(Handle handle) {
    synchronize();
    const bool removed = entries_.erase(handle) != 0;
    if (entries_.empty()) context_.reset();
    return removed;
}

void SnapshotHandleStore::clear() noexcept {
    entries_.clear();
    context_.reset();
    // Never reset next_: a released handle must not become valid again.
}

std::size_t SnapshotHandleStore::size() {
    synchronize();
    return entries_.size();
}

Json snapshot_handle_request(Session& session,const string& method,const Json& params){
    if(!session.type_handles||!session.type_handles->belongs_to(session))
        session.type_handles=std::make_shared<SnapshotHandleStore>(session);
    auto& store=*session.type_handles;
    if(method=="cx/typeSnapshot/acquire"){
        const auto handle=store.acquire(params);
        return {{"handle",handle},{"snapshot",session.snapshot}};
    }
    if(!params.is_object()||!params.contains("handle")||!params["handle"].is_number_integer()||
       (!params["handle"].is_number_unsigned()&&params["handle"].get<std::int64_t>()<0))
        throw RpcFault(-32602,"Expected a nonnegative type snapshot handle");
    const auto handle=params["handle"].get<std::uint64_t>();
    if(method=="cx/typeSnapshot/get")return store.get(handle);
    if(method=="cx/typeSnapshot/release")return Json{{"released",store.release(handle)}};
    throw RpcFault(-32601,"Unknown type snapshot operation");
}
} // namespace cx::editor
