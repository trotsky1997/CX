#include "document_diagnostics.hpp"

#include <algorithm>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace cx::gpui {
namespace {

bool boundary(const std::string& text, std::size_t offset) noexcept {
    return offset == text.size() ||
           (offset < text.size() &&
            (static_cast<unsigned char>(text[offset]) & 0xC0U) != 0x80U);
}

bool valid_severity(DiagnosticSeverity severity) noexcept {
    switch (severity) {
    case DiagnosticSeverity::error:
    case DiagnosticSeverity::warning:
    case DiagnosticSeverity::info:
        return true;
    }
    return false;
}

unsigned char fold_ascii(unsigned char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
}

bool contains_text(std::string_view text, std::string_view query) noexcept {
    if (query.empty()) return true;
    if (query.size() > text.size()) return false;
    for (std::size_t i = 0; i <= text.size() - query.size(); ++i) {
        std::size_t j = 0;
        while (j < query.size() &&
               fold_ascii(static_cast<unsigned char>(text[i + j])) ==
               fold_ascii(static_cast<unsigned char>(query[j]))) ++j;
        if (j == query.size()) return true;
    }
    return false;
}

} // namespace

DocumentDiagnostics::DocumentDiagnostics(DocumentWorkspace& workspace, std::size_t max_records)
    : workspace_(&workspace), max_records_(max_records), state_(DocumentDiagnosticsSnapshot{}) {
    publish();
    workspace_subscription_ = workspace.subscribe(
        [this](const DocumentWorkspaceSnapshot&) { workspace_changed(); });
}

std::expected<void, DocumentDiagnosticsFailure>
DocumentDiagnostics::replace(DocumentId document, std::uint64_t version,
                             std::span<const DocumentDiagnosticRecord> records) {
    const auto* text = workspace_->document(document);
    if (!workspace_->is_open(document) || !text)
        return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::document_not_open, {}});
    if (text->version() != version)
        return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::stale_version, {}});
    if (records.size() > max_records_)
        return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::capacity_exceeded, {}});

    std::unordered_set<DiagnosticId> ids;
    ids.reserve(records.size());
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& item = records[i];
        if (!item.id)
            return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::invalid_id, i});
        if (!ids.insert(item.id).second)
            return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::duplicate_id, i});
        if (!valid_severity(item.severity))
            return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::invalid_severity, i});
        if (item.begin > item.end || item.end > text->text().size())
            return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::invalid_range, i});
        if (!boundary(text->text(), item.begin) || !boundary(text->text(), item.end))
            return std::unexpected(DocumentDiagnosticsFailure{DocumentDiagnosticsError::invalid_boundary, i});
    }

    std::vector<DocumentDiagnosticRecord> next(records.begin(), records.end());
    std::sort(next.begin(), next.end(), [](const auto& a, const auto& b) {
        return std::tie(a.begin, a.end, a.id) < std::tie(b.begin, b.end, b.id);
    });
    const bool same_document = document_ == document;
    records_.swap(next);
    document_ = document;
    version_ = version;
    status_ = DocumentDiagnosticsStatus::current;
    if (selection_) {
        const auto* item = find(*selection_);
        if (!same_document || !item || !matches(*item)) selection_.reset();
    }
    publish();
    return {};
}

void DocumentDiagnostics::clear() {
    if (status_ == DocumentDiagnosticsStatus::empty) return;
    records_.clear();
    document_ = 0;
    version_ = 0;
    status_ = DocumentDiagnosticsStatus::empty;
    selection_.reset();
    publish();
}

void DocumentDiagnostics::set_filter(DocumentDiagnosticsFilter filter) {
    if (filter.severity == filter_.severity && filter.text == filter_.text) return;
    filter_ = std::move(filter);
    if (selection_) {
        const auto* item = record(*selection_);
        if (!item || !matches(*item)) selection_.reset();
    }
    publish();
}

DocumentDiagnosticsStatus DocumentDiagnostics::status() const noexcept {
    if (status_ != DocumentDiagnosticsStatus::current) return status_;
    if (!workspace_->is_open(document_)) return DocumentDiagnosticsStatus::document_closed;
    const auto* text = workspace_->document(document_);
    if (!text) return DocumentDiagnosticsStatus::document_closed;
    return text->version() == version_ ? DocumentDiagnosticsStatus::current : DocumentDiagnosticsStatus::stale;
}

const DocumentDiagnosticRecord* DocumentDiagnostics::find(DiagnosticId id) const noexcept {
    const auto it = std::find_if(records_.begin(), records_.end(),
                                 [id](const auto& item) { return item.id == id; });
    return it == records_.end() ? nullptr : &*it;
}

const DocumentDiagnosticRecord* DocumentDiagnostics::record(DiagnosticId id) const noexcept {
    return status() == DocumentDiagnosticsStatus::current ? find(id) : nullptr;
}

const DocumentDiagnosticRecord* DocumentDiagnostics::selected_record() const noexcept {
    return selection_ ? record(*selection_) : nullptr;
}

bool DocumentDiagnostics::matches(const DocumentDiagnosticRecord& item) const noexcept {
    return (!filter_.severity || *filter_.severity == item.severity) &&
           (contains_text(item.code, filter_.text) || contains_text(item.message, filter_.text));
}

bool DocumentDiagnostics::select(DiagnosticId id) {
    const auto* item = record(id);
    if (!item || !matches(*item)) return false;
    if (selection_ != id) {
        selection_ = id;
        publish();
    }
    return true;
}

void DocumentDiagnostics::clear_selection() {
    if (!selection_) return;
    selection_.reset();
    publish();
}

std::optional<DiagnosticNavigationTarget> DocumentDiagnostics::target(DiagnosticId id) const noexcept {
    const auto* item = record(id);
    if (!item) return std::nullopt;
    return DiagnosticNavigationTarget{document_, version_, item->begin, item->end};
}

std::optional<DiagnosticNavigationTarget> DocumentDiagnostics::selected_target() const noexcept {
    return selection_ ? target(*selection_) : std::nullopt;
}

void DocumentDiagnostics::workspace_changed() {
    const auto next = status();
    if (next == status_ && workspace_->active() == state_.get().workspace_active) return;
    status_ = next;
    if (status_ != DocumentDiagnosticsStatus::current) selection_.reset();
    publish();
}

void DocumentDiagnostics::publish() {
    DocumentDiagnosticsSnapshot snapshot;
    snapshot.status = status();
    snapshot.document = document_;
    snapshot.version = version_;
    snapshot.workspace_active = workspace_->active();
    snapshot.filter = filter_;
    snapshot.selection = selection_;
    if (snapshot.status == DocumentDiagnosticsStatus::current) {
        for (const auto& item : records_)
            if (matches(item)) snapshot.visible.push_back(item.id);
    }
    snapshot.revision = ++revision_;
    state_.set(std::move(snapshot));
}

} // namespace cx::gpui
