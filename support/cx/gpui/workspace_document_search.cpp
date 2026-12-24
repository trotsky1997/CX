#include "workspace_document_search.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace cx::gpui {
namespace {

template <typename T>
inline constexpr bool kDependentFalse = false;

// Reads the snapshot from State<DocumentWorkspaceSnapshot> without assuming a single
// accessor name beyond what document_workspace.hpp exposes.
template <typename StateType>
[[nodiscard]] DocumentWorkspaceSnapshot read_workspace_snapshot(const StateType& state) {
    if constexpr (requires { state.get(); }) {
        return state.get();
    } else if constexpr (requires { state.value(); }) {
        return state.value();
    } else if constexpr (requires { state.snapshot(); }) {
        return state.snapshot();
    } else if constexpr (requires { state.current(); }) {
        return state.current();
    } else if constexpr (requires { state.read(); }) {
        return state.read();
    } else if constexpr (requires { *state; }) {
        return *state;
    } else if constexpr (requires { state(); }) {
        return state();
    } else {
        static_assert(kDependentFalse<StateType>,
                      "State<DocumentWorkspaceSnapshot> must provide a readable snapshot accessor");
    }
}

[[nodiscard]] constexpr bool is_utf8_continuation(unsigned char byte) noexcept {
    return (byte & 0xC0U) == 0x80U;
}

[[nodiscard]] bool is_valid_utf8(std::string_view text) noexcept {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 <= 0x7FU) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2U && b0 <= 0xDFU) {
            if (i + 1 >= text.size() ||
                !is_utf8_continuation(static_cast<unsigned char>(text[i + 1]))) {
                return false;
            }
            i += 2;
            continue;
        }
        if (b0 >= 0xE0U && b0 <= 0xEFU) {
            if (i + 2 >= text.size()) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            if (b0 == 0xE0U) {
                if (b1 < 0xA0U || b1 > 0xBFU) {
                    return false;
                }
            } else if (b0 == 0xEDU) {
                if (b1 < 0x80U || b1 > 0x9FU) {
                    return false;
                }
            } else if (!is_utf8_continuation(b1)) {
                return false;
            }
            if (!is_utf8_continuation(b2)) {
                return false;
            }
            i += 3;
            continue;
        }
        if (b0 >= 0xF0U && b0 <= 0xF4U) {
            if (i + 3 >= text.size()) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            const auto b3 = static_cast<unsigned char>(text[i + 3]);
            if (b0 == 0xF0U) {
                if (b1 < 0x90U || b1 > 0xBFU) {
                    return false;
                }
            } else if (b0 == 0xF4U) {
                if (b1 < 0x80U || b1 > 0x8FU) {
                    return false;
                }
            } else if (!is_utf8_continuation(b1)) {
                return false;
            }
            if (!is_utf8_continuation(b2) || !is_utf8_continuation(b3)) {
                return false;
            }
            i += 4;
            continue;
        }
        return false;
    }
    return true;
}

[[nodiscard]] constexpr unsigned char fold_ascii(unsigned char byte) noexcept {
    if (byte >= 'A' && byte <= 'Z') {
        return static_cast<unsigned char>(byte + ('a' - 'A'));
    }
    return byte;
}

