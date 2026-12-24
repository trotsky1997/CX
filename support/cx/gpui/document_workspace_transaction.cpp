#include "document_workspace.hpp"

#include <set>
#include <utility>
#include <vector>

namespace cx::gpui {

std::expected<WorkspaceEditTransactionResult, WorkspaceEditTransactionError>
DocumentWorkspace::apply_workspace_edits(std::span<const WorkspaceDocumentEdit> edits) {
    struct StagedDocument {
        Entry* entry;
        TextDocument text;
    };

    std::set<DocumentId> seen;
    std::vector<StagedDocument> staged;
    WorkspaceEditTransactionResult result;
    staged.reserve(edits.size());
    result.results.reserve(edits.size());

    for (const auto& edit : edits) {
        if (!seen.insert(edit.id).second) {
            const auto* existing = find(edit.id);
            return std::unexpected(WorkspaceEditTransactionError{
                edit.id,
                {DocumentEditStatus::invalid_range, 0, edit.expected_version,
                 existing ? existing->text.version() : 0, "Duplicate document ID"}
            });
        }

        auto* entry = find_open(edit.id);
        if (!entry) {
            return std::unexpected(WorkspaceEditTransactionError{
                edit.id, edit_error(edit.id, edit.expected_version)
            });
        }

        // Copy the complete document so validation and history changes remain
        // private until every document has accepted its edits.
        auto& candidate = staged.emplace_back(StagedDocument{entry, entry->text});
        auto applied = candidate.text.apply_edits(edit.expected_version, edit.edits, edit.options);
        if (!applied) {
            return std::unexpected(WorkspaceEditTransactionError{edit.id, std::move(applied.error())});
        }
        result.changed = result.changed || applied->changed;
        result.results.emplace_back(edit.id, *applied);
    }

    if (result.changed) {
        // Assign into the existing objects to preserve pointers returned by document().
        for (std::size_t i = 0; i < staged.size(); ++i) {
            if (result.results[i].second.changed) {
                staged[i].entry->text = std::move(staged[i].text);
            }
        }
        publish();
    }
    return result;
}

} // namespace cx::gpui
