#include "support/cx/gpui/text_buffer.hpp"

#include <cassert>
#include <string>

int main() {
    using cx::gpui::TextBuffer;
    TextBuffer b(64, 8, 1024);
    assert(b.set_text("one\r\ntwo", TextBuffer::NewlineMode::normalize_crlf) == TextBuffer::Status::ok);
    assert(b.text() == "one\ntwo");
    assert(b.line_count() == 2);
    assert(b.byte_to_line_position(6).line == 1);
    assert(b.byte_to_line_position(6).column == 2);

    assert(b.set_selection(1, 3) == TextBuffer::Status::ok);
    assert(b.insert("X") == TextBuffer::Status::ok);
    assert(b.text() == "oX\ntwo");
    assert(b.anchor() == 2 && b.caret() == 2);
    assert(b.undo());
    assert(b.text() == "one\ntwo");
    assert(b.anchor() == 1 && b.caret() == 3);
    assert(b.redo());
    assert(b.text() == "oX\ntwo");

    const std::string utf8 = "A\xE2\x82\xAC";
    assert(b.set_text(utf8) == TextBuffer::Status::ok);
    assert(b.set_selection(2, 2) == TextBuffer::Status::invalid_boundary);
    assert(b.set_selection(1, 4) == TextBuffer::Status::ok);
    assert(b.backspace());
    assert(b.text() == "A");
    assert(b.set_text("bad\rline") == TextBuffer::Status::invalid_utf8);

    TextBuffer bounded(8, 1, 64);
    assert(bounded.set_text("a") == TextBuffer::Status::ok);
    assert(bounded.insert("b") == TextBuffer::Status::ok);
    assert(bounded.insert("c") == TextBuffer::Status::ok);
    assert(bounded.undo());
    assert(bounded.text() == "ab");
    assert(bounded.undo());
    assert(!bounded.undo());
    return 0;
}
