#include "support/cx/gpui/text_edit.hpp"

#include <cassert>
#include <string>

int main() {
    using cx::gpui::TextEdit;
    TextEdit edit(16);
    assert(edit.set_text("abc") == TextEdit::Status::ok);
    assert(edit.backspace() && edit.text() == "ab");
    edit.home();
    edit.move_right(true);
    assert(edit.selection().size() == 1);
    assert(edit.replace_selection("Z") == TextEdit::Status::ok && edit.text() == "Zb");

    assert(edit.set_text("A\xF0\x9F\x98\x80" "B") == TextEdit::Status::ok);
    edit.end();
    assert(edit.backspace() && edit.text() == "A\xF0\x9F\x98\x80");
    assert(edit.backspace() && edit.text() == "A");
    assert(edit.set_text("keep") == TextEdit::Status::ok);
    assert(edit.set_text(std::string("\xC0\x80", 2)) == TextEdit::Status::invalid_utf8);
    assert(edit.text() == "keep");
    assert(edit.set_text("12345678901234567") == TextEdit::Status::too_large);
    assert(edit.text() == "keep");
    assert(edit.set_text("a\nb") == TextEdit::Status::forbidden_line_break);
    assert(edit.text() == "keep");

    assert(edit.set_preedit("候") == TextEdit::Status::ok);
    assert(edit.composing() && edit.text() == "keep");
    assert(edit.commit_preedit() == TextEdit::Status::ok && edit.text() == "keep候");
    assert(edit.set_preedit("x") == TextEdit::Status::ok);
    assert(edit.cancel_preedit() == TextEdit::Status::ok && edit.text() == "keep候");

    assert(edit.set_text("\xF0\x9F\x98\x80") == TextEdit::Status::ok);
    assert(edit.set_selection(1, 1) == TextEdit::Status::invalid_utf8);
    assert(edit.set_selection(0, 4) == TextEdit::Status::ok);
    assert(edit.replace_selection("") == TextEdit::Status::ok && edit.text().empty());

    // Embedded NUL is a valid U+0000 scalar in this length-aware string API.
    const std::string nul("a\0b", 3);
    assert(edit.set_text(nul) == TextEdit::Status::ok);
    assert(edit.text().size() == 3);
    edit.home();
    assert(edit.erase_forward() && edit.text() == std::string("\0b", 2));
}
