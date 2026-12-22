# Development hub

`tools/dev_hub.py` is a Python standard-library maintainer tool. It schedules
explicit jobs in isolated checkouts; it is not required by installed CX programs.
Each operational call returns one `cx.dev-hub/1` JSON object and a nonzero exit
code on error. `status`, `events`, and `enqueue` do not wait for jobs.

```text
python -I tools/dev_hub.py --state-dir STATE init --config CONFIG.json
python -I tools/dev_hub.py --state-dir STATE enqueue --file SPEC.json
python -I tools/dev_hub.py --state-dir STATE start
python -I tools/dev_hub.py --state-dir STATE status
python -I tools/dev_hub.py --state-dir STATE events --after 0
python -I tools/dev_hub.py --state-dir STATE review JOB --decision accept --reason "Reviewed artifacts"
python -I tools/dev_hub.py --state-dir STATE stop
```

Configuration contains `global_limit` (default 4), optional `git_executable`, and
`providers`: each entry has an absolute native `executable`, `model`, and `limit`.
Provider ceilings are 16 `codex-luna`, 16 `agy-hydrogen`, 4 `agy-neon`, and 4
`direct`. Limits may be reduced. Agent adapters supply fixed governed argument
arrays; they do not change user configuration. Direct jobs are trusted automation
commands, not a shell-string or agent-policy escape mechanism.

A small direct specification is:

```json
{
  "id": "check-library",
  "provider": "direct",
  "cwd": "/absolute/isolated-checkout",
  "worktree": "/absolute/isolated-checkout",
  "argv": ["/absolute/python", "-I", "tests/check.py"],
  "artifacts": ["result.json"],
  "priority": 10,
  "dependencies": [],
  "roadmap_tags": ["18.5"]
}
```

Agent specifications replace `argv` with `prompt` or an absolute `prompt_file`;
their executable comes from configuration. Prompts are snapshotted on enqueue.
AGY prompts are limited to 8192 UTF-8 bytes. Optional fields include `title`,
`description`, absolute `resources`, `input_hashes`, `source_revision`, and
`protected`. A source revision requires an explicit native Git executable.
Artifacts must be in claimed roots or `{scratch}/...`; argv may use `{scratch}`
and `{run_dir}`. Working directories must belong to the declared actual Git root.

Tasks move through `queued`, `starting`, `running`, `candidate`, and a reviewed
`accepted` or `rejected` outcome; failures can be `failed` or `blocked`. Explicit
dependencies must already exist and be **accepted** before dispatch. Roadmap tags
are labels, not implicit dependencies. Larger priority runs first when capacity
and canonical checkout/resource claims permit. Parent/subdirectory or alias claims
cannot run concurrently. Candidate claims remain held until review.

SQLite WAL holds durable reservations, claims, events, and receipt digests. A
detached runner owns each child, with a nonce, per-run lock, and launch-once marker.
Success requires exit zero and every declared artifact. Agent success additionally
requires a structured final response with no denied actions; quiet direct commands
may succeed. Acceptance rechecks the original full receipt and artifact/log hashes.
It does not merge or publish code. Accepted and rejected outcomes are immutable.

`stop` pauses dispatch while running children finish. `shutdown` also requests
daemon exit, without terminating runners. `start` resumes; `tick` performs one
finite reconciliation/dispatch pass. Lost ownership or ambiguous completion is
blocked and protected, never silently relaunched. Investigate such runs manually;
there is no automatic retry or stored-PID killing. Providers must own their child
processes; the hub is not a general process sandbox or cancellation service.

Runs retain `manifest.json`, `prompt.txt`, `launch.json`, `heartbeat.json`,
`receipt.json`, stdout/stderr logs, and an owner marker under `STATE/runs/RUN`.
Only `scratch` is eligible for the separate GC policy. With `dev_hub_gc.py`
installed beside the engine, `gc plan` returns a plan under `gc`, and
`gc apply FILE` accepts that raw plan or the complete plan response. Planning does
not delete files; application holds the run-state lock and rechecks current runs.
Automatic GC is a subsequent integration step. Initialization preserves existing
`STATE/projects` caches. The independent projects and local web tools can consume
the JSON CLI without requiring an agent job to finish.

Run `python -I tests/dev_hub.py` for small owned subprocess, receipt, dependency,
capacity, recovery, protocol, and daemon-contention controls. Tests retain their
temporary evidence and never start agent providers or compile CX.
