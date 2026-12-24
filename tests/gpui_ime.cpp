#include "../support/cx/gpui/ime.hpp"

#include <cassert>
#include <string>

// Source-only fixture: call from a local test harness when desired.
void gpui_ime_fixture() {
    using namespace cx::gpui;
    TextEdit edit;
    assert(edit.set_text("hello") == TextEdit::Status::ok);
    assert(edit.set_selection(1, 4) == TextEdit::Status::ok);

    ImeController ime;
    assert(ime.begin(edit, 7, 3) == ImeController::Status::ok);
    assert(ime.update(7, 3, "é", 2, {0, 2}) == ImeController::Status::ok);
    assert(edit.text() == "hello"); // preedit is not committed storage
    const auto draw = ime.drawing();
    assert(draw.target == 7 && draw.replace_begin == 1 && draw.replace_end == 4);
    assert(ime.commit(7, 3) == ImeController::Status::ok);
    assert(edit.text() == "hélo");

    TextBuffer buffer;
    assert(buffer.set_text("abc") == TextBuffer::Status::ok);
    assert(buffer.set_selection(1, 2) == TextBuffer::Status::ok);
    assert(ime.begin(buffer, 9, 11) == ImeController::Status::ok);
    assert(ime.update(9, 11, "x", 1) == ImeController::Status::ok);
    assert(ime.update(10, 11, "y", 1) == ImeController::Status::stale_target);
    assert(buffer.text() == "abc");

    assert(ime.begin(buffer, 9, 12) == ImeController::Status::ok);
    assert(ime.update(9, 12, "x", 1) == ImeController::Status::ok);
    assert(ime.cancel() == ImeController::Status::ok);
    assert(buffer.text() == "abc");
}
