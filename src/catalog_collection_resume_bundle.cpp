// SPDX-License-Identifier: Apache-2.0
#include "catalog_collection_resume_bundle.hpp"

#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::upstream_native {
namespace {

bool same_identity(const CatalogBundleIdentity& a, const CatalogBundleIdentity& b) {
    return a.key == b.key && a.provider == b.provider && a.registry == b.registry &&
           a.snapshot == b.snapshot && a.scope == b.scope;
}

void validate_identity(const CatalogBundleIdentity& id) {
    const string* fields[] = {&id.key, &id.provider, &id.registry, &id.snapshot, &id.scope};
    for (const auto* field : fields) {
        if (field->empty() || field->find('\0') != string::npos)
            throw std::invalid_argument("catalog bundle identity fields must be nonempty and contain no NUL");
    }
}

void validate_request(const CatalogBundlePage& page) {
    if (!page.request.is_object() || !page.request.contains("requests") ||
        !page.request.at("requests").is_array() || page.request.at("requests").empty())
        throw std::invalid_argument("catalog bundle page requires collection requests");
    for (const auto& request : page.request.at("requests")) {
        const auto matches = [&](const char* field, const string& expected) {
            return request.is_object() && request.contains(field) && request.at(field).is_string() &&
                   request.at(field).get<string>() == expected;
        };
        if (!matches("provider", page.identity.provider) || !matches("registry", page.identity.registry) ||
            !matches("snapshot", page.identity.snapshot))
            throw std::invalid_argument("collection request identity does not match the page");
        if (request.contains("scope") && !matches("scope", page.identity.scope))
            throw std::invalid_argument("collection request scope does not match the page");
    }
}

} // namespace

CatalogCollectionResumeBundle::CatalogCollectionResumeBundle(Collector collector)
    : collector_(std::move(collector)) {
    if (!collector_) throw std::invalid_argument("catalog bundle collector is required");
}

void CatalogCollectionResumeBundle::bind(const CatalogBundleIdentity& identity) {
    validate_identity(identity);
    const auto found = progress_.find(identity.key);
    if (found != progress_.end()) {
        if (!same_identity(found->second.identity, identity))
            throw std::invalid_argument("catalog bundle identity changed; use a new scope key");
        return;
    }
    CatalogBundleProgress entry;
    entry.identity = identity;
    progress_.emplace(identity.key, std::move(entry));
    try {
        cursor_.bind(identity.key, identity.snapshot);
    } catch (...) {
        progress_.erase(identity.key);
        throw;
    }
}

const CatalogBundleProgress& CatalogCollectionResumeBundle::state(const string& key) const {
    return progress_.at(key);
}

void CatalogCollectionResumeBundle::collect(const CatalogBundlePage& page) {
    auto& current = progress_.at(page.identity.key);
    if (!same_identity(current.identity, page.identity))
        throw std::invalid_argument("catalog bundle identity does not match bound scope");
    if (!current.next || *current.next != page.cursor)
        throw std::invalid_argument("catalog bundle page cursor is not the next cursor");
    if (page.next && (page.next->empty() || page.next->find('\0') != string::npos || *page.next == page.cursor))
        throw std::invalid_argument("invalid next catalog bundle cursor");
    // Reject cycles even when a previously accepted cursor is supplied again.
    for (const auto& accepted : current.pages) {
        if (page.next && accepted.at("cursor").get<string>() == *page.next)
            throw std::invalid_argument("next catalog bundle cursor was already consumed");
    }
    validate_request(page);

    if (current.status == CatalogBundleStatus::unavailable)
        cursor_.resume(page.identity.key, page.identity.snapshot);

    // Stage the result and cursor together so a failed attempt never advances
    // the accepted position or discards previously collected material.
    try {
        Json result = collector_(page.request);
        current.attempt = result;
        if (!result.is_object() || !result.contains("ok") || !result.at("ok").is_boolean() ||
            !result.at("ok").get<bool>() || !result.contains("records") || !result.at("records").is_array() ||
            !result.contains("coverage") || !result.at("coverage").is_object())
            throw std::runtime_error("catalog bundle collection failed or returned an incomplete input result");
        const auto size = result.at("records").size();
        if (size > std::numeric_limits<std::uint64_t>::max() - current.count)
            throw std::length_error("catalog bundle record count overflow");
        auto next_cursor = cursor_;
        auto next_progress = current;
        for (std::size_t i = 0; i < size; ++i) next_cursor.acknowledge_record(page.identity.key);
        next_cursor.advance_page(page.identity.key, static_cast<std::uint64_t>(size));
        next_progress.pages.push_back({{"cursor", page.cursor}, {"result", std::move(result)}});
        next_progress.count += static_cast<std::uint64_t>(size);
        next_progress.next = page.next;
        next_progress.error.clear();
        next_progress.attempt = nullptr;
        // Exhausting the supplied pages establishes completion only when the
        // collector also reports complete upstream coverage for the last page.
        const auto& coverage = next_progress.pages.back().at("result").at("coverage");
        const bool complete = !page.next && coverage.value("complete", false);
        next_progress.status = complete ? CatalogBundleStatus::complete : CatalogBundleStatus::partial;
        if (!page.next) next_cursor.finish(page.identity.key);
        cursor_ = std::move(next_cursor);
        current = std::move(next_progress);
    } catch (const std::exception& error) {
        current.status = CatalogBundleStatus::unavailable;
        current.error = error.what();
        cursor_.mark_failed(page.identity.key, current.error);
    }
}


