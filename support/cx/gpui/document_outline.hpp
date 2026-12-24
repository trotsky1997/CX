#pragma once

#include "document_workspace.hpp"
#include "tree_model.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace cx::gpui {

using OutlineId = std::uint64_t;

// IDs are nonzero and unique within a document outline. Parent zero denotes
// a top-level symbol. Ranges are half-open UTF-8 byte offsets in the supplied
// document version. Records may be supplied in any order.
struct DocumentOutlineRecord {
    OutlineId id{};
    OutlineId parent{};
    std::string label;
    std::size_t begin{};
    std::size_t end{};
};

enum class DocumentOutlineStatus {
    empty,
    current,
    stale,
    document_closed
};

enum class DocumentOutlineError {
    document_not_open,
    stale_version,
    invalid_id,
    duplicate_id,
    missing_parent,
    parent_cycle,
    invalid_range,
    invalid_boundary,
    capacity_exceeded
};

struct DocumentOutlineFailure {
    DocumentOutlineError error{};
    // Index in the supplied records, when applicable.
    std::optional<std::size_t> record_index;
};

// UI-thread-owned projection of caller-supplied semantic records. The
// workspace must outlive this object. No source parsing is performed.
class DocumentOutline {
public:
    explicit DocumentOutline(const DocumentWorkspace& workspace);

    // Replaces the projection atomically after validating the open document,
    // version, ranges and parent graph. Sibling order follows input order.
    [[nodiscard]] std::expected<void, DocumentOutlineFailure>
    replace(DocumentId document, std::uint64_t version,
            std::span<const DocumentOutlineRecord> records);
    void clear();

    [[nodiscard]] DocumentOutlineStatus status() const noexcept;
    [[nodiscard]] DocumentId document_id() const noexcept { return document_; }
    [[nodiscard]] std::uint64_t source_version() const noexcept { return version_; }

    // The tree has a synthetic root, with source symbols beneath it. Tree
    // IDs are projection-local; use the mapping methods for source IDs.
    [[nodiscard]] TreeModel& tree() noexcept { return tree_; }
    [[nodiscard]] const TreeModel& tree() const noexcept { return tree_; }
    [[nodiscard]] TreeNodeId root_id() const noexcept { return root_id_; }
    [[nodiscard]] std::optional<TreeNodeId> tree_id(OutlineId id) const noexcept;
    [[nodiscard]] std::optional<OutlineId> source_id(TreeNodeId id) const noexcept;

    // Records and selected ranges describe the stored source version. Check
    // status() before using offsets against the live document.
    [[nodiscard]] const DocumentOutlineRecord* record(OutlineId id) const noexcept;
    [[nodiscard]] const DocumentOutlineRecord* selected_record() const noexcept;
    // Selection is local to the tree. Hidden symbols have their ancestors
    // expanded. Stale or closed documents cannot be selected through this API.
    [[nodiscard]] bool select(OutlineId id);

private:
    const DocumentWorkspace* workspace_;
    DocumentId document_{};
    std::uint64_t version_{};
    TreeNodeId root_id_{};
    TreeModel tree_;
    std::vector<DocumentOutlineRecord> records_;
    std::unordered_map<OutlineId, std::size_t> index_;
};

} // namespace cx::gpui