[[nodiscard]] bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (fold_ascii(static_cast<unsigned char>(lhs[i])) !=
            fold_ascii(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::size_t find_substring(std::string_view haystack,
                                         std::string_view needle,
                                         std::size_t start,
                                         bool match_case) noexcept {
    if (needle.empty() || start >= haystack.size() || needle.size() > haystack.size() - start) {
        return std::string_view::npos;
    }
    if (match_case) {
        return haystack.find(needle, start);
    }
    const auto first = fold_ascii(static_cast<unsigned char>(needle[0]));
    const std::size_t last_start = haystack.size() - needle.size();
    for (std::size_t pos = start; pos <= last_start; ++pos) {
        if (fold_ascii(static_cast<unsigned char>(haystack[pos])) != first) {
            continue;
        }
        bool matched = true;
        for (std::size_t j = 1; j < needle.size(); ++j) {
            if (fold_ascii(static_cast<unsigned char>(haystack[pos + j])) !=
                fold_ascii(static_cast<unsigned char>(needle[j]))) {
                matched = false;
                break;
            }
        }
        if (matched) {
            return pos;
        }
    }
    return std::string_view::npos;
}

[[nodiscard]] std::size_t align_utf8_prefix_end(std::string_view text,
                                                std::size_t max_bytes) noexcept {
    if (max_bytes >= text.size()) {
        return text.size();
    }
    std::size_t end = max_bytes;
    while (end > 0 && is_utf8_continuation(static_cast<unsigned char>(text[end]))) {
        --end;
    }
    return end;
}

[[nodiscard]] std::vector<WorkspaceDocumentInfo>
order_workspace_documents(const DocumentWorkspaceSnapshot& snapshot,
                          const WorkspaceSearchOptions& options) {
    std::vector<WorkspaceDocumentInfo> ordered;
    if (options.scope == WorkspaceSearchScope::active_only) {
        if (snapshot.active == 0) {
            return ordered;
        }
        for (const auto& info : snapshot.documents) {
            if (info.id == snapshot.active) {
                ordered.push_back(info);
                break;
            }
        }
        return ordered;
    }

    ordered.reserve(snapshot.documents.size());
    if (options.order == WorkspaceSearchOrder::active_first && snapshot.active != 0) {
        for (const auto& info : snapshot.documents) {
            if (info.id == snapshot.active) {
                ordered.push_back(info);
                break;
            }
        }
        for (const auto& info : snapshot.documents) {
            if (info.id != snapshot.active) {
                ordered.push_back(info);
            }
        }
        return ordered;
    }

    ordered = snapshot.documents;
    return ordered;
}

} // namespace

std::expected<void, WorkspaceSearchError>
validate_workspace_search_options(const WorkspaceSearchOptions& options) noexcept {
    if (options.max_total_matches == 0 ||
        options.max_total_matches > kHardWorkspaceSearchMaxMatches ||
        options.max_matches_per_document == 0 ||
        options.max_matches_per_document > kHardWorkspaceSearchMaxMatches ||
        options.max_query_bytes == 0 ||
        options.max_query_bytes > kHardWorkspaceSearchMaxQueryBytes ||
        options.max_documents == 0 ||
        options.max_documents > kHardWorkspaceSearchMaxDocuments ||
        options.max_bytes_scanned == 0) {
        return std::unexpected(WorkspaceSearchError::invalid_limits);
    }
    return {};
}

std::expected<WorkspaceSearchResult, WorkspaceSearchError>
search_workspace_documents(const DocumentWorkspace& workspace,
                           std::string_view query,
                           const WorkspaceSearchOptions& options) {
    if (const auto valid = validate_workspace_search_options(options); !valid) {
        return std::unexpected(valid.error());
    }
    if (query.size() > options.max_query_bytes) {
        return std::unexpected(WorkspaceSearchError::query_too_large);
    }
    if (!is_valid_utf8(query)) {
        return std::unexpected(WorkspaceSearchError::invalid_query_utf8);
    }

    const auto snapshot = read_workspace_snapshot(workspace.state());
    WorkspaceSearchResult result;
    result.query.assign(query);
    result.options = options;
    result.workspace_revision = snapshot.revision;
    result.active_document = snapshot.active;

    if (query.empty()) {
        return result;
    }

    const auto ordered = order_workspace_documents(snapshot, options);
    for (std::size_t doc_idx = 0; doc_idx < ordered.size(); ++doc_idx) {
        const auto& info = ordered[doc_idx];
        if (!workspace.is_open(info.id)) {
            continue;
        }
        const TextDocument* doc = workspace.document(info.id);
        if (doc == nullptr) {
            continue;
        }

        if (result.documents_scanned >= options.max_documents) {
            result.truncated = true;
            break;
        }
        if (result.bytes_scanned >= options.max_bytes_scanned) {
            result.truncated = true;
            break;
        }

        const std::string& full_text = doc->text();
        const std::size_t remaining_bytes = options.max_bytes_scanned - result.bytes_scanned;
        bool byte_truncated = false;
        std::string_view scan_view = full_text;
        if (full_text.size() > remaining_bytes) {
            const std::size_t prefix_end = align_utf8_prefix_end(full_text, remaining_bytes);
            scan_view = std::string_view(full_text.data(), prefix_end);
            byte_truncated = true;
        }

        ++result.documents_scanned;
        result.bytes_scanned += scan_view.size();

        const std::uint64_t doc_version = doc->version();
        WorkspaceDocumentMatches doc_matches;
        doc_matches.document_id = info.id;
        doc_matches.title = info.title;
        doc_matches.document_version = doc_version;
        doc_matches.active = (info.id == snapshot.active);
        doc_matches.dirty = info.dirty;
        doc_matches.truncated = byte_truncated;

        bool total_limit_hit = false;
        std::size_t pos = 0;
        while (true) {
            const std::size_t found = find_substring(scan_view, query, pos, options.match_case);
            if (found == std::string_view::npos) {
                break;
            }
            if (result.flat_matches.size() >= options.max_total_matches) {
                result.truncated = true;
                total_limit_hit = true;
                break;
            }
            if (doc_matches.ranges.size() >= options.max_matches_per_document) {
                doc_matches.truncated = true;
                result.truncated = true;
                break;
            }
            const WorkspaceByteRange range{found, found + query.size()};
            doc_matches.ranges.push_back(range);
            result.flat_matches.push_back(WorkspaceSearchMatch{info.id, doc_version, range});
            ++result.total_matches;
            pos = range.end;
        }

        if (byte_truncated) {
            result.truncated = true;
        }
        if (!doc_matches.ranges.empty()) {
            result.documents.push_back(std::move(doc_matches));
        }
        if (total_limit_hit || byte_truncated) {
            break;
        }
    }

    return result;
}

WorkspaceSelectionReport validate_workspace_selection(const DocumentWorkspace& workspace,
                                                      std::optional<WorkspaceSearchMatch> selected,
                                                      std::string_view query,
                                                      bool match_case) {
    WorkspaceSelectionReport report;
    if (!selected.has_value()) {
        report.reason = SelectionStaleReason::no_selection;
        return report;
    }

    report.selected = selected;
    if (selected->document_id == 0) {
        report.reason = SelectionStaleReason::document_missing;
        return report;
    }

    const bool is_open = workspace.is_open(selected->document_id);
    const TextDocument* doc = workspace.document(selected->document_id);
    if (!is_open) {
        report.reason = SelectionStaleReason::document_closed;
        report.document_open = false;
        if (doc != nullptr) {
            report.current_document_version = doc->version();
        }
        return report;
    }
    if (doc == nullptr) {
        report.reason = SelectionStaleReason::document_missing;
        report.document_open = false;
        return report;
    }

    const std::uint64_t current_version = doc->version();
    const std::string& text = doc->text();
    const bool in_bounds = selected->range.begin <= selected->range.end &&
                           selected->range.end <= text.size();
    bool still_matches = false;
    if (in_bounds) {
        if (query.empty()) {
            still_matches = true;
        } else {
            const std::string_view slice(text.data() + selected->range.begin,
                                         selected->range.size());
            still_matches = match_case ? (slice == query) : ascii_iequals(slice, query);
        }
    }

    report.current_document_version = current_version;
    report.document_open = true;
    report.range_in_bounds = in_bounds;
    report.text_still_matches = still_matches;

    if (current_version != selected->document_version || !in_bounds ||
        (!query.empty() && !still_matches)) {
        report.reason = SelectionStaleReason::document_edited;
    } else {
        report.reason = SelectionStaleReason::none;
    }
    return report;
}

WorkspaceDocumentSearch::WorkspaceDocumentSearch(const DocumentWorkspace& workspace,
                                                 WorkspaceSearchOptions options)
    : workspace_(workspace), options_(options) {
    if (!validate_workspace_search_options(options_)) {
        throw std::invalid_argument("workspace search options exceed valid bounds");
    }
    const auto snapshot = read_workspace_snapshot(workspace_.state());
    result_.options = options_;
    result_.workspace_revision = snapshot.revision;
    result_.active_document = snapshot.active;
}

std::optional<WorkspaceSearchMatch> WorkspaceDocumentSearch::selected_match() const noexcept {
    if (!selected_index_.has_value() || *selected_index_ >= result_.flat_matches.size()) {
        return std::nullopt;
    }
    return result_.flat_matches[*selected_index_];
}

std::expected<void, WorkspaceSearchError>
WorkspaceDocumentSearch::set_query(std::string_view query) {
    auto next = search_workspace_documents(workspace_, query, options_);
    if (!next) {
        return std::unexpected(next.error());
    }
    query_.assign(query);
    result_ = std::move(*next);
    selected_index_.reset();
    last_stale_report_.reset();
    return {};
}

std::expected<void, WorkspaceSearchError>
WorkspaceDocumentSearch::set_options(const WorkspaceSearchOptions& options) {
    if (const auto valid = validate_workspace_search_options(options); !valid) {
        return std::unexpected(valid.error());
    }
    auto next = search_workspace_documents(workspace_, query_, options);
    if (!next) {
        return std::unexpected(next.error());
    }
    options_ = options;
    result_ = std::move(*next);
    selected_index_.reset();
    last_stale_report_.reset();
    return {};
}

WorkspaceSearchRefreshReport WorkspaceDocumentSearch::refresh() {
    WorkspaceSearchRefreshReport report;
    const auto prior_selection = selected_match();
    const auto prior_status = selection_report();

    auto next = search_workspace_documents(workspace_, query_, options_);
    if (!next) {
        return report;
    }

    report.results_changed = (*next != result_);
    result_ = std::move(*next);

    if (prior_status.is_stale()) {
        report.selection_became_stale = true;
        report.stale_selection = prior_status;
        last_stale_report_ = prior_status;
        selected_index_.reset();
        return report;
    }

    if (prior_selection.has_value()) {
        const auto it = std::find(result_.flat_matches.begin(),
                                  result_.flat_matches.end(),
                                  *prior_selection);
        if (it != result_.flat_matches.end()) {
            selected_index_ = static_cast<std::size_t>(it - result_.flat_matches.begin());
        } else {
            selected_index_.reset();
        }
    }
    return report;
}

std::expected<WorkspaceSearchMatch, WorkspaceSearchError>
WorkspaceDocumentSearch::select_match(std::size_t flat_index) {
    if (flat_index >= result_.flat_matches.size()) {
        return std::unexpected(WorkspaceSearchError::selection_out_of_range);
    }
    selected_index_ = flat_index;
    last_stale_report_.reset();
    return result_.flat_matches[flat_index];
}

void WorkspaceDocumentSearch::clear_selection() noexcept {
    selected_index_.reset();
    last_stale_report_.reset();
}

WorkspaceSelectionReport WorkspaceDocumentSearch::selection_report() const {
    const auto selected=selected_match();
    if(selected && last_stale_report_ && last_stale_report_->selected==selected &&
       last_stale_report_->is_stale())return *last_stale_report_;
    auto report=validate_workspace_selection(workspace_,selected,query_,options_.match_case);
    if(report.is_stale())last_stale_report_=report;
    return report;
}

bool WorkspaceDocumentSearch::is_workspace_stale() const {
    const auto snapshot = read_workspace_snapshot(workspace_.state());
    if (snapshot.revision != result_.workspace_revision) {
        return true;
    }
    for (const auto& info : snapshot.documents) {
        if (!workspace_.is_open(info.id)) {
            return true;
        }
        const TextDocument* doc = workspace_.document(info.id);
        if (doc == nullptr || doc->version() != info.version) {
            return true;
        }
    }
    return false;
}

WorkspaceSearchStepResult WorkspaceDocumentSearch::step(bool reverse, bool wrap) {
    WorkspaceSearchStepResult out;
    if (query_.empty()) {
        selected_index_.reset();
        return out;
    }

    if (is_workspace_stale()) {
        const auto refresh_report = refresh();
        out.refreshed = true;
        if (refresh_report.selection_became_stale) {
            out.prior_selection_stale = refresh_report.stale_selection;
        }
    }

    const std::size_t count = result_.flat_matches.size();
    if (count == 0) {
        selected_index_.reset();
        return out;
    }

    if (!selected_index_.has_value() || *selected_index_ >= count) {
        selected_index_ = reverse ? (count - 1) : 0;
    } else if (reverse) {
        if (*selected_index_ > 0) {
            --(*selected_index_);
        } else if (wrap) {
            *selected_index_ = count - 1;
        } else {
            return out;
        }
    } else {
        if (*selected_index_ + 1 < count) {
            ++(*selected_index_);
        } else if (wrap) {
            *selected_index_ = 0;
        } else {
            return out;
        }
    }

    out.match = result_.flat_matches[*selected_index_];
    return out;
}

std::expected<WorkspaceSearchMatch, WorkspaceSearchError>
WorkspaceDocumentSearch::activate_selected(DocumentWorkspace& workspace) const {
    if (&workspace != &workspace_) {
        return std::unexpected(WorkspaceSearchError::workspace_mismatch);
    }
    const auto report = selection_report();
    if (!report.has_selection()) {
        return std::unexpected(WorkspaceSearchError::no_selection);
    }
    if (report.is_stale()) {
        return std::unexpected(WorkspaceSearchError::stale_selection);
    }
    const auto selected_tab = workspace.select(report.selected->document_id);
    if (!selected_tab) {
        return std::unexpected(WorkspaceSearchError::stale_selection);
    }
    return *report.selected;
}

} // namespace cx::gpui
