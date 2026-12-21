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
logical dependencies and per-file predictions. The current model has 92
theorems. Its checked dependencies are `propext` and `Quot.sound`.
There are no admitted goals or user-defined axioms.

## Run source and native checks

Use matching CX and complete host CXC SDK builds. Set `CXC_ROOT` to that
SDK's absolute directory; its built-in frontend and support headers are
validated with the main CXC inventory. No separate frontend installation is
used. The commands below select the driver from this same SDK.
The runners accept absolute paths. They use private working directories,
never download the reference compiler and never run invalid source examples.

```sh
python3 -I formal/cppfront/verify.py \
  --cx "$(command -v cx)" --cxc "$CXC_ROOT/bin/cxc" \
  --root "$CXC_ROOT"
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
  --cx "$(command -v cx)" --root "$CXC_ROOT" \
  --cxc "$CXC_ROOT/bin/cxc" --oracle-root "$UPSTREAM_ROOT" \
  --nm "$(command -v nm)" --ar "$(command -v ar)" \
  --strict-cxc "$CXC_ROOT/bin/cxc" --require-strict-init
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
* The [fork's own tests](https://github.com/trotsky1997/cppfront/blob/3370abdc74383f97324197359d2541316ac19381/cx-tests/check.py)
  additionally check the original last-use counterexample and the runtime
  output protocol, including throwing construction and a null target.

## Ownership and exception checks

The [ownership runner](../../tests/cppfront_ownership.py) first builds the
[shared C++ and Cpp2 project](../../tests/cppfront_fixtures/ownership)
with the complete CXC SDK selected by `--root`. It runs the program and a Cpp2
test, then checks eight independent negative translation units. The runner
requires both the expected CXC diagnostic and the source line, including
the Cpp2 mapping for generated C++. It requires a CXC build with the
typed call checks. An earlier CXC can misdiagnose a by-value transfer
of a move-only parameter as another read in that same call.

```sh
python3 -I tests/cppfront_ownership.py \
  --cx "$(command -v cx)" --root "$CXC_ROOT"
```

The locked CXC SDK includes the frontend exception checks. The following command
compares both source suites to the Lean predictions and executes the
accepted functions across a C++ translation-unit boundary.

```sh
python3 -I formal/cppfront/verify.py \
  --cx "$(command -v cx)" --cxc "$CXC_ROOT/bin/cxc" \
  --root "$CXC_ROOT"
```

On Windows the ownership suite also runs independently.

```powershell
$env:CXC_ROOT = (Resolve-Path C:\path\to\cxc-sdk).Path
$env:CX_CXC = Join-Path $env:CXC_ROOT "bin/cxc.exe"
python -I tests/cppfront_ownership.py `
  --cx (Get-Command cx.exe).Source `
  --root $env:CXC_ROOT
```

Use `--exit-root` to compare the CXC SDK in `--root` to another
complete trusted CXC SDK for these nine cases. Only the latter must agree with every
exit prediction when comparing different versions. By default the pinned
built-in frontend must match all nine. Five accepted functions run from C++ under
all four combinations of two Boolean inputs. The tests distinguish ordinary
returns, a Cpp2 throw of 42, a C++ throw of 77 during a by-value call, and a
fresh assignment after a catch. The remaining four cases must fail before
C++ emission with `CX2002`.

At the original fork revision `db1bcd98cb`, the positive cases
`throw_true`, `throw_false`, `throw_nested` and `catch_exit` were rejected.
The same revision emitted C++ for `call_before_reset`. CXC Strict then
rejected the read on the continuation after the handler. The diagnostic
moved to the source checker in the flow revision.

## Module checks

Build the [mixed relay project](../../tests/cppfront_fixtures/modules) with
the active Strict compiler and the matching CX fork.

```sh
python3 -I tests/cppfront_modules.py \
  --cx "$(command -v cx)" --cxc "$CXC_ROOT/bin/cxc" \
  --root "$CXC_ROOT"
```

```powershell
python -I tests/cppfront_modules.py `
  --cx (Get-Command cx.exe).Source `
  --cxc (Join-Path $env:CXC_ROOT "bin/cxc.exe") `
  --root $env:CXC_ROOT
```

Use `--baseline-cx /path/to/old/cx` only to reproduce the original
conflicting library declarations. The comparison uses the same
complete CXC SDK for both versions. The runner checks the native
module graph, Strict flags, source maps, a repeated build and a Cpp2
header edit. Changing the template must change the output of the
C++ importer from 42 to 43 while retaining the unrelated provider
object. A Cpp2 test imports the same exported definitions.

