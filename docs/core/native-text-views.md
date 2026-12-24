# Core text streams and bounded views

The normal `<cx/core.hpp>` and `cx.core` module expose three additional APIs.
They use the existing Core text, result and source-position types. The compiled
parts are in the existing `CX::Core` / `cx-core` package; no file or network
dependency is added to the foundation.

`Utf16Stream` decodes explicit little- or big-endian UTF-16 byte chunks into
owning UTF-8 `Text` results. A split byte or high surrogate remains in the
decoder until the next feed; each successful feed returns its newly decoded
text. `finish` reports a truncated unit/pair at its original stream byte offset.
Invalid sequences, output-limit failures and feeding a closed stream retain
their concrete error categories. Returned chunks own their bytes independently
of the input and decoder. Allocation behavior follows the existing owning Core
text/container APIs.

`TextLineMap` owns a `SourceLineIndex`. It maps UTF-8 byte offsets to zero-based
UTF-16 line/character positions, retains the existing CRLF and scalar-boundary
rules, copies selected ranges into owning `Text`, and returns a new map after
replacement. UTF-8 range extraction can include a CR or LF byte independently;
line/character positions retain their stricter terminator rules. Borrowed text
and line views require a surviving lvalue map. The original map survives an
owning replacement unchanged.

`BoundedMatrixView<T>::make` and `make_bounded_matrix_view(span, ...)` create a
borrowed two-dimensional view only when its checked last element fits the
provided span. Element strides can describe padding, transposition or aliasing;
there is no uniqueness claim. Index access returns a checked reference,
subviews retain the borrowed backing storage, and zero dimensions have no
accessible elements. Rvalue owning ranges do not implicitly become a matrix
source; the backing owner must outlive all views.

Component source units are `tests/core_utf16_stream.cpp`,
`core_text_line_map.cpp` and `core_bounded_matrix_view.cpp`. The existing optional
feature-unit CMake target list includes them. Only implementation/configuration
and test source were written; no configure, build or test was run.
