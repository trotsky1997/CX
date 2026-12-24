#if __has_include("cx/gpui/workspace_document_search.hpp")
#include "cx/gpui/workspace_document_search.hpp"
#elif __has_include("support/cx/gpui/workspace_document_search.hpp")
#include "support/cx/gpui/workspace_document_search.hpp"
#else
#include "../support/cx/gpui/workspace_document_search.hpp"
#endif

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace cx::gpui;

void require(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "Test assertion failed at line " << line << ": " << expr << '\n';
        std::abort();
    }
}

#define CX_REQUIRE(cond) require((cond), #cond, __LINE__)

void test_active_and_inactive_tabs_and_tab_stability() {
    DocumentWorkspace ws;
    const auto doc1 = ws.open("first.txt", "alpha beta alpha\nsecond line");
    const auto doc2 = ws.open("second.txt", "gamma alpha delta");
    const auto doc3 = ws.open("third.txt", "no match here");
    CX_REQUIRE(doc1.has_value() && doc2.has_value() && doc3.has_value());
    // doc3 is currently active; doc1 and doc2 are inactive.
    CX_REQUIRE(ws.active() == *doc3);

    const std::uint64_t v1 = ws.document(*doc1)->version();
    const std::uint64_t v2 = ws.document(*doc2)->version();

    WorkspaceDocumentSearch search(ws);
    CX_REQUIRE(search.set_query("alpha").has_value());
    CX_REQUIRE(search.result().documents_scanned == 3);
    CX_REQUIRE(search.documents().size() == 2);
    CX_REQUIRE(search.matches().size() == 3);

    CX_REQUIRE(search.documents()[0].document_id == *doc1);
    CX_REQUIRE(search.documents()[0].document_version == v1);
    CX_REQUIRE(!search.documents()[0].active);
    CX_REQUIRE(search.documents()[0].ranges.size() == 2);
    CX_REQUIRE((search.documents()[0].ranges[0] == WorkspaceByteRange{0, 5}));
    CX_REQUIRE((search.documents()[0].ranges[1] == WorkspaceByteRange{11, 16}));

    CX_REQUIRE(search.documents()[1].document_id == *doc2);
    CX_REQUIRE(search.documents()[1].document_version == v2);
    CX_REQUIRE(!search.documents()[1].active);
    CX_REQUIRE(search.documents()[1].ranges.size() == 1);
    CX_REQUIRE((search.documents()[1].ranges[0] == WorkspaceByteRange{6, 11}));

    // Select match in inactive doc1 and verify stepping & activation.
    const auto s0 = search.step();
    CX_REQUIRE(s0.match.has_value());
    CX_REQUIRE(s0.match->document_id == *doc1);
    CX_REQUIRE(s0.match->document_version == v1);
    CX_REQUIRE((s0.match->range == WorkspaceByteRange{0, 5}));

    const auto activated = search.activate_selected(ws);
    CX_REQUIRE(activated.has_value());
    CX_REQUIRE(ws.active() == *doc1);
    // Switching active tab must not make the selected match stale.
    CX_REQUIRE(search.selection_report().is_valid());
    CX_REQUIRE(!search.selection_report().is_stale());

    // active_first ordering puts active doc2 first, then inactive doc1.
    WorkspaceSearchOptions active_first_opts;
    active_first_opts.order = WorkspaceSearchOrder::active_first;
    CX_REQUIRE(ws.select(*doc2).has_value());
    const auto active_first_res = search_workspace_documents(ws, "alpha", active_first_opts);
    CX_REQUIRE(active_first_res.has_value());
    CX_REQUIRE(active_first_res->documents.size() == 2);
    CX_REQUIRE(active_first_res->documents[0].document_id == *doc2);
    CX_REQUIRE(active_first_res->documents[0].active);
    CX_REQUIRE(active_first_res->documents[1].document_id == *doc1);
    CX_REQUIRE(!active_first_res->documents[1].active);

    // active_only scope searches only the active tab.
    WorkspaceSearchOptions active_only_opts;
    active_only_opts.scope = WorkspaceSearchScope::active_only;
    const auto active_only_res = search_workspace_documents(ws, "alpha", active_only_opts);
    CX_REQUIRE(active_only_res.has_value());
    CX_REQUIRE(active_only_res->documents_scanned == 1);
    CX_REQUIRE(active_only_res->flat_matches.size() == 1);
    CX_REQUIRE(active_only_res->flat_matches[0].document_id == *doc2);
}

