# Owning regex captures

`<cx/regex.hpp>`, the `cx.regex` module, `CX::CoreRegex` and the `cx-regex` native
package expose `CaptureProjection` and the normal `search_captures` entry.

`search_captures(regex, text, start)` first uses the existing Regex search and
its input/capture limits. A successful match copies its whole match and indexed
capture groups into owning buffers under the regex output-copy budget. A
no-match result remains an empty optional. `CaptureSearchError` preserves either
the existing `RegexError` or a concrete projection range/boundary error.

Projection uses the Core UTF-8 rules and byte boundaries. Unmatched groups stay
distinct from matched empty groups. Existing `RegexMatch` objects can also be
projected explicitly, and a projection can be cloned or queried for owning
copies and bounded borrowed slices. Borrowed group/pointer/text getters require
the projection owner to remain alive; the ordinary rvalue borrowing forms are
deleted. Extracted bytes no longer borrow the searched input string.

This API uses indexed groups because the existing RegexMatch contract supplies
indices. It does not invent named group metadata. The source unit
`tests/regex_capture_projection.cpp` includes actual regex compile/search,
ownership after input mutation, no-match, output limits, unmatched/empty groups
and invalid ranges. It is registered in the optional feature-unit CMake list.
No build or test was executed for this source delivery.
