# S38 · Native logging and test foundation

Current unique stage. Dependencies S30, S34. S39+ frozen. Native-first, strict-safe-first, efficiency-first.
- [ ] CXC Native direct fixed storage proof for actual new log/test storage; precise unsafe/unsupported negatives. Reuse actual compiler unless required.
- [ ] CX bounded structured logger, explicit owned records/sinks, deterministic sequence, field limits, control escaping and no ambient secret capture.
- [ ] CX bounded test registration, explicit case IDs and assertions, deterministic execution, owned isolated case state, accurate pass/fail/skip or supported statuses.
- [ ] CX bounded deterministic report and diagnostics, safe encoding, honest actual results/work, transactional output and overflow/error rejection.
- [ ] Independent actual Native registered test workload and log/report production, measure physical resources, work/bytes, failures and isolation; precise Strict scope.
- [ ] Shared actual Native dogfood compile/test; measured drafts/raw evidence; paired PRs, prereleases and milestones only after all four gates.

New explicit Native header paths, do not break existing required product dependencies or use them as fake Native fallback. No arbitrary shell/external processes, unbounded logging or report work, invented outcomes. Source/unit/real instrumentation/draft before concentrated tests. No GH Actions, manual hashes, cross review, unrelated baselines or S39.
