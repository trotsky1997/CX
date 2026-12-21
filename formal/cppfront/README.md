# Executable semantics and checks for `cx.cpp2/1`

[Language profile](../../docs/cpp2-language.md) · [中文规范](../../docs/cpp2-language.zh.md) · [Native tests](../../tests/cppfront_interop.py)

This development suite keeps the language design, its proof obligations
and a small corpus of executable Cpp2 programs together. It does not run
during normal CX builds. Lean 4.32.2 and the Lean standard library suffice
for the model. The runner uses Python 3 and writes to a private temporary
directory.

## Reproduce the proof

From the root of the CX checkout, with the pinned Lean binary on `PATH`,
run

```sh
python3 -I formal/cppfront/verify.py --proof-only
```

The verifier checks [lean-toolchain](lean-toolchain), compiles each module
with warnings as errors, asks the kernel for each theorem's dependencies,
then evaluates [Cases.lean](Cases.lean). Each generated program is compared
with the checked-in fixture after normalizing Windows line endings. The
result is a JSON object containing the toolchain version, theorem count,
logical dependencies and per-file predictions. The current model has 61
theorems. Its checked dependencies are `propext` and `Quot.sound`.
There are no admitted goals or user-defined axioms.

## Run source and native checks

Use an unpacked CX cppfront extension and matching CX and CXC executables.
The runners accept absolute paths. They use private working directories,
never download the reference compiler and never run invalid source examples.

```sh
python3 -I formal/cppfront/verify.py \
  --cx "$(command -v cx)" --cxc "$(command -v cxc)" \
  --root "$CX_CPPFRONT_ROOT"
```

