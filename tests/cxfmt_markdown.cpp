// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_markdown.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace cx::fmt;
    const std::string md = "Intro\r\n\r\n  ```cpp\r\nint  value=1;\r\n  ```\r\n\r\n~~~json\n{\"x\":1}\n~~~\n";
    const auto r = format_markdown(md);
    assert(r.ok);
    assert(r.text.find("Intro\r\n\r\n  ```cpp\r\n") == 0);
    assert(r.text.find("  ```\r\n") != std::string::npos);
    assert(r.text.find("~~~json\n") != std::string::npos);
    const auto unsupported = format_markdown("```python\nprint(1)\n```\n");
    assert(unsupported.ok);
    assert(unsupported.text == "```python\nprint(1)\n```\n");
    assert(unsupported.diagnostics.size() == 1);
    assert(unsupported.diagnostics[0].code == "markdown.unsupported_fence");
    assert(!unsupported.diagnostics[0].error);
    const auto prose = format_markdown("Text with ```cpp inline\nnot a fence\n");
    assert(prose.text == "Text with ```cpp inline\nnot a fence\n");
    assert(language_for_path("README.md") == Language::markdown);
    assert(language_for_path("guide.MARKDOWN") == Language::markdown);
    const std::string source = "Keep  prose and [link](x).\n\n```json\n{\"x\":1}\n```\n\nTail  text.\n";
    const auto normal = format(source, Language::markdown);
    assert(normal.ok && normal.text.starts_with("Keep  prose and [link](x).\n\n```json\n"));
    assert(normal.text.ends_with("```\n\nTail  text.\n"));
    assert(normal.edits.size() == 1 && apply_edits(source, normal.edits) == normal.text);
    assert(normal.edits[0].range.begin == source.find("{\"x\""));
    Style no_final; no_final.final_newline = false;
    const auto structural = format("```cpp\nint x=1;\n```\n", Language::markdown, no_final);
    assert(structural.ok && structural.text.find(";\n```\n") != std::string::npos);
    const std::string bad = "intro\n```json\n{\"x\":[1,]}\n```\n";
    const auto rejected = format(bad, Language::markdown);
    assert(!rejected.ok && rejected.text == bad && rejected.edits.empty());
    assert(rejected.diagnostics[0].range.begin == bad.find(']'));
    const auto only_prose = format(source, Language::markdown, {}, ByteRange{0, source.find('\n')+1});
    assert(only_prose.ok && only_prose.edits.empty() && only_prose.text == source);
}
