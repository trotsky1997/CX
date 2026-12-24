# CXDBG Workbench owned local session

The native cxdbg-gpui-workbench now connects an actual LocalDebugSession to
the existing CXDBG Engine. The host creates a factory for make_local_engine;
the factory and Engine::launch are invoked only by an explicit Start/F5
action. Merely opening material or configuring the launch does not run it.
Each session owns the single child its Engine launches, on the normal UI
thread. CLI and DAP retain their separate existing entry points.

    cxdbg-gpui-workbench <workspace-root> <program-relative> [symbols-relative] [-- program-args...]

The existing confined material loader consumes the selected local program.
The native host configures that same canonical program, the selected root as
working directory, the explicit argv after -- and stop_on_entry=true.
An embedding host can instead provide a bounded absolute-local LaunchOptions
and injected Engine factory through WorkbenchState::set_debug_session.
Configuration is owning, rejects malformed path/argv/environment text and
cannot replace an active owned session. Actual executable/runtime capability
errors are reported by the existing native Engine at Start.

The normal control bar, Debug menu and command palette invoke Start, Pause,
Continue and Stop through the same consumer. F5 starts a ready session or
continues a stopped session, F6 requests pause and Shift+F5 requests stop.
Toolbar availability follows the actual session state. Continue selects only
a thread returned by the owned Engine, preferring its last reported stopped
thread. No PID, attachment or arbitrary address is accepted by these controls.

Pause and Stop preserve the difference between request acceptance and a real
stop/exit. A successful Engine::pause can leave the state Running with
"pause requested"; the real stopped event clears that pending request.
Termination can similarly remain pending until native exit. PID/state/thread
data comes from Engine, and exit code is populated only by an exited event.
An engine state change without the corresponding exit-code event is shown as
an error with the exit code unreported.

The native window loop calls zero-wait Engine::poll on the same session/UI
thread and explicitly notifies the Workbench when material changes. The
Session Dock table displays actual state/PID, last stopped thread, exit code,
all-thread control capability, output channel and omission/error information.
Program Output is a real read-only TextEditor using the existing scrolling,
selection, clipboard and AX routes. It combines output events in their actual
delivery order; bounded retained event records also preserve their channels.

The model retains at most 256 KiB of output and 256 events by default.
Omissions are counted, UTF-8 output is trimmed on scalar boundaries, and
individual event text is bounded with an explicit truncation marker.
These are display-retention limits rather than claims of complete process
output retention. Closing the native window requests termination of its
owned active child. Existing Engine destruction remains the ownership cleanup
path, on that same thread.

This first live stage uses the Engine's actual native capabilities and
errors. It does not add attach, source breakpoints, arbitrary memory reads,
live expressions, remote targets or source-step promises. Main-image,
exception or stack capabilities remain available on their existing Engine
interfaces for later explicit UI consumers.

src/cxdbg_gpui_session.hpp/.cpp is registered in the actual workbench-view
library. cxdbg-gpui-session unit source injects the real Engine interface with
an owning fixture: configure/start, argv/env forwarding, pending pause/stop,
reported PID/thread/exit/output, restart, absent-event failures, bounded UTF-8
retention and actual View control/key/AX paths. The fixture never starts an
OS process. No build, tests, target process or debugger execution was performed
while implementing this source.