void test_utf8_exact_and_case_folding_and_validation() {
    DocumentWorkspace ws;
    // "café" is 5 bytes ('c','a','f',0xC3,0xA9). "文档" is 6 bytes.
    const auto doc = ws.open("utf8.txt", "caf\xC3\xA9 CAF\xC3\xA9 \xE6\x96\x87\xE6\xA1\xA3 aaaa");
    CX_REQUIRE(doc.has_value());

    // Exact UTF-8 match.
    const auto exact = search_workspace_documents(ws, "caf\xC3\xA9");
    CX_REQUIRE(exact.has_value());
    CX_REQUIRE(exact->flat_matches.size() == 1);
    CX_REQUIRE((exact->flat_matches[0].range == WorkspaceByteRange{0, 5}));

    // ASCII case-insensitive match preserves UTF-8 multi-byte codepoints and byte ranges.
    WorkspaceSearchOptions ci_opts;
    ci_opts.match_case = false;
    const auto ci = search_workspace_documents(ws, "CAF\xC3\xA9", ci_opts);
    CX_REQUIRE(ci.has_value());
    CX_REQUIRE(ci->flat_matches.size() == 2);
    CX_REQUIRE((ci->flat_matches[0].range == WorkspaceByteRange{0, 5}));
    CX_REQUIRE((ci->flat_matches[1].range == WorkspaceByteRange{6, 11}));

    // Non-overlapping matches on repeated text.
    const auto non_overlap = search_workspace_documents(ws, "aa");
    CX_REQUIRE(non_overlap.has_value());
    CX_REQUIRE(non_overlap->flat_matches.size() == 2);
    CX_REQUIRE((non_overlap->flat_matches[0].range == WorkspaceByteRange{19, 21}));
    CX_REQUIRE((non_overlap->flat_matches[1].range == WorkspaceByteRange{21, 23}));

    // Invalid UTF-8 queries rejected.
    const auto invalid_lead = search_workspace_documents(ws, "\xFF");
    CX_REQUIRE(!invalid_lead.has_value());
    CX_REQUIRE(invalid_lead.error() == WorkspaceSearchError::invalid_query_utf8);

    const auto invalid_surrogate = search_workspace_documents(ws, "\xED\xA0\x80");
    CX_REQUIRE(!invalid_surrogate.has_value());
    CX_REQUIRE(invalid_surrogate.error() == WorkspaceSearchError::invalid_query_utf8);

    const auto truncated_seq = search_workspace_documents(ws, "\xE2\x82");
    CX_REQUIRE(!truncated_seq.has_value());
    CX_REQUIRE(truncated_seq.error() == WorkspaceSearchError::invalid_query_utf8);
}

void test_bounded_search_limits() {
    DocumentWorkspace ws;
    const auto d1 = ws.open("one.txt", "hit hit hit hit");
    const auto d2 = ws.open("two.txt", "hit hit");
    const auto d3 = ws.open("three.txt", "hit");
    CX_REQUIRE(d1.has_value() && d2.has_value() && d3.has_value());

    // Query byte bound.
    WorkspaceSearchOptions query_limit;
    query_limit.max_query_bytes = 2;
    const auto too_long = search_workspace_documents(ws, "hit", query_limit);
    CX_REQUIRE(!too_long.has_value());
    CX_REQUIRE(too_long.error() == WorkspaceSearchError::query_too_large);

    // Per-document match limit truncates doc1 but continues to doc2 and doc3.
    WorkspaceSearchOptions per_doc;
    per_doc.max_matches_per_document = 2;
    per_doc.max_total_matches = 10;
    const auto per_doc_res = search_workspace_documents(ws, "hit", per_doc);
    CX_REQUIRE(per_doc_res.has_value());
    CX_REQUIRE(per_doc_res->truncated);
    CX_REQUIRE(per_doc_res->documents.size() == 3);
    CX_REQUIRE(per_doc_res->documents[0].truncated);
    CX_REQUIRE(per_doc_res->documents[0].ranges.size() == 2);
    CX_REQUIRE(!per_doc_res->documents[1].truncated);
    CX_REQUIRE(per_doc_res->documents[1].ranges.size() == 2);
    CX_REQUIRE(per_doc_res->documents[2].ranges.size() == 1);

    // Total match limit stops at 3 and marks truncated.
    WorkspaceSearchOptions total_limit;
    total_limit.max_total_matches = 3;
    const auto total_res = search_workspace_documents(ws, "hit", total_limit);
    CX_REQUIRE(total_res.has_value());
    CX_REQUIRE(total_res->truncated);
    CX_REQUIRE(total_res->flat_matches.size() == 3);

    // Exact match count equal to limit with no remaining matches is NOT truncated.
    WorkspaceSearchOptions exact_limit;
    exact_limit.max_total_matches = 7;
    const auto exact_res = search_workspace_documents(ws, "hit", exact_limit);
    CX_REQUIRE(exact_res.has_value());
    CX_REQUIRE(!exact_res->truncated);
    CX_REQUIRE(exact_res->flat_matches.size() == 7);

    // Document count limit.
    WorkspaceSearchOptions doc_limit;
    doc_limit.max_documents = 2;
    const auto doc_res = search_workspace_documents(ws, "hit", doc_limit);
    CX_REQUIRE(doc_res.has_value());
    CX_REQUIRE(doc_res->truncated);
    CX_REQUIRE(doc_res->documents_scanned == 2);

    // Byte scan limit aligns cleanly to UTF-8 and truncates.
    WorkspaceSearchOptions byte_limit;
    byte_limit.max_bytes_scanned = 7; // scans only "hit hit" of doc1
    const auto byte_res = search_workspace_documents(ws, "hit", byte_limit);
    CX_REQUIRE(byte_res.has_value());
    CX_REQUIRE(byte_res->truncated);
    CX_REQUIRE(byte_res->bytes_scanned <= 7);
    CX_REQUIRE(byte_res->flat_matches.size() == 2);

    // Invalid limits rejected.
    WorkspaceSearchOptions bad_limits;
    bad_limits.max_total_matches = 0;
    CX_REQUIRE(!validate_workspace_search_options(bad_limits).has_value());
}

