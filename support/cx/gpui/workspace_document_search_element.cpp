#include "workspace_document_search_element.hpp"

#include <algorithm>
#include <utility>

namespace cx::gpui {

std::string workspace_search_row_id(std::string_view key, const WorkspaceSearchMatch& match) {
    return std::string(key) + "/document/" + std::to_string(match.document_id) +
           "/version/" + std::to_string(match.document_version) +
           "/range/" + std::to_string(match.range.begin) + "/" + std::to_string(match.range.end);
}

WorkspaceDocumentSearchElement::WorkspaceDocumentSearchElement(
    DocumentWorkspace& workspace, const WorkspaceSearchResult& result) noexcept
    : workspace_(workspace), result_(result) {}

WorkspaceDocumentSearchElement::WorkspaceDocumentSearchElement(
    DocumentWorkspace& workspace, const WorkspaceDocumentSearch& search) noexcept
    : workspace_(workspace), result_(search.result()), search_workspace_(&search.workspace()) {}

WorkspaceSearchRow WorkspaceDocumentSearchElement::make_row(const WorkspaceSearchMatch& match) const {
    WorkspaceSearchRow out;
    out.match = match;
    const auto doc = std::find_if(result_.documents.begin(), result_.documents.end(),
        [&](const auto& item) { return item.document_id == match.document_id &&
                                      item.document_version == match.document_version; });
    if (doc != result_.documents.end()) out.title = doc->title;
    out.active = workspace_.active() == match.document_id;
    out.dirty = workspace_.dirty(match.document_id);
    out.selected = selected_ && *selected_ == match;

    std::string status;
    if (search_workspace_ && search_workspace_ != &workspace_) {
        out.status = WorkspaceSearchRowStatus::unknown;
        status = "workspace mismatch";
    } else {
        const auto report = validate_workspace_selection(workspace_, match, result_.query,
                                                         result_.options.match_case);
        out.reason = report.reason;
        if (report.is_valid()) {
            out.status = WorkspaceSearchRowStatus::fresh;
        } else if (report.is_stale()) {
            out.status = WorkspaceSearchRowStatus::stale;
            switch (report.reason) {
            case SelectionStaleReason::document_edited: status = "stale, document edited"; break;
            case SelectionStaleReason::document_closed: status = "stale, document closed"; break;
            case SelectionStaleReason::document_missing: status = "stale, document missing"; break;
            default: status = "stale"; break;
            }
        } else {
            out.status = WorkspaceSearchRowStatus::unknown;
            status = "status unknown";
        }
    }
    out.accessibility_label = out.title.empty() ? "Document " + std::to_string(match.document_id) : out.title;
    out.accessibility_label += ", version " + std::to_string(match.document_version) +
        ", bytes " + std::to_string(match.range.begin) + " to " + std::to_string(match.range.end);
    if (out.active) out.accessibility_label += ", active";
    if (out.dirty) out.accessibility_label += ", unsaved changes";
    if (out.selected) out.accessibility_label += ", selected";
    if (!status.empty()) out.accessibility_label += ", " + status;
    return out;
}

std::optional<WorkspaceSearchRow> WorkspaceDocumentSearchElement::row(std::size_t index) const {
    if (index >= row_count()) return std::nullopt;
    return make_row(result_.flat_matches[index]);
}

std::vector<WorkspaceSearchRow> WorkspaceDocumentSearchElement::rows() const {
    std::vector<WorkspaceSearchRow> out;
    out.reserve(row_count());
    for (const auto& match : result_.flat_matches) out.push_back(make_row(match));
    return out;
}

std::string WorkspaceDocumentSearchElement::accessibility_label() const {
    return "Workspace search results, " + std::to_string(row_count()) + " matches" +
        (result_.truncated ? ", results truncated" : "");
}

std::expected<WorkspaceSearchMatch, WorkspaceSearchElementError>
WorkspaceDocumentSearchElement::select(const WorkspaceSearchSelectResult& action) {
    if (search_workspace_ && search_workspace_ != &workspace_)
        return std::unexpected(WorkspaceSearchElementError::workspace_mismatch);
    const auto it = std::find(result_.flat_matches.begin(), result_.flat_matches.end(), action.match);
    if (it == result_.flat_matches.end())
        return std::unexpected(WorkspaceSearchElementError::unknown_result);
    // Copy before notifying workspace subscribers, which may replace results.
    const auto match = *it;
    const auto report = validate_workspace_selection(workspace_, match, result_.query,
                                                     result_.options.match_case);
    if (!report.is_valid())
        return std::unexpected(report.is_stale() ? WorkspaceSearchElementError::stale_result
                                                  : WorkspaceSearchElementError::unknown_result);
    const auto activated = workspace_.select(match.document_id);
    if (!activated) return std::unexpected(WorkspaceSearchElementError::selection_failed);
    selected_ = match;
    return match;
}

} // namespace cx::gpui
