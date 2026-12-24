// SPDX-License-Identifier: Apache-2.0

#include "catalog_resume_cursor.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace cx::upstream_native {
namespace {

void require_identity(const std::string& provider, const std::string& snapshot) {
    if (provider.empty() || snapshot.empty()) {
        throw std::invalid_argument("provider and snapshot must be nonempty");
    }
}

void require_active(const CatalogResumeState& state) {
    if (state.complete || state.failed) {
        throw std::logic_error("cursor must be active");
    }
}

std::uint64_t read_counter(const Json& object, const char* key) {
    const auto& value = object.at(key);
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
    }
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number >= 0) {
            return static_cast<std::uint64_t>(number);
        }
    }
    throw std::invalid_argument("cursor counter must be a nonnegative integer");
}

} // namespace

void CatalogResumeCursor::bind(const std::string& provider, const std::string& snapshot) {
    require_identity(provider, snapshot);
    const auto it = states_.find(provider);
    if (it != states_.end()) {
        if (it->second.snapshot != snapshot) {
            throw std::invalid_argument("snapshot mismatch");
        }
        return;
    }
    CatalogResumeState initial;
    initial.snapshot = snapshot;
    states_.emplace(provider, std::move(initial));
}

void CatalogResumeCursor::reset(const std::string& provider, const std::string& snapshot) {
    require_identity(provider, snapshot);
    CatalogResumeState initial;
    initial.snapshot = snapshot;
    states_.insert_or_assign(provider, std::move(initial));
}

bool CatalogResumeCursor::contains(const std::string& provider) const {
    return states_.find(provider) != states_.end();
}

const CatalogResumeState& CatalogResumeCursor::state(const std::string& provider) const {
    return states_.at(provider);
}

CatalogResumeState& CatalogResumeCursor::mutable_state(const std::string& provider) {
    return states_.at(provider);
}

void CatalogResumeCursor::acknowledge_record(const std::string& provider) {
    auto& current = mutable_state(provider);
    require_active(current);
    if (current.record == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("record position overflow");
    }
    ++current.record;
}

void CatalogResumeCursor::advance_page(const std::string& provider,
                                       std::uint64_t page_records) {
    auto& current = mutable_state(provider);
    require_active(current);
    if (current.record != page_records) {
        throw std::logic_error("page record count does not match acknowledged records");
    }
    if (current.page == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("page position overflow");
    }
    ++current.page;
    current.record = 0;
}

void CatalogResumeCursor::finish(const std::string& provider) {
    auto& current = mutable_state(provider);
    require_active(current);
    if (current.record != 0) {
        throw std::logic_error("finish requires a page boundary");
    }
    current.complete = true;
}

void CatalogResumeCursor::mark_failed(const std::string& provider,
                                      const std::string& reason) {
    auto& current = mutable_state(provider);
    require_active(current);
    if (reason.empty()) {
        throw std::invalid_argument("failure reason must be nonempty");
    }
    current.failure = reason;
    current.failed = true;
}

void CatalogResumeCursor::resume(const std::string& provider,
                                 const std::string& snapshot) {
    auto& current = mutable_state(provider);
    if (current.snapshot != snapshot) {
        throw std::invalid_argument("snapshot mismatch");
    }
    if (!current.failed) {
        throw std::logic_error("cursor is not failed");
    }
    current.failure.clear();
    current.failed = false;
}

Json CatalogResumeCursor::to_json() const {
    Json providers = Json::object();
    for (const auto& entry : states_) {
        const auto& current = entry.second;
        providers[entry.first] = {
            {"snapshot", current.snapshot},
            {"page", current.page},
            {"record", current.record},
            {"failed", current.failed},
            {"failure", current.failure},
            {"complete", current.complete}
        };
    }
    return Json{{"version", format_version}, {"providers", std::move(providers)}};
}

std::string CatalogResumeCursor::serialize() const {
    return to_json().dump();
}

CatalogResumeCursor CatalogResumeCursor::from_json(const Json& value) {
    if (!value.is_object() || !value.contains("version") ||
        !value.contains("providers")) {
        throw std::invalid_argument("invalid cursor object");
    }
    if (read_counter(value, "version") != format_version) {
        throw std::invalid_argument("unsupported cursor version");
    }
    const auto& providers = value.at("providers");
    if (!providers.is_object()) {
        throw std::invalid_argument("cursor providers must be an object");
    }
    CatalogResumeCursor result;
    for (auto it = providers.begin(); it != providers.end(); ++it) {
        const auto& item = it.value();
        if (!item.is_object() || !item.contains("snapshot") ||
            !item.contains("page") || !item.contains("record") ||
            !item.contains("failed") || !item.contains("failure") ||
            !item.contains("complete") || !item.at("snapshot").is_string() ||
            !item.at("failed").is_boolean() || !item.at("failure").is_string() ||
            !item.at("complete").is_boolean()) {
            throw std::invalid_argument("invalid provider cursor state");
        }
        CatalogResumeState current;
        current.snapshot = item.at("snapshot").get<std::string>();
        require_identity(it.key(), current.snapshot);
        current.page = read_counter(item, "page");
        current.record = read_counter(item, "record");
        current.failed = item.at("failed").get<bool>();
        current.failure = item.at("failure").get<std::string>();
        current.complete = item.at("complete").get<bool>();
        if (current.failed != !current.failure.empty() ||
            (current.complete && (current.failed || current.record != 0))) {
            throw std::invalid_argument("inconsistent provider cursor state");
        }
        result.states_.emplace(it.key(), std::move(current));
    }
    return result;
}

CatalogResumeCursor CatalogResumeCursor::parse(const std::string& text) {
    return from_json(Json::parse(text));
}

} // namespace cx::upstream_native
