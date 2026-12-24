# Searchable GPUI text editor

The headless cx-gpui-text-find-example composes the normal TextEditorElement
and FindBarElement through SearchableTextEditorView. It draws actual Scene
frames, routes Ctrl+F into the retained query field, finds literal text,
selects the next document match with Enter and returns focus with Escape.
No native window or implicit file loading is required.

Use TextEditorFindState with an existing shared TextEditorState to add the
same UI to an editor or read-only source preview. A host binds FindOpen and
FindNext to its chosen keys, explicitly notifies through normal Context
listeners, and uses text_find_accessibility_action for AX query changes.

The implementation and example sources were written without building or
executing them in this session.
