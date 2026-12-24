#include "document_search_navigation.hpp"

#include <utility>

namespace cx::gpui {

DocumentSearchNavigation::DocumentSearchNavigation(const DocumentWorkspace& workspace) noexcept
    : workspace_(workspace) {}

DocumentSearchNavigation::DocumentSearchNavigation(const DocumentWorkspace& workspace,
                                                 WorkspaceSearchResult result)
    : workspace_(workspace), results_(std::move(result)) {}

void DocumentSearchNavigation::set_results(WorkspaceSearchResult result) {
    results_ = std::move(result);
    cursor_.reset();
}

void DocumentSearchNavigation::clear() noexcept {
    results_ = {};
    cursor_.reset();
}

void DocumentSearchNavigation::clear_selection() noexcept {
    cursor_.reset();
}

bool DocumentSearchNavigation::fresh(std::size_t index) const {
    if (index >= results_.flat_matches.size()) return false;
    return validate_workspace_selection(workspace_, results_.flat_matches[index],
                                        results_.query, results_.options.match_case).is_valid();
}

std::optional<std::size_t> DocumentSearchNavigation::active_index() const {
    if (!cursor_ || !fresh(*cursor_)) return std::nullopt;
    return cursor_;
}

std::optional<WorkspaceSearchMatch> DocumentSearchNavigation::active_match() const {
    const auto index = active_index();
    if (!index) return std::nullopt;
    return results_.flat_matches[*index];
}

std::optional<WorkspaceSearchMatch> DocumentSearchNavigation::select_match(std::size_t index) {
    if (!fresh(index)) return std::nullopt;
    cursor_ = index;
    return results_.flat_matches[index];
}

std::optional<WorkspaceSearchMatch>
DocumentSearchNavigation::select_document(DocumentId id, std::size_t occurrence) {
    for (std::size_t i = 0; i < results_.flat_matches.size(); ++i) {
        if (results_.flat_matches[i].document_id != id) continue;
        if (occurrence == 0) return select_match(i);
        --occurrence;
    }
    return std::nullopt;
}

std::optional<WorkspaceSearchMatch> DocumentSearchNavigation::step(bool forward) {
    const auto count = results_.flat_matches.size();
    if (count == 0) return std::nullopt;
    std::size_t index = cursor_.value_or(forward ? count - 1 : 0);
    for (std::size_t visited = 0; visited < count; ++visited) {
        if (forward) index = index == count - 1 ? 0 : index + 1;
        else index = index == 0 ? count - 1 : index - 1;
        if (fresh(index)) {
            cursor_ = index;
            return results_.flat_matches[index];
        }
    }
    cursor_.reset();
    return std::nullopt;
}

std::optional<WorkspaceSearchMatch> DocumentSearchNavigation::next() {
    return step(true);
}

std::optional<WorkspaceSearchMatch> DocumentSearchNavigation::previous() {
    return step(false);
}

} // namespace cx::gpui