namespace {
Json identity_json(const CatalogBundleIdentity& id) {
    return {{"key",id.key},{"provider",id.provider},{"registry",id.registry},{"snapshot",id.snapshot},{"scope",id.scope}};
}
CatalogBundleIdentity parse_identity(const Json& row) {
    return {row.at("key").get<string>(),row.at("provider").get<string>(),row.at("registry").get<string>(),
        row.at("snapshot").get<string>(),row.at("scope").get<string>()};
}
string status_text(CatalogBundleStatus value) {
    switch(value) {
    case CatalogBundleStatus::partial:return "partial";
    case CatalogBundleStatus::complete:return "complete";
    case CatalogBundleStatus::unavailable:return "unavailable";
    }
    throw std::invalid_argument("unknown catalog scope status");
}
CatalogBundleStatus parse_status(const string& value) {
    if(value=="partial")return CatalogBundleStatus::partial;
    if(value=="complete")return CatalogBundleStatus::complete;
    if(value=="unavailable")return CatalogBundleStatus::unavailable;
    throw std::invalid_argument("unknown saved catalog scope status");
}
}

Json CatalogCollectionResumeBundle::checkpoint() const {
    Json scopes=Json::array();
    for(const auto& [key,value]:progress_) {
        (void)key;
        scopes.push_back({{"identity",identity_json(value.identity)},{"status",status_text(value.status)},
            {"count",value.count},{"next",value.next?Json(*value.next):Json(nullptr)},{"error",value.error},
            {"pages",value.pages},{"attempt",value.attempt}});
    }
    return {{"format","cx-catalog-resume-bundle/1"},{"cursor",cursor_.to_json()},{"scopes",std::move(scopes)}};
}

CatalogCollectionResumeBundle CatalogCollectionResumeBundle::from_checkpoint(
    const Json& value, Collector collector) {
    if(!value.is_object()||value.value("format",string{})!="cx-catalog-resume-bundle/1"||
       !value.contains("scopes")||!value.at("scopes").is_array())
        throw std::invalid_argument("Expected a saved catalog resume bundle");
    CatalogCollectionResumeBundle bundle(std::move(collector));
    bundle.cursor_=CatalogResumeCursor::from_json(value.at("cursor"));
    for(const auto& row:value.at("scopes")) {
        CatalogBundleProgress entry;
        entry.identity=parse_identity(row.at("identity"));
        validate_identity(entry.identity);
        entry.status=parse_status(row.at("status").get<string>());
        entry.count=row.at("count").get<std::uint64_t>();
        entry.next=row.at("next").is_null()?std::optional<string>{}:std::optional<string>{row.at("next").get<string>()};
        entry.error=row.value("error",string{});
        entry.pages=row.at("pages");entry.attempt=row.value("attempt",Json(nullptr));
        const auto& cursor=bundle.cursor_.state(entry.identity.key);
        if(cursor.snapshot!=entry.identity.snapshot || !entry.pages.is_array() || cursor.page!=entry.pages.size())
            throw std::invalid_argument("Saved cursor does not belong to its explicit scope");
        if(!bundle.progress_.emplace(entry.identity.key,std::move(entry)).second)
            throw std::invalid_argument("Duplicate saved catalog scope");
    }
    return bundle;
}

Json collect_catalog_resume_bundle(const Json& request) {
    auto bundle=request.contains("checkpoint")&&!request.at("checkpoint").is_null()
        ? CatalogCollectionResumeBundle::from_checkpoint(request.at("checkpoint"))
        : CatalogCollectionResumeBundle{};
    for(const auto& row:request.value("identities",Json::array()))bundle.bind(parse_identity(row));
    for(const auto& row:request.value("pages",Json::array())) {
        const auto identity=parse_identity(row.at("identity"));
        bundle.bind(identity);
        const auto next=row.at("next").is_null()?std::optional<string>{}:std::optional<string>{row.at("next").get<string>()};
        bundle.collect({identity,row.at("cursor").get<string>(),next,row.at("request")});
    }
    return bundle.checkpoint();
}
} // namespace cx::upstream_native
