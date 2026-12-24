# Native app logging example

This source-only native example feeds caller-owned captured stdout and stderr
text into `cx::app::ProcessLogEvents`. It starts no child process and invokes no
shell. Stdout lines are recorded at info level and stderr lines at error level.
The example also records a source event with a numeric `line` field, then reads
the events retained by `cx::logging::RingSink`.

Run it from the repository workspace with:

```sh
cx run cx-native-app-logging-example
```

The package manifest declares the workspace `cx-app-logging` and `cx-logging`
native dependencies. The example uses only those public APIs and its own
in-memory captured stream strings.