void test_stale_selection_report_on_edit_and_close() {
    DocumentWorkspace ws;
    const auto inactive_id = ws.open("inactive.txt", "prefix target suffix");
    const auto active_id = ws.open("active.txt", "head target tail");
    CX_REQUIRE(inactive_id.has_value() && active_id.has_value());
    CX_REQUIRE(ws.active() == *active_id);

    WorkspaceDocumentSearch search(ws);
    CX_REQUIRE(search.set_query("target").has_value());
    CX_REQUIRE(search.matches().size() == 2);

    // Select match in inactive tab (index 0: "target" at [7, 13)).
    const auto sel0 = search.select_match(0);
    CX_REQUIRE(sel0.has_value());
    CX_REQUIRE(sel0->document_id == *inactive_id);
    const std::uint64_t inactive_v0 = sel0->document_version;

    // Editing the OTHER (active) tab does not make inactive_id's selection stale.
    const std::array<SourceEdit, 1> active_edit{SourceEdit{0, 0, "target "}};
    const auto active_edit_res =
        ws.apply_edits(*active_id, ws.document(*active_id)->version(), active_edit);
    CX_REQUIRE(active_edit_res.has_value());
    CX_REQUIRE(search.is_workspace_stale());
    const auto report_after_other_edit = search.selection_report();
    CX_REQUIRE(report_after_other_edit.is_valid());
    CX_REQUIRE(!report_after_other_edit.is_stale());

    // Refreshing updates active_id's matches and preserves inactive_id's selection.
    const auto refresh1 = search.refresh();
    CX_REQUIRE(refresh1.results_changed);
    CX_REQUIRE(!refresh1.selection_became_stale);
    CX_REQUIRE(search.selected_match().has_value());
    CX_REQUIRE(*search.selected_match() == *sel0);
    CX_REQUIRE(search.matches().size() == 3);

    // Edit inactive_id AFTER the selected range (bytes [7, 13) still hold "target").
    // Version changed, so selection must still report document_edited.
    const std::array<SourceEdit, 1> tail_edit{SourceEdit{20, 20, "!"}};
    const auto tail_edit_res =
        ws.apply_edits(*inactive_id, ws.document(*inactive_id)->version(), tail_edit);
    CX_REQUIRE(tail_edit_res.has_value());

    const auto stale_tail = search.selection_report();
    CX_REQUIRE(stale_tail.has_selection());
    CX_REQUIRE(!stale_tail.is_valid());
    CX_REQUIRE(stale_tail.is_stale());
    CX_REQUIRE(stale_tail.reason == SelectionStaleReason::document_edited);
    CX_REQUIRE(stale_tail.selected->document_version == inactive_v0);
    CX_REQUIRE(stale_tail.current_document_version == tail_edit_res->new_version);
    CX_REQUIRE(stale_tail.document_open);
    CX_REQUIRE(stale_tail.range_in_bounds);
    CX_REQUIRE(stale_tail.text_still_matches);

    // activate_selected refuses to activate a stale selection.
    const auto act_stale = search.activate_selected(ws);
    CX_REQUIRE(!act_stale.has_value());
    CX_REQUIRE(act_stale.error() == WorkspaceSearchError::stale_selection);
    CX_REQUIRE(ws.active() == *active_id);

    // step() refreshes, reports prior_selection_stale, and moves to a valid match.
    const auto stepped = search.step();
    CX_REQUIRE(stepped.refreshed);
    CX_REQUIRE(stepped.prior_selection_stale.is_stale());
    CX_REQUIRE(stepped.prior_selection_stale.reason == SelectionStaleReason::document_edited);
    CX_REQUIRE(stepped.match.has_value());
    CX_REQUIRE(search.last_stale_report().has_value());
    CX_REQUIRE(search.selection_report().is_valid());

    // Edit that directly replaces the matched text.
    const auto matched_now = search.selected_match();
    CX_REQUIRE(matched_now.has_value());
    const auto edited_doc = matched_now->document_id;
    const std::array<SourceEdit, 1> replace_match{
        SourceEdit{matched_now->range.begin, matched_now->range.end, "X"}};
    const auto replace_res =
        ws.apply_edits(edited_doc, ws.document(edited_doc)->version(), replace_match);
    CX_REQUIRE(replace_res.has_value());

    const auto stale_replaced = search.selection_report();
    CX_REQUIRE(stale_replaced.is_stale());
    CX_REQUIRE(stale_replaced.reason == SelectionStaleReason::document_edited);
    CX_REQUIRE(!stale_replaced.text_still_matches);

    const auto refresh2 = search.refresh();
    CX_REQUIRE(refresh2.selection_became_stale);
    CX_REQUIRE(refresh2.stale_selection.reason == SelectionStaleReason::document_edited);
    CX_REQUIRE(!search.selected_match().has_value());

    // Closing a tab with a selected match reports document_closed.
    CX_REQUIRE(search.matches().size() >= 1);
    const auto picked = search.select_match(0);
    CX_REQUIRE(picked.has_value());
    const DocumentId closed_id = picked->document_id;
    CX_REQUIRE(ws.close(closed_id, DocumentCloseDecision::discard).has_value());

    const auto stale_closed = search.selection_report();
    CX_REQUIRE(stale_closed.is_stale());
    CX_REQUIRE(stale_closed.reason == SelectionStaleReason::document_closed);
    CX_REQUIRE(!stale_closed.document_open);

    // Reopening restores visibility in subsequent searches.
    CX_REQUIRE(ws.reopen(closed_id).has_value());
    const auto refresh3 = search.refresh();
    CX_REQUIRE(refresh3.selection_became_stale);
    CX_REQUIRE(refresh3.stale_selection.reason == SelectionStaleReason::document_closed);
    bool found_reopened = false;
    for (const auto& m : search.matches()) {
        if (m.document_id == closed_id) {
            found_reopened = true;
            break;
        }
    }
    CX_REQUIRE(found_reopened);
}

