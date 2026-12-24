# GPUI local IPC status display

This example sends one typed `Status` JSON payload in a bounded CXIP frame over the named local endpoint `cx-gpui-ipc-status`, receives it with `MessageStream::receive_for`, then displays the decoded fields in its own GPUI window. It does not connect to another application or use a remote network.

Build and launch it with the workspace's native example workflow for `gpui-ipc`. The server role publishes the sample status and closes its stream; the client role consumes the frame with a finite timeout. Close the GPUI window to exit.