To compare two independent front ends, set `UPSTREAM_ROOT` to the root
containing an independently built `bin/cppfront` from
[086c43d](https://github.com/hsutter/cppfront/tree/086c43db03c6654d079d8ef57947772789078145).
The CX build always uses the CX fork. The runner explicitly translates the
same sources with upstream in another directory, then compiles its C++
outputs using the **same** CXC, standard, Strict setting, and CX support
headers. This isolates changes in translation and avoids mixing definitions
of template support types in one executable.

```sh
python3 -I formal/cppfront/verify.py \
  --cx "$(command -v cx)" --root "$CX_CPPFRONT_ROOT" \
  --cxc "$(command -v cxc)" --oracle-root "$UPSTREAM_ROOT" \
  --nm "$(command -v nm)" --ar "$(command -v ar)" \
  --strict-cxc "$(command -v cxc)" --require-strict-init
```

* `--strict-cxc` runs the supplied CXC on every independently generated
  test source that upstream accepts. The report separates this second
  compiler check from the expected CX source diagnostics. A missing
  rejection is recorded as `unproven` unless the corresponding gate is on.
* `--require-strict-init` requires the C++ side to reject both first-read
  cases with `CX2007`. `--require-typed-calls` additionally requires both
  alias and both use-after-transfer diagnoses, and needs `--strict-cxc`.
* `--baseline-cxc /path/to/earlier/cxc` records the earlier C++ checks
  separately with exactly the same translated files. This comparison can
  expose both missed errors and rejected legal recoveries.
* `--nm` and `--ar` exercise GNU C++ ELF or GNU COFF symbols and static
  archives. On Windows pass native `.exe` paths. To exercise only mixed
  builds, native linking, ABI failures and diagnostic maps, run
  `tests/cppfront_interop.py` with the corresponding native options and
  `--interop-only`. The proof runner always checks the complete fixture set.
* The [fork's own tests](https://github.com/trotsky1997/cppfront/blob/db1bcd98cbbbf16d2bcbdb74203c893a8a5a6f26/cx-tests/check.py)
  additionally check the original last-use counterexample and the runtime
  output protocol, including throwing construction and a null target.

## What the model establishes

A slot is a declaration identity. A concrete frame maps each slot to
`empty`, `ready` or `consumed`. The abstract frame tracks a set of possible
phases. Joins take unions. A read needs exactly the ready state.
Initialization checks every input before publishing a write. A consumed
object still has a lifetime and may be destroyed or assigned.

| Module | Observable behavior and proof |
| --- | --- |
| [Lifetime](Lifetime.lean) | Defines a source transition by the last update of each slot, and a separate sequential interpretation of lowered checks and writes. `lowering_correct` proves agreement on covered states after successful checking. `exclusive_unique` separates slots in a checked exclusive call. |
| [Graph](Graph.lean) | Checks a finite table of invariants and graph successors. `verify_sound` constructs a certificate. `path_correct` extends agreement and coverage to every finite legal path, including repeated visits. `outputs_ready` checks normal return obligations. |
| [Boundary](Boundary.lean) | Models the tested parameter and return types, actual transfer evidence, reference lifetime origins and a shared C++ signature. `bidirectional` proves agreement with a common signature given two successful checks. Category lemmas distinguish named arguments, explicit moves and forwarding. |
| [Output](Output.lean) | Models a tagged direct or deferred target, successful repeated writes and nested exceptional rollback. `writes_refine_storage` establishes the write simulation. `writes_and_nested_unwind` counts one destruction after any positive number of writes and wrappers on fresh storage. `output_refines_call` connects those writes to the caller's lowered frame. `unwind_preserves_initialization` restores the initialization status on exceptional exit. |
| [Cases](Cases.lean) | Generates the same source text and certificate obligations for 16 examples. Seven require a diagnostic. The other nine must build and run successfully. |

### Counterexamples used in the design

| Candidate rule | Observable counterexample | Adopted rule |
| --- | --- | --- |
| Publish the write before checking its inputs | `weak_admits_self_read` accepts `x = x + 1` on empty storage | Check the right-hand side first, then publish. |
| A single initialized branch is sufficient | `join_rejects_partial` leaves an empty alternative reachable | Check all incoming phases and the normal return obligation. |
| Each parameter position names independent storage | `same_argument_is_not_two_objects` aliases an exclusive and shared argument | Compare declaration identities across arguments. |
| Every rvalue cast transfers ownership | `cast_only_rule_is_too_strong` rejects a read after mere binding | Require evidence of an actual consuming operation and recognize full writes. |
| A final use can always move | `implicit_move_changes_overload` fails to bind `T&` or selects `T&&` | Preserve ordinary lvalue arguments at unresolved C++ boundaries. |
| The first construction changes the active target pointer | `stale_selector_counterexample` attempts to use a different union arm | Select storage from its pointer tag and check its current lifetime separately. |
| Matching linker names establish full interface agreement | `mismatch_hidden_by_name` changes a return type, and `lifetime_not_in_signature` changes the origin of a borrow | Share declarations and check lifetime obligations independently. |

### Evidence boundary

The target interpreter observes safe reads and state updates. Numeric values,
C++ object layout, allocations, string data, arbitrary alias paths, compiler
implementation and actual machine instructions are outside this model.
The graph proof assumes a covered initial frame, valid name resolution,
correct effect summaries and a legal path. It does not prove program
termination. The C++ exception model is a separate abstraction of the
output protocol. The support object and mixed-language tests exercise those
assumptions on real implementations. A native test result is finite evidence
for those particular programs and targets.

## 中文复验说明

Lean 仅供开发者核验。第一条命令验证全部模型和 16 个正式样本，并输出定理数量、
依赖和逐例预测。第二条命令增加真实的 CX 工程编译与运行。第三条再用独立上游
转译器生成另一组 C++，固定 CXC、Strict、标准和运行库头文件，比较符号并交叉链接。
可用 `--baseline-cxc` 记录旧版检查结果，`--require-strict-init` 与
`--require-typed-calls` 分别要求下游初始化和调用检查达到预期。

证明以名称绑定和副作用摘要正确为前提，覆盖控制流证书、语义投影、引用来源、
调用类别和输出回滚。它没有核验整个解析器、编译器、标准库或硬件。
故意违反规则的程序只做检查，不运行。