void test_step_wrapping_and_empty_states() {
    DocumentWorkspace ws;
    WorkspaceDocumentSearch empty_search(ws);
    CX_REQUIRE(empty_search.set_query("x").has_value());
    CX_REQUIRE(empty_search.matches().empty());
    CX_REQUIRE(!empty_search.step().match.has_value());

    const auto id = ws.open("a.txt", "x x");
    CX_REQUIRE(id.has_value());
    CX_REQUIRE(empty_search.refresh().results_changed);
    CX_REQUIRE(empty_search.matches().size() == 2);

    // Step forward without wrap stops at end.
    CX_REQUIRE(empty_search.step(false, false).match->range.begin == 0);
    CX_REQUIRE(empty_search.step(false, false).match->range.begin == 2);
    CX_REQUIRE(!empty_search.step(false, false).match.has_value());
    CX_REQUIRE(empty_search.selected_index() == 1);

    // Step forward with wrap returns to 0; backward with wrap goes to 1.
    CX_REQUIRE(empty_search.step(false, true).match->range.begin == 0);
    CX_REQUIRE(empty_search.step(true, true).match->range.begin == 2);

    // Empty query clears matches and selection.
    CX_REQUIRE(empty_search.set_query("").has_value());
    CX_REQUIRE(empty_search.matches().empty());
    CX_REQUIRE(!empty_search.selected_match().has_value());
}

} // namespace

int main() {
    test_active_and_inactive_tabs_and_tab_stability();
    test_utf8_exact_and_case_folding_and_validation();
    test_bounded_search_limits();
    test_stale_selection_report_on_edit_and_close();
    test_step_wrapping_and_empty_states();
    return 0;
}
