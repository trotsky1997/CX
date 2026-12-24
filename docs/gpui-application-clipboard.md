# GPUI application clipboard

TextClipboard is the shared owning callback pair used by TextField and
TextEditor. TextEditorClipboard remains an alias for existing hosts.
set_clipboard installs callbacks without reading or writing data. A host can
use an injected provider or native_text_clipboard(window.native()) while that
window remains alive. text_editor_clipboard retains its compatibility entry.

TextField now handles explicit Ctrl/Super+C, X and V through that provider.
Copy retains owned selected bytes; cut changes the field only after the
write succeeds. Paste passes the configured byte limit to the provider and
retains the normal UTF-8, single-line and final edited-size constraints.
Provider errors leave the draft and selection intact and are exposed by
last_error. TextFieldElement notifies its existing edit callback on accepted
cut/paste. Find, Go to Line and command palette surface provider failures in
their existing query error/status paths.

CXDBG WorkbenchState::set_clipboard binds the same explicit host service to
the read-only source editor, Find, line query and command query. The normal
native workbench executable installs the Window provider. Source Ctrl+C
copies the actual editor selection; read-only paste does not call the read
provider. Source copy failures reach the existing application status/toast.

In the recorded-line table, Ctrl+C copies the selected original material as
UTF-8 JSON. Ctrl+Shift+C copies its recorded source:line[:column] location.
The Edit menu and command palette use the same CopyRecordedLine and
CopyRecordedLocation actions. Those locations remain opaque recorded data;
copying does not open paths or assert a debugger column mapping. Payloads
are bounded to 1 MiB, reject invalid textual metadata, and carry the actual
offset/length/address-kind values. selected_text also supplies an owning
payload for embedding hosts without accessing any clipboard. Missing
providers/selection and failed writes return a real error, including the
application status if its toast queue is full.

The X11 Window event loop now calls the existing clipboard request/ownership
handler and removes owner storage during destruction. UTF8_STRING requests
receive the retained UTF-8. XA_STRING is advertised and answered only when
the text is representable as Latin-1; it receives Latin-1 bytes. Reads of
this process's own selection use its owned data without waiting for its own
event loop to answer a request. Other reads retain the finite existing
UTF8_STRING request and byte limit. Malformed text and unsupported INCR are
reported, and writes exceeding the server's direct request size are rejected.
There is no clipboard polling or background history.

gpui-text-field-clipboard unit source uses an injected provider and normal
View input for copy/cut/paste, errors, bounds, edits and focus. CXDBG's source
unit consumes real table/source/query actions with a provider. The optional
Linux gpui-x11-clipboard fixture constructs its own request window and routes
real selection requests through Window.poll; it skips with code 77 when a
display cannot be opened. The fixture writes only when explicitly executed.
No build, test, native program or system clipboard operation was executed
while writing this feature.
