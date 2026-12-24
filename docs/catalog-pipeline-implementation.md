# Upstream Catalog Pipeline (`catalog_pipeline`)

Implementation notes for Roadmap 01.21 (`src/catalog_pipeline.cpp`).

## Public Interface

Declared in `src/catalog_flow.hpp`:

```cpp
using PipelineAction = std::function<Json(const Json&)>;
Json catalog_pipeline(const Path& state_file, const Json& steps, const PipelineAction& action);
```

## Step Descriptor Schema & Validation

`steps` must be a JSON array of step objects. Each step supports only:

- `id` (required): non-empty, non-blank unique string.
- `operation` (required): whitelisted string in `{"sync", "import", "index", "publish", "update"}`.
- `dependsOn` (optional): array of unique, non-empty step IDs within `steps` (no self-dependencies).
- `request` (optional): JSON object (defaults to `{}` when passed to `PipelineAction`).
- `maxRetries` (optional): integer in `0..4` (defaults to `0`).

Validation errors and invalid/corrupt state files fail via `cx::fail(code, message)` using string error codes.

## Deterministic Execution & Bounded Retries

- Uses Kahn's topological sort ordered by ready step declaration index to produce a deterministic DAG execution order and reject cycles (`catalog.pipeline.cycle_detected`).
- Executes sequentially in the caller thread with no subprocesses, shell calls, or concurrency.
- Each ready step receives `{id, operation, request, dependsOn, dependencies, attempt, maxRetries}` in `PipelineAction`, where `dependencies` maps each dependency ID to its completed `result`.
- Each failed action (exception or failure payload such as `ok: false`, `success: false`, `status: "failed"|"error"`, or non-empty `error`) retries up to `maxRetries` times (at most `1 + maxRetries` attempts).
- Independent DAG branches continue executing even if an unrelated branch fails; steps depending on a failed or blocked step are marked `blocked`.

## Atomic State Persistence & Resume Identity

- Local state (`format: "cx-upstream-catalog-pipeline/1"`) is committed atomically after every completed or failed action attempt (and on final completion/failure) by writing a sibling `.tmp` file, flushing, closing, and renaming via `std::filesystem::rename`.
- Resume matches steps strictly by **explicit step descriptor identity** using `nlohmann::json` structured equality (`saved["descriptor"] == step.explicit_descriptor`) without calling any hash utilities.
- A previously `completed` step is resumed (`resumed: true`) only if its explicit descriptor matches identically and all steps in its `dependsOn` list were also resumed.
- Prior attempt failures and partial source coverage (`coverage` summary with `partial`, `sources`, `failedSources`, and `byStep`) are retained in both `state_file` and the returned JSON snapshot.

## Limitations & Verification Status

- Delivered uncompiled and untested by the source author; build, link, and test execution are handled by the parent.
- Assumes `state_file` is managed by a single sequential caller (no cross-process file locking).
