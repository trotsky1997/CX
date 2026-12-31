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
        if (!(again.ok && again.text == result.text && again.edits.empty())) {
            // Bound only diagnostic excerpts; the original predicate is exact.
            const auto bounded = [](std::string_view value) {
                std::string excerpt(value.substr(0, 4096));
                if (value.size() > 4096) excerpt += "\n[truncated]";
                return excerpt;
            };
            throw std::runtime_error("layout is not stable\nInput:\n" + bounded(source) +
                "\nFirst formatted text:\n" + bounded(result.text) +
                "\nSecond formatted text:\n" + bounded(again.text) +
                "\nSecond ok=" + std::to_string(again.ok) +
                " edits=" + std::to_string(again.edits.size()));
        }
    }
    return result;
}
void contains(std::string_view text, std::string_view part) {
    if (text.find(part) != std::string_view::npos) return;
    // The predicate is unchanged; bound the failure excerpt, not the check.
    const auto bounded = [](std::string_view value, std::size_t limit) {
        std::string excerpt(value.substr(0, limit));
        if (value.size() > limit) excerpt += "\n[truncated]";
        return excerpt;
    };
    throw std::runtime_error("expected layout fragment missing\nExpected fragment:\n" +
        bounded(part, 256) + "\nActual formatted text:\n" + bounded(text, 4096));
}
void inline_function_in_document() {
    const auto mixed = formatted(
        "point: type = {\r\n x: int = 0;\r\n};\r\n"
        "f:(in a:int,inout b:int,out c:int,move d:int,copy e:int,forward g:int)->int={return a+b;}\r\n"
        "last:int=3;\r\n");
    contains(mixed.text, "point: type = {\r\n    x: int = 0;\r\n};\r\n");
    contains(mixed.text, "f: (in a: int, inout b: int, out c: int, move d: int, copy e: int, forward g: int) -> int = {\r\n");
    contains(mixed.text, "    return a + b;\r\n}\r\nlast: int = 3;\r\n");
    for (std::size_t i = 0; i < mixed.text.size(); ++i)
        if (mixed.text[i] == '\n') require(i && mixed.text[i-1]=='\r', "CRLF was not retained");
    const std::string protected_function =
        "// cxfmt: off\nkeep:(in x:int)->int={return x+1;}\n// cxfmt: on\n";
    const auto protected_mixed = formatted(protected_function +
        "f:(in x:int)->int={return x+1;}\n");
    require(protected_mixed.text.starts_with(protected_function), "protected function changed");
    contains(protected_mixed.text, "f: (in x: int) -> int = {\n    return x + 1;\n}");
    const auto ordinary_name = formatted("f:(in:int)->int={return in;}\n");
    contains(ordinary_name.text, "f: (in: int) -> int = {\n    return in;\n}");
}
void flat_objects_in_document() {
    const auto two = formatted("first:int=1; second:int=first+2;\n");
    require(two.text == "first: int = 1;\nsecond: int = first + 2;\n",
            "two complete objects were not separated");
    const auto three = formatted("a:int=1; b:int=a+2; c:ns::T=b+3+4;\r\n");
    require(three.text == "a: int = 1;\r\nb: int = a + 2;\r\nc: ns::T = b + 3 + 4;\r\n",
            "three complete objects or CRLF were not retained");
    const std::string unsupported = "a: int = 1; b: int = f(2);\n";
    require(formatted(unsupported).text == unsupported, "unrecognized line was changed");
    const std::string disabled =
        "// cxfmt: off\nkeep:int=1; other:int=keep+2;\n// cxfmt: on\n";
    const auto mixed = formatted(disabled + "a:int=2; b:int=a+3;\n");
    require(mixed.text == disabled + "a: int = 2;\nb: int = a + 3;\n",
            "protected object run or following order changed");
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
    contains(r.text, "checked: (in x: int) -> int pre(x > 0) post(x > 0) = {");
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
    flat_objects_in_document();
    inline_function_in_document();
    declarations();
    parameters_and_closures();
    contracts_and_inspect();
    ambiguity();
    protected_and_ranges();
}
