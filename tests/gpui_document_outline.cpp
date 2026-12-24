#include "support/cx/gpui/document_outline.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx::gpui;

namespace {

void projection_and_selection() {
    DocumentWorkspace workspace;
    const auto opened = workspace.open("sample", "a\xC3\xA9\nxyz");
    assert(opened);
    const auto* doc = workspace.document(*opened);
    assert(doc);
    DocumentOutline outline(workspace);
    assert(outline.status() == DocumentOutlineStatus::empty);

    const std::vector<DocumentOutlineRecord> records{
        {42, 9, "method()", 4, 7},
        {9, 0, "Class <T>", 0, 7},
        {10, 9, "é", 1, 3},
        {88, 0, "other", 7, 7}
    };
    const auto result = outline.replace(*opened, doc->version(), records);
    assert(result);
    assert(outline.status() == DocumentOutlineStatus::current);
    const auto rows = outline.tree().visible_rows();
    assert(rows.size() == 5);
    assert(rows[0].id == outline.root_id());
    assert(rows[1].text == "Class <T>" && rows[1].depth == 1);
    assert(rows[2].text == "method()" && rows[2].depth == 2);
    assert(rows[3].text == "é" && rows[3].depth == 2);
    assert(rows[4].text == "other" && rows[4].depth == 1);
    assert(!outline.source_id(outline.root_id()));
    assert(outline.source_id(*outline.tree_id(42)) == 42);
    assert(outline.tree().collapse(*outline.tree_id(9)));
    assert(outline.select(42));
    const auto* selected = outline.selected_record();
    assert(selected && selected->id == 42 && selected->begin == 4 && selected->end == 7);
    assert(!outline.select(999));
    assert(outline.selected_record()->id == 42);
    assert(outline.tree().collapse(*outline.tree_id(9)));
    assert(outline.selected_record()->id == 9);
}

void invalid_replacements_preserve_projection() {
    DocumentWorkspace workspace;
    const auto opened = workspace.open("sample", "a\xC3\xA9z");
    assert(opened);
    const auto version = workspace.document(*opened)->version();
    DocumentOutline outline(workspace);
    const std::vector<DocumentOutlineRecord> valid{{5, 0, "original", 0, 4}};
    assert(outline.replace(*opened, version, valid));
    assert(outline.select(5));
    const auto reject = [&](std::vector<DocumentOutlineRecord> records,
                            DocumentOutlineError error, std::size_t index) {
        const auto result = outline.replace(*opened, version, records);
        assert(!result && result.error().error == error);
        assert(result.error().record_index == index);
        assert(outline.selected_record() && outline.selected_record()->id == 5);
        assert(outline.tree().visible_rows()[1].text == "original");
    };
    reject({{0, 0, "", 0, 0}}, DocumentOutlineError::invalid_id, 0);
    reject({{1, 0, "", 0, 0}, {1, 0, "", 0, 0}}, DocumentOutlineError::duplicate_id, 1);
    reject({{1, 7, "", 0, 0}}, DocumentOutlineError::missing_parent, 0);
    reject({{1, 2, "", 0, 0}, {2, 1, "", 0, 0}}, DocumentOutlineError::parent_cycle, 0);
    reject({{1, 1, "", 0, 0}}, DocumentOutlineError::parent_cycle, 0);
    reject({{1, 0, "", 3, 2}}, DocumentOutlineError::invalid_range, 0);
    reject({{1, 0, "", 0, 5}}, DocumentOutlineError::invalid_range, 0);
    reject({{1, 0, "", 2, 3}}, DocumentOutlineError::invalid_boundary, 0);
    reject({{1, 0, "", 1, 2}}, DocumentOutlineError::invalid_boundary, 0);
}

void version_and_lifetime() {
    DocumentWorkspace workspace;
    const auto opened = workspace.open("sample", "abc");
    assert(opened);
    const auto version = workspace.document(*opened)->version();
    DocumentOutline outline(workspace);
    const std::vector<DocumentOutlineRecord> records{{1, 0, "symbol", 0, 3}};
    assert(outline.replace(*opened, version, records));
    const std::vector<SourceEdit> edits{{0, 1, "A"}};
    const auto edited = workspace.apply_edits(*opened, version, edits);
    assert(edited && edited->changed);
    assert(outline.status() == DocumentOutlineStatus::stale);
    assert(!outline.select(1));
    const auto rejected = outline.replace(*opened, version, records);
    assert(!rejected && rejected.error().error == DocumentOutlineError::stale_version);
    const auto current = workspace.document(*opened)->version();
    assert(outline.replace(*opened, current, records));
    assert(outline.status() == DocumentOutlineStatus::current);
    assert(workspace.close(*opened, DocumentCloseDecision::discard));
    assert(outline.status() == DocumentOutlineStatus::document_closed);
    const auto closed = outline.replace(*opened, current, records);
    assert(!closed && closed.error().error == DocumentOutlineError::document_not_open);
    assert(!outline.select(1));
    outline.clear();
    assert(outline.status() == DocumentOutlineStatus::empty);
    assert(outline.tree().visible_rows().empty());
}

void empty_records_and_distinct_documents() {
    DocumentWorkspace workspace;
    const auto first = workspace.open("first", "abc");
    const auto second = workspace.open("second", "xyz");
    assert(first && second);
    DocumentOutline outline(workspace);
    const auto version = workspace.document(*first)->version();
    assert(outline.replace(*first, version, {}));
    assert(outline.status() == DocumentOutlineStatus::current);
    assert(outline.tree().visible_rows().size() == 1);
    assert(!outline.selected_record());
    assert(workspace.active() == *second);
    assert(outline.document_id() == *first);
    const std::vector<DocumentOutlineRecord> records{{1, 0, "", 3, 3}};
    assert(outline.replace(*first, version, records));
    assert(outline.select(1));
    assert(outline.selected_record()->label.empty());
}

} // namespace

int main() {
    projection_and_selection();
    invalid_replacements_preserve_projection();
    version_and_lifetime();
    empty_records_and_distinct_documents();
}
