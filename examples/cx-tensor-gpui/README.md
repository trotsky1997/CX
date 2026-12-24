# CX Tensor workbench

Use **Activation** to cycle among Sigmoid, SiLU, GELU, Tanh and ReLU before computing. The table and owning model metadata retain the operation used for the displayed result.

This example opens the ordinary native GPUI window and renderer. It uses the
same owning Workbench View in both the native application and the headless
example. The headless path draws a Scene and produces an accessibility snapshot;
it does not open a window.

From a CX workspace, the native entry is:

    cx run -p cx-tensor-gpui-example

The CMake native target is cx-tensor-gpui-example with CX_ENABLE_GPUI=ON.
The separate cx-tensor-gpui-headless target needs no native window backend. The workspace also provides `cx run -p cx-tensor-gpui-headless` and the `cx-tensor-gpui-workbench-tests` native test package.
These entries and source tests are registered; they have not been built or run
as part of this source-writing task.

Enter a rectangular matrix of finite F32 numbers, separated by spaces or tabs,
with one row per line. Blank lines are ignored. Limits are 64 KiB, 256 rows,
16 columns and 4096 values. Compute, Ctrl+Enter or F5 starts CPU sigmoid on an
owning worker. Cancel or Shift+F5 requests cancellation. The worker checks
cancellation before and after the bounded tensor operation; it does not
interrupt an activation instruction in progress. Edits made while computing
prevent a stale result from replacing the table. The last successful result
stays visible when a new input fails.

The result table owns its cells. Input/output metadata comes from the actual
owning CPU tensors and is encoded with cx-model's explicit field descriptors.
The declared tensor device remains cpu. No tensor view crosses the worker
boundary. Focus, selection and scrolling use the normal TextEditorElement and
DataTableElement paths; clipboard access happens through explicit editor copy
and paste actions. An embedded AssetPack manifest resolves the displayed image
into an owning image lease.

WindowSession holds the real View callbacks rather than a second element
tree. It drains a bounded number of owner Dispatcher tasks, translates platform
events, draws the settled frame and submits it to the native Renderer. Owning
AX snapshots are maintained with AccessibilityUpdates. Windows publishes them
through the existing Window native accessibility provider. Linux retains the
same snapshots; a Linux native AX provider is not supplied here.

## Explicit local notification input

Local IPC is disabled until an endpoint is supplied:

    cx run -p cx-tensor-gpui-example -- --ipc-pipe chosen-local-name
    cx run -p cx-tensor-gpui-example -- --ipc-socket /absolute/chosen/socket

Choose the transport supported by the host. Receive local notification opens
only this selected endpoint, uses the existing same-user connection policy and
reads one CXIP notification frame. Connecting and receiving each have a
two-second bound. Payloads are limited to 64 KiB. Closing the peer or receiving
a different channel is reported in the UI. A later click may make another
connection; the application does not reconnect in the background.

The notification payload is a UTF-8 cx-model JSON object:

    {"kind":"cx.gpui.edits/1","version":2,"edits":[{"begin":0,"end":2,"newText":"-8"}]}

Use the document version shown in the window, not a fixed version from this
example. Offsets describe half-open UTF-8 byte ranges in the current input.
There must be 1..128 edits. The payload is retained as a pending owning object.
Apply received edits is an explicit action and rejects stale document versions,
invalid UTF-8 boundaries, overlapping edits, read-only/composition state and
size-limit failures. Applying a batch records one undo transaction and retains
the pre-edit selection. Focus and scroll changes do not change the content
version. Successful edits, undo and redo do.

The example does not read a filesystem path, launch a program or run a command
from a notification. File names and arbitrary instructions are not part of this
payload. Received document text is not added to the logger.

The application owns a bounded RingSink and its Logger; GPUI installs no global
logging sink. Operational records include job IDs, input byte counts and result
dimensions. The visible log uses VariableRowListModel with stable event IDs,
clipping, variable row heights and normal keyboard/wheel selection.

## Public pieces used

- cx/gpui/window_session.hpp: borrowed View bridge and native frame lifecycle.
- cx/gpui_async.hpp / CX::GPUIAsync / cx-gpui-async: cancel-aware owner updates.
- cx/gpui_ipc.hpp / CX::GPUIIPC / cx-gpui-ipc: bounded delivery from an explicitly
  supplied MessageStream into owner State.
- cx/gpui_logging.hpp / CX::GPUILogging / cx-gpui-logging: caller-owned logging.
- cx/tensor_model.hpp / CX::TensorModel / cx-tensor-model: metadata-only owning
  descriptors and cx-model JSON encoding/decoding.
- cx/gpui/text_document_edits.hpp: atomic versioned byte/line edits and history.

Session, View, image store, Dispatcher and controller remain on their documented
owners. The controller stops delivery and joins its workers before View/State
or Dispatcher destruction. The native session is destroyed before its borrowed
View or resource store.
