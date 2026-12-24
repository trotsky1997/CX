#include "cx/gpui/document_edit_history.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <string>

using namespace cx::gpui;

static void multibyte_group_restores_selection() {
    DocumentEditHistory history;
    const std::string original = "A\xC3\xA9" "Z";
    assert(history.reset(original) == TextBuffer::Status::ok);
    assert(history.set_selection(3, 1) == TextBuffer::Status::ok);
    const auto version = history.version();
    const std::array first{SourceEdit{1, 3, "\xE7\x8C\xAB"}};
    const std::array second{SourceEdit{4, 5, "!"}};
    const std::array batches{DocumentEditBatch{first}, DocumentEditBatch{second}};
    const auto result = history.apply_group(version, batches);
    assert(result && result->changed && result->applied_edits == 2);
    assert(history.text() == "A\xE7\x8C\xAB!");
    const auto after_anchor = history.anchor();
    const auto after_caret = history.caret();
    assert(history.version() == version + 1);
    assert(history.undo());
    assert(history.text() == original && history.anchor() == 3 && history.caret() == 1);
    assert(history.version() == version + 2 && !history.can_undo());
    assert(history.redo());
    assert(history.text() == "A\xE7\x8C\xAB!");
    assert(history.anchor() == after_anchor && history.caret() == after_caret);
    assert(history.version() == version + 3);
}

static void new_edit_invalidates_redo() {
    DocumentEditHistory history;
    assert(history.reset("ab") == TextBuffer::Status::ok);
    const std::array first{SourceEdit{1, 1, "\xC3\xA9"}};
    const auto applied = history.apply_edits(history.version(), first);
    assert(applied && applied->changed);
    assert(history.undo() && history.can_redo());
    const std::array replacement{SourceEdit{0, 1, "x"}};
    const auto branch = history.apply_edits(history.version(), replacement);
    assert(branch && branch->changed);
    assert(!history.can_redo() && !history.redo());
    assert(history.text() == "xb");
    assert(history.undo() && history.text() == "ab");
    assert(history.redo() && history.text() == "xb");
}

static void failed_group_is_atomic() {
    DocumentEditHistory history;
    assert(history.reset("\xC3\xA9") == TextBuffer::Status::ok);
    const auto version = history.version();
    const std::array first{SourceEdit{2, 2, "x"}};
    const std::array invalid{SourceEdit{1, 2, "y"}};
    const std::array batches{DocumentEditBatch{first}, DocumentEditBatch{invalid}};
    const auto result = history.apply_group(version, batches);
    assert(!result && result.error().status == DocumentEditStatus::invalid_boundary);
    assert(history.text() == "\xC3\xA9" && history.version() == version);
    assert(!history.can_undo());
    const auto stale = history.apply_edits(version + 1, first);
    assert(!stale && stale.error().status == DocumentEditStatus::stale_version);
    assert(stale.error().expected_version == version + 1 && stale.error().actual_version == version);
}

static void limits_and_reset() {
    DocumentEditHistory history(32, 1, 32);
    assert(history.reset("a") == TextBuffer::Status::ok);
    const std::array append{SourceEdit{1, 1, "b"}};
    const auto first = history.apply_edits(history.version(), append);
    assert(first);
    const std::array next{SourceEdit{2, 2, "c"}};
    const auto second = history.apply_edits(history.version(), next);
    assert(second);
    assert(history.undo() && history.text() == "ab" && !history.can_undo());
    history.set_limits(0, 0);
    assert(!history.can_redo());
    const auto third = history.apply_edits(history.version(), next);
    assert(third && third->changed && !history.can_undo());
    const auto version = history.version();
    assert(history.reset("z") == TextBuffer::Status::ok);
    assert(history.version() == version + 1 && history.text() == "z");
}

int main() {
    multibyte_group_restores_selection();
    new_edit_invalidates_redo();
    failed_group_is_atomic();
    limits_and_reset();
}
