# Local installed CPS example

`cx.toml` declares a local CPS dependency on the header-only Demo component. Its
descriptor references Bar through an actual CPS requirement and component edge.
Both installed include directories and the selected Debug definition are needed
by `main.cpp` to return success.

The `installed` tree contains descriptors and source headers. It contains no fake
archive, import library or executable. Ordinary `cx build`, `cx check` and
`cx run` use the same installed dependency node and backend arguments described
in `../../docs/cps-installed-dependencies.md`.

These are source examples. They have not been compiled or executed in this task.
