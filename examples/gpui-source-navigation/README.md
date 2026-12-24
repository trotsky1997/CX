# Source navigation

cx-gpui-source-navigation-example uses the normal NavigableTextEditorView
composition, not a command-only model. Ctrl+G opens the retained line query;
line:column moves the real editor selection, reveals its caret and returns
input focus. The same view also hosts the existing literal Find bar.

Line and column are one-based. Columns count supported Core grapheme clusters;
tabs and emoji clusters each occupy one navigation column. They are separate
from a debugger target's recorded byte, UTF-16 or display-column metadata.
No source path is opened by these controls.

The example draws actual headless Scene frames and dispatches normal input
and typed actions. Its source was written without compilation or execution.
