// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace cx::fmt;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Compare non-whitespace source characters, including comments and literals.
// Fixtures keep whitespace inside these tokens fixed through explicit checks.
std::string compact(std::string_view text) {
    std::string result;
    for (char c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') result += c;
    return result;
}
Result formatted(std::string_view source, Language language = Language::cpp2,
                 std::optional<ByteRange> range = std::nullopt) {
    auto result = format(source, language, {}, range);
    require(result.ok, "format failed");
    require(apply_edits(source, result.edits) == result.text, "edits do not reproduce output");
    require(compact(source) == compact(result.text), "non-whitespace spelling changed");
    if (!range) {
        const auto again = format(result.text, language);
        require(again.ok && again.text == result.text && again.edits.empty(), "layout is not stable");
    }
    return result;
}
void contains(std::string_view text, std::string_view part) {
    if (text.find(part) == std::string_view::npos) throw std::runtime_error("Missing: " + std::string(part) + "\nActual: " + std::string(text));
}
void declarations() {
    const auto r = formatted("point: type = {\n x: int = 0;\n y: int = 0;\n};\n"
                             "sum:(in a:int,in b:int)->int={return a+b;}\n");
    contains(r.text, "point: type = {");
    contains(r.text, "    x: int = 0;");
    contains(r.text, "sum: (in a: int, in b: int) -> int = {");
    contains(r.text, "    return a + b;");
    const auto objects = formatted("first: int = 1; second: int = first + 2;");
    contains(objects.text, "first: int = 1;\nsecond: int = first + 2;");
}
void parameters_and_closures() {
    const auto r = formatted("update:(inout x:int,out y:int,move z:widget,forward w:widget)->void="
                             "{y=x;use(value:y,limit:10);}\n"
                             "make:()->auto={return :(in x:int)->int={return x+1;};}\n");
    contains(r.text, "update: (inout x: int, out y: int, move z: widget, forward w: widget) -> void = {");
    contains(r.text, "use(value: y, limit: 10)");
    contains(r.text, "make: () -> auto = {");
    contains(r.text, "(in x: int) -> int = {");
}
void contracts_and_inspect() {
    const auto r = formatted("checked:(in x:int)->int pre(x>0) post(x>0)="
                             "{return inspect x {0=0;1=1;is int=2;};}\n");
    contains(r.text, "checked: (in x: int) -> int pre (x > 0) post (x > 0) = {");
    contains(r.text, "inspect x {");
    const auto nested = formatted("f:(in x:int)->int={return choose(flag:x>0?1:2);}\n");
    contains(nested.text, "choose(flag: x > 0 ? 1 : 2)");
}
void ambiguity() {
    const auto r = formatted("f:(in x:int)->int={again: while(x){x=x>2?x:2;break;}return x;}\n");
    contains(r.text, "again:\n");
    contains(r.text, "x > 2 ? x : 2");
    const auto cpp = formatted("int f(int x){again: while(x){x=x>2?x:2;break;}return x;}", Language::cpp);
    contains(cpp.text, "x > 2 ? x : 2");
    const auto c = formatted("int f(int x){done: return x;}", Language::c);
    contains(c.text, "done:");
}
void protected_and_ranges() {
    const std::string directive = "#define KEEP(x) ((x) +  1)\\\n + 0\n";
    const std::string disabled = "// cxfmt: off\nkeep:   int=  7;\n// cxfmt: on\n";
    const std::string source = directive + disabled + "// preserve  comment\nvalue:int=1;\n";
    const auto r = formatted(source);
    require(r.text.starts_with(directive + disabled), "protected source changed");
    contains(r.text, "// preserve  comment");
    contains(r.text, "value: int = 1;");
    const std::string lines = "a:int=1;\nb:int=2;\nc:int=3;\n";
    const auto selected = formatted(lines, Language::cpp2, ByteRange{10, 15});
    require(selected.effective_range.has_value(), "missing effective range");
    require(selected.text == "a:int=1;\nb: int = 2;\nc:int=3;\n", "range escaped selected line");
    for (const auto& edit : selected.edits)
        require(edit.range.begin >= selected.effective_range->begin && edit.range.end <= selected.effective_range->end,
                "edit outside effective range");
    const auto literals = formatted("s: string = \"a  : b\"; /* keep  : */\n");
    contains(literals.text, "\"a  : b\"");
    contains(literals.text, "/* keep  : */");
}
} // namespace

int main() {
    declarations();
    parameters_and_closures();
    contracts_and_inspect();
    ambiguity();
    protected_and_ranges();
}
