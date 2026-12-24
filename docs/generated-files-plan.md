# Native generated file plans

`generator_plan(root, specification)` converts a declarative JSON action list into a typed `cx-generated-plan/1` graph. It describes actions only; it never starts a process. A caller must explicitly authorize tool execution with `--allow-tools` in the runner integration.

Each action requires `id`, `program`, `arguments`, `directory`, `inputs`, `outputs`, and `dependsOn`. `program` and every argument are passed as distinct values; strings are never parsed as shell commands. `depfile` is optional. `environment` is an optional object of string values.

All directory, input, output, and depfile paths are relative to `root`. Absolute paths and paths that normalize above the root are rejected. Action IDs and output paths must be unique, dependencies must refer to existing IDs, and dependency cycles are rejected. Output order is deterministic: stable traversal in specification order with dependencies emitted first. Each planned action retains its source array index for provenance.

Limits are 256 actions, 4,096 strings per action list, 8,192 total inputs, 4,096 total outputs, and 128 environment entries per action. Control characters in command fields and paths are rejected. The planner does not inspect the filesystem, compute hashes, execute commands, issue receipts, or imply approval. The returned root and relative paths are for downstream integration to resolve beneath the same declared root; this planner does not canonicalize symlinks or prove filesystem containment.