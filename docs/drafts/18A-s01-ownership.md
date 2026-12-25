# 18A — Stage 01 Core ownership, Result and independent consumption

Scope: 18.2, the shared ownership/borrow/allocator subcontracts of 18.3, and the CoreBase slice of 18.1. Pure scalar numeric contracts are included below. This stage does not implement specific containers, matrix/text/regex, filesystem, model, Test, CLI/config, or Strict/Lean proof.

### 18.2 public diagnostics and allocation failure

Use `format_public_into(span)` for public-facing errors. This allocation-free projection exposes fixed Core error codes, enum-derived operation IDs and partial/committed/rolled-back statuses, plus cause and child error identities. It discards all caller-provided strings (including path, operation overrides and field keys), context values and field values. `format_tree()` remains a detailed local diagnostic and must not be used as public output for untrusted records. The span method writes only the available prefix, reports full required bytes, and appends no terminator.

Core `Result` describes recoverable domain errors, not a general catch-all for exceptions. Owning standard container operations can throw `std::bad_alloc` with source objects retained. The public error projection is still available without allocation. See [C++ allocation errors](https://eel.is/c++draft/alloc.errors) and [expected](https://eel.is/c++draft/expected). The independent observer uses a rejecting resource only in its own executable; it induces one actual failed Buffer copy, verifies the source bytes remain owned, and generates the partial-side-effect/cause/child diagnostic under continued allocation rejection. It compares redaction and bounded output while proving the allocation count stays unchanged. Build and run the source-target closure with `cmake -S tests/core_base_contracts -B <build>`, `cmake --build <build> -j1` and `ctest --test-dir <build> -V`.

### Diagnostic owner and view validity

Diagnostic reports and cause chains own their strings and children. Borrowing paths, fields, causes, child lists, iterators and referenced error/context objects requires an lvalue owner. The accumulator only sorts and returns its entry range on a live mutable lvalue. Mutating a report or accumulator may invalidate its previously acquired views; copy a path string or construct an owning ErrorCauseChain before relinquishing the owner. Enum-derived codes remain fixed string literals. The C++ source fixture tests lvalue availability and rejects rvalue or const-rvalue borrowing in template requirements, then observes an actual surviving owning chain and a copied path after source destruction/clear. It does not claim Strict checking of coroutine suspension.

Host verification: Core C++23 production archive rebuilt and **8/8 passed**; the borrow fixture retained two owning causes and the first path after accumulator clear. Full 18.3 Strict/coroutine and allocation/collections requirements are not closed by this test alone.

The same independent borrow fixture also compiled, linked and executed with the newly built CXC Hosted C++29 using the production ErrorReport and ErrorCauseChain translation units. Output: owned_causes=2 temporary_borrow_rejected=1 retained_path=first.


### Buffer resource ownership

Buffer now uses a single polymorphic allocator. Pass a live `std::pmr::memory_resource&` to its constructor, `copy` or `with_size`; the omitted argument selects the ordinary new/delete resource. The resource is borrowed and must outlive all buffers allocating through it. Clone and valid copy_slice normally inherit the source resource; `clone(other_resource)` explicitly moves the new allocation domain, not the original data. Moving a Buffer adopts its storage and allocation resource, including move assignment between unequal resources. It discards the destination's old allocation and does not allocate or copy the source bytes. The moved-from buffer is empty and can be reused while its borrowed resource lives. Existing spans are invalid after release or reallocation.

Allocation errors propagate rather than silently falling back. The independent two-resource ledger measures actual allocate/deallocate callbacks, pointer identity across a move with both resources rejecting allocation, an invalid slice that never invokes the allocator, one real rejected clone with original bytes retained, cross-resource independent copies and zero live bytes after destruction. The earlier allocation/diagnostic trace uses the actual selected resource rather than a global allocator replacement.

### 当前 CX 包的真实独立消费者（阶段 01 草稿）

用 `tests/current_toolchain_smoke_cli.py --cx <新CX> --cxc <新Hosted-CXC> --sdk <完整SDK> --out <新工作目录> --core-source . --exec-trace`。测试复制正式 `packages/cx-core/cx.toml` 与相同源码进隔离 workspace；首先用 `cx build -p cx-core` 建静态包，然后以独立应用的 `cx-core = "workspace"` 依赖编译 `import cx.core;`。应用实际调用新 `try_shr(168u, 2)` 得 42、除零返回失败；将失败交给新 `ErrorReport::format_public_into`，验证输出非空、没有私有消息。公共状态名称与报告实现均由已链接的库提供。Linux 可采集编译/链接时实际 execve 的新驱动路径。此项只覆盖 Core 的这一个真实消费面，不证明其他包、发布版或所有 API。

同一消费者还验证 `Buffer::with_size(8, resource)` 使用指定 PMR，并且 `clone(target)` 拷贝到不同资源。要单独覆盖公开安装面，运行 `python3 tests/core_current_prefix_cli.py --source . --cxc /path/to/new/cxc --cmake /path/to/cmake --out /path/to/results`（Linux GNU Hosted + Ninja）。仅构建真实 cxcore，安装正式 CXCoreBase component，通过独立工程的 find_package(CXCoreBase) + CX::Core 运行；另使用同一个安装目录的 core.cppm 与静态归档进行独立 module import/链接。源码 include 和本机之前已安装的包不代替此证据。

实际运行：Linux/WSL 新 Hosted CXC + 独立公共 CXCoreBase 前缀，10 步全部通过；Header 与 named module 的输出一致，包含 PMR Buffer、checked shift、first error redaction。此收据不代替新版 CX 自身 workspace 入口。


Acceptance evidence: GNU14 C++23 Core source archive, 18/18 CTests in the actual complete dependent suite (includes pre-existing IO/text integration checks, no new text implementation). CXC Hosted29 actual borrow and PMR resource traces passed. Independent CoreBase installation and named import ran from an isolated prefix using the newly built Hosted CXC: 10 steps; both programs printed `cx.core consumer: 42 / committed / redacted / owned`. New CX workspace entry point and stage release are not asserted here.

## Pure scalar numeric contract

### S01 pure scalar checked/bounded numeric acceptance
The ordinary production Core header and named module expose checked right shift and bounded remainder/left/right shift through the same three arithmetic policies as checked add/sub/mul/div. A count is checked against the declared type width; negative signed operands and invalid counts return typed invalid_shift. A quotient that cannot be represented is rejected even when the requested operation is remainder. A left shift's representable overflow follows its selected policy, and successful values outside a narrower bound follow report/preserve/saturate. The existing policy unit and independent wide arithmetic reference were compiled/linked/run with GNU C++23 and rebuilt Hosted CXC C++29; the shift model also compiled/ran via fresh cx.core module import.

The arithmetic/shift models covered 65,536 operand pairs each for signed and unsigned narrow integers, the four bounded arithmetic operations, cross-signed casts from all signed/unsigned 16-bit values to both 8-bit types, and separate shift/remainder policies and 64-bit endpoints. Observed in each ordinary header or actual named-module consumer: 655,360 checked arithmetic outcomes, 995,328 bounded policy outcomes, 262,144 casts; independent shift/remainder model each 86,784 remainder and 17,798 shift outcomes plus 64-bit boundary controls. All actual programs passed. The S01 release fixture retains the independent scalar oracle and intentionally drops the S02 indexing/collection phase and its output counter. The exact trimmed release test source was extracted from this patch and independently compiled, linked and executed using GNU C++23 and rebuilt CXC Hosted C++29; both exited zero and reported raw=655360 policy=995328 casts=262144. Its scalar portion had also passed the prior real named-module consumer in the original broader fixture; that is not a new module run of the trimmed file. Lean and Strict S30 validation are not claimed. References: [C++ checked shift requirements](https://eel.is/c++draft/expr.shift) and [multiplicative expressions](https://eel.is/c++draft/expr.mul).


## Exact combined Stage 01 replay

CX Stage 01 exact combined source replay
Applied CX-S01-complete-core.patch to an independent export of the milestone base.
GNU C++23, real CoreBase source archive: 8/8 S01-only CTests passed.
Resource ledger: origin_alloc=2 target_alloc=2 rejected=1 live_after_destroy=0.
New Hosted CXC GNU backend: rebuilt all seven production Core translation units; installed only CXCoreBase component.
Independent outside-prefix CMake find_package and linked installed named interface both actually ran:
cx.core consumer: 42 / committed / redacted / owned
Pure scalar source: 3 executables (policy, scalar oracle, shift model) compiled/linked/run on GNU C++23 and new Hosted CXC C++29, 6/6 exits zero.
Oracle (each compiler): raw=655360 policy=995328 casts=262144.
Shift model (each compiler): remainder=86784 shift=17798 64-bit endpoints=passed.
No future-stage implementations, full SDK, Windows, Strict/Lean or new-CX workspace dogfood claims. The stage fixture does not claim subsequent-stage work.

