// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_editorconfig.hpp"
#include <cassert>

using namespace cx::fmt::editorconfig;
int main() {
    const auto doc = parse("root = true\nindent_style = space\nindent_size = 2\n[*.cpp]\nindent_size = 8\nend_of_line = crlf\n[generated/**]\nindent_size = unset\n");
    assert(doc.ok());
    const auto cpp = apply(doc, "src/main.cpp");
    assert(cpp.ok() && cpp.properties.root.value());
    assert(cpp.properties.use_tabs.has_value() && !*cpp.properties.use_tabs);
    assert(cpp.properties.indent_size == 8u);
    assert(cpp.properties.end_of_line == "crlf");
    const auto generated = apply(doc, "generated/out.cpp");
    assert(generated.ok() && !generated.properties.indent_size);

    const auto inherited = read_apply("indent_size=3\n[*.h]\nindent_size=unset\n", "x.h");
    assert(inherited.ok() && !inherited.properties.indent_size);
    const auto reset = read_apply("indent_size=tab\nmax_line_length=off\n", "x");
    assert(reset.ok() && reset.properties.indent_size == 0u && reset.properties.max_line_length == 0u);
    auto parent = read_apply("indent_style=tab\nindent_size=2\ntab_width=8\nend_of_line=crlf\ninsert_final_newline=false\ntrim_trailing_whitespace=true\nmax_line_length=80\n", "x").properties;
    const auto child = read_apply("[*]\nindent_style=unset\nindent_size=unset\ntab_width=unset\nend_of_line=unset\ninsert_final_newline=unset\ntrim_trailing_whitespace=unset\nmax_line_length=unset\n", "x");
    assert(child.ok()); overlay(parent, child.properties);
    assert(!parent.use_tabs && !parent.indent_size && !parent.tab_width && !parent.end_of_line &&
           !parent.insert_final_newline && !parent.trim_trailing_whitespace && !parent.max_line_length);
    overlay(parent, read_apply("indent_size=6\n", "x").properties);
    assert(parent.indent_size == 6u);
    const auto bad = parse("[*.cpp]\nindent_size=0\ninsert_final_newline=maybe\n");
    assert(!bad.ok() && bad.diagnostics.size() == 2);
    assert(bad.diagnostics[0].line == 2 && bad.diagnostics[1].line == 3);

    const auto globs = read_apply("[src/**/test?.[ch]pp]\nmax_line_length=88\n", "src/a/test1.cpp");
    assert(globs.ok() && globs.properties.max_line_length == 88u);
    return 0;
}
