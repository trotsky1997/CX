# CX for Visual Studio Code

This unpublished extension connects Visual Studio Code to the `cx` executable. It starts the stdio language server with `cx protocol serve --kind lsp`, optionally passing the first local workspace folder as `--root` and the explicitly configured `cx.facts` path as `--facts`. The server is started for trusted workspaces containing C++ (`cpp`) or C++2 (`cpp2`) documents, and can also be controlled with **CX: Start Language Server** and **CX: Stop Language Server**.

Set `cx.executable` to the executable path or command name if `cx` is not on the extension host's PATH. The extension does not launch the language server in an untrusted workspace. No additional compiler behavior or language semantics are introduced by this integration; diagnostics and other language features depend on the capabilities implemented by the `cx` LSP endpoint.

## Debug adapter bridge

Choose the `cx` debugger type for a launch configuration. Set `cx.debugBackend` or the configuration's `backend` field to the backend name accepted by the local `cx dap` command. An optional `cx.debugAdapter` setting or per-launch `adapter` field is passed as `--adapter`. The extension launches `cx dap --backend <backend> [--adapter <adapter>]` as a process. Launch properties such as `program`, `cwd`, and `args` remain user-provided configuration for the DAP client; this extension does not invent a process ID, debugger variables, or backend-specific mappings. The configured `cx` executable and backend must support this command-line interface.

## Development commands

The extension contributes **CX: Build Extension**, **CX: Check Extension**, **CX: Run Extension Script**, and **CX: Run Extension Tests** commands. They invoke the corresponding npm scripts through VS Code `ProcessExecution`, without a shell command string. The scripts compile TypeScript, type-check, open an extension development host, and run Node's test runner, respectively.

For the underlying LSP integration model, see the [Visual Studio Code Language Server Extension Guide](https://code.visualstudio.com/api/language-extensions/language-server-extension-guide).
