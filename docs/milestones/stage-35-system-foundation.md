# S35 · Native system foundation

Current unique stage. Prerequisites: S30 and S34 formal releases. S36+ frozen. Native-first, strict-safe-first, efficiency-first; no foreign frontend, shell fallback or legacy compatibility.
 
- [ ] CXC Native Linux x64 runtime and explicit isolated SDK system component: real bounded filesystem, child process and environment ABI; default SDK selection unchanged; precise unsupported Strict boundaries.
- [ ] CX bounded file/path/resource operations and atomic task-local file transaction, including actual errors and cleanup.
- [ ] CX deterministic explicit task-owned Native child lifecycle: bounded argv/output/status, real wait/reaping, no shell or network.
- [ ] CX explicit bounded environment ownership and child propagation, safe keys/limits/errors; no ambient secret leakage.
- [ ] Independent real dogfood system workload, unit and instrumentation sources, actual filesystem/process resource closure, accurate proof and operation counts.
- [ ] Shared actual Native production compile/install/test; measured draft and raw evidence; paired PRs, releases and milestones only after all four gates.

Implementation, unit and instrumentation source, measured documentation draft, actual dogfood compile and execution all required. No GH Actions, no manual hash verification or unrelated baseline. Use task-owned local paths, controlled sample data, actual resource semantics. Unsupported proof must reject precisely, never silently degrade. Measure real work and avoid redundant compiler invocations. No S36 async/network scope.