The program checks overloads, reference updates, normal transfer,
exceptions thrown in each language and the number of surviving payloads.
Each [negative caller](../../tests/cppfront_fixtures/module_calls) is checked
independently. The proof runner regenerates both languages from the same
semantic case and compares every diagnostic code with the prediction in
`moduleModel`. It never executes rejected source files.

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
| [Exits](Exits.lean) | Models transfer, reassignment, sequencing, branches, throws and handlers. `after_sound` bounds the consumed slots of every normal continuation. `lowered_transfer` relates a slot's transfer bit to the prior C++ lowering. Generates another nine programs. |
| [Modules](Modules.lean) | Models the first loading of guarded declarations, generated line relocation, forwarding categories, reference origins and by-value cleanup. `global_before_export`, `ordered_rows`, `relay_lifetime` and `exactly_one_release` cover the tested contracts. Generates four C++ and Cpp2 pairs. |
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
| Join a throwing arm with every continuation | `old_join_rejects` discards a legal observation | Use only arms that can continue. |
| Use the state at the end of a protected block for all handlers | `call_before_reset` shows that a call may have consumed its argument when it throws | Include transfers from the protected region when handlers resume. |
| The support declarations exist somewhere in a module | `presence_is_not_attachment` loads them for the first time inside the named module | First include the guarded support header in the global fragment. |
| Matching reference types and overloads imply safe returns | `matching_reference_is_insufficient` gives a caller object and local variable with identical types | Preserve the referent's origin across forwarding. |
| A catch restores ownership | `catch_does_not_return_ownership` releases the transferred payload during unwinding | Require recovery on resumption after a genuine transfer. |
| Matching linker names establish full interface agreement | `mismatch_hidden_by_name` changes a return type, and `lifetime_not_in_signature` changes the origin of a borrow | Share declarations and check lifetime obligations independently. |

### Evidence boundary

The target interpreter observes safe reads and state updates. Numeric values,
C++ object layout, allocations, string data, arbitrary alias paths, compiler
implementation and actual machine instructions are outside this model.
The graph proof assumes a covered initial frame, valid name resolution,
correct effect summaries and a legal path. It does not prove program
termination. The output model considers storage and destruction. The exit
model considers initialized slots in a loop-free language. It abstracts
handler behavior as continuation, return or rethrow without new hidden
transfers. It omits type matching and destructor effects. The separate
module model assumes a guarded support header, a known overload set,
one nonthrowing move-only payload and completed parameter construction.
It counts releases under ordinary destruction. It does not model
preprocessor evaluation, module binary formats, arbitrary deduction
rules, throwing moves or custom deleters. The support object and
mixed-language tests exercise those assumptions on real implementations.
A native test result is finite evidence for those programs and targets.

## 中文复验说明

Lean 仅供开发者核验。`--proof-only` 验证全部模型及 33 个同源程序，并输出定理数量、
依赖和逐例预测。普通运行还将检查编译结果并执行正例。使用独立上游作对照时，
固定 CXC、Strict、标准和运行库头文件，比较符号并交叉链接。可用 `--baseline-cxc`
记录旧版检查结果。`--require-strict-init` 与 `--require-typed-calls` 分别要求下游
初始化和调用检查达到预期。

[所有权复验命令](#ownership-and-exception-checks) 使用已支持带类型调用检查的 CXC。
`--root` 指向完整宿主 CXC SDK，默认逐项对照 Lean 的九个异常路径预测。可另加 `--exit-root`
比较另一版完整 CXC SDK，此时要求另一版符合全部异常路径预测。五个正例由 C++ 端分别执行四组输入，另四个在转译阶段拒绝。
八个独立的借用和所有权反例由 CXC 检查诊断码及原始源码行。所有负例都不运行。

[具名模块复验](#module-checks) 通过一个 Cpp2 头文件导出模板，并在两种语言中实例化。
把模板中的加数从 1 改为 2 后，C++ 程序的输出应从 42 变为 43。
四对反例来自同一语义模型，分别检查转移后的正常和异常路径、局部对象和临时对象的引用逃逸。
模块模型假设支持头文件有包含保护，重载集合已知，按值形参已完成构造，
单一负载的移动和析构不抛出异常。它未覆盖预处理求值、模块二进制格式或自定义删除器。

证明以名称绑定和副作用摘要正确为前提，覆盖控制流证书、语义投影、引用来源、
调用类别、输出回滚及受限异常路径。处理器可以继续、返回或再次抛出。
证明未处理处理器内新的隐式转移、类型匹配、析构副作用和任意循环。
实际解析器、编译器、标准库或硬件也不在证明范围内。
