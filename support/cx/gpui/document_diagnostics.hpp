#pragma once

#include "document_workspace.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace cx::gpui {

using DiagnosticId = std::uint64_t;

enum class DiagnosticSeverity { error, warning, info };

// IDs are nonzero and unique within a document's diagnostic set. Ranges
// are half-open UTF-8 byte offsets in the supplied document version.
struct DocumentDiagnosticRecord {
    DiagnosticId id{};
    DiagnosticSeverity severity{DiagnosticSeverity::error};
    std::string code;
    std::size_t begin{};
    std::size_t end{};
    std::string message;
};

enum class DocumentDiagnosticsStatus { empty, current, stale, document_closed };

enum class DocumentDiagnosticsError {
    document_not_open,
    stale_version,
    invalid_id,
    duplicate_id,
    invalid_severity,
    invalid_range,
    invalid_boundary,
    capacity_exceeded
};

struct DocumentDiagnosticsFailure {
    DocumentDiagnosticsError error{};
    std::optional<std::size_t> record_index;
};

struct DocumentDiagnosticsFilter {
    // No severity selects all severities. Text matches code or message,
    // ignoring ASCII case. Non-ASCII bytes are compared literally.
    std::optional<DiagnosticSeverity> severity;
    std::string text;
};

struct DiagnosticNavigationTarget {
    DocumentId document{};
    std::uint64_t version{};
    std::size_t begin{};
    std::size_t end{};
};

struct DocumentDiagnosticsSnapshot {
    DocumentDiagnosticsStatus status{DocumentDiagnosticsStatus::empty};
    DocumentId document{};
    std::uint64_t version{};
    DocumentId workspace_active{};
    DocumentDiagnosticsFilter filter;
    std::optional<DiagnosticId> selection;
    // Only current, filtered records appear here, in source order.
    std::vector<DiagnosticId> visible;
    std::uint64_t revision{};
};

// UI-thread-owned projection for one document at a time. The workspace must
// outlive the panel. Records are copied from the caller and never parsed.
class DocumentDiagnostics {
public:
    explicit DocumentDiagnostics(DocumentWorkspace& workspace,
                                 std::size_t max_records = 4096);
    DocumentDiagnostics(const DocumentDiagnostics&) = delete;
    DocumentDiagnostics& operator=(const DocumentDiagnostics&) = delete;
    DocumentDiagnostics(DocumentDiagnostics&&) = delete;
    DocumentDiagnostics& operator=(DocumentDiagnostics&&) = delete;

    // Validate the entire set before replacing the previous material.
    // Ordering is by begin, end, then caller ID. Empty sets are current.
    [[nodiscard]] std::expected<void, DocumentDiagnosticsFailure>
    replace(DocumentId document, std::uint64_t version,
            std::span<const DocumentDiagnosticRecord> records);
    void clear();
    void set_filter(DocumentDiagnosticsFilter filter);

    [[nodiscard]] const DocumentWorkspace& workspace() const noexcept { return *workspace_; }
    [[nodiscard]] DocumentDiagnosticsStatus status() const noexcept;
    [[nodiscard]] DocumentId document_id() const noexcept { return document_; }
    [[nodiscard]] std::uint64_t source_version() const noexcept { return version_; }
    [[nodiscard]] std::size_t maximum_count() const noexcept { return max_records_; }

    // Returned pointers remain valid until replacement or clear. Stale and
    // closed results are unavailable through these methods.
    [[nodiscard]] const DocumentDiagnosticRecord* record(DiagnosticId id) const noexcept;
    [[nodiscard]] const DocumentDiagnosticRecord* selected_record() const noexcept;
    [[nodiscard]] bool select(DiagnosticId id);
    void clear_selection();

    // Targets are checked against the live workspace on every call.
    // The caller may select the document and navigate using the returned range.
    [[nodiscard]] std::optional<DiagnosticNavigationTarget> target(DiagnosticId id) const noexcept;
    [[nodiscard]] std::optional<DiagnosticNavigationTarget> selected_target() const noexcept;

    [[nodiscard]] const State<DocumentDiagnosticsSnapshot>& state() const noexcept { return state_; }
    [[nodiscard]] Subscription subscribe(std::function<void(const DocumentDiagnosticsSnapshot&)> callback) {
        return state_.subscribe(std::move(callback));
    }

private:
    void workspace_changed();
    void publish();
    [[nodiscard]] bool matches(const DocumentDiagnosticRecord& item) const noexcept;
    [[nodiscard]] const DocumentDiagnosticRecord* find(DiagnosticId id) const noexcept;

    const DocumentWorkspace* workspace_;
    std::size_t max_records_;
    DocumentId document_{};
    std::uint64_t version_{};
    DocumentDiagnosticsStatus status_{DocumentDiagnosticsStatus::empty};
    DocumentDiagnosticsFilter filter_;
    std::optional<DiagnosticId> selection_;
    std::vector<DocumentDiagnosticRecord> records_;
    std::uint64_t revision_{};
    State<DocumentDiagnosticsSnapshot> state_;
    Subscription workspace_subscription_;
};

} // namespace cx::gpui
