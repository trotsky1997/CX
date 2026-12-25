# CX Cpp2 language profile `cx.cpp2/1`

[中文版](cpp2-language.zh.md) · [Executable semantics](../formal/cppfront/README.md) · [Mixed application](../tests/cppfront_fixtures/interop)

CX defines this version of Cpp2. Its first constraint is compatibility with
the CX C++ Strict rules for initialization, borrowing, transfer and lifetime.
When a C++ declaration is already in use, ordinary C++ overload and reference
behavior takes precedence over an inferred last-use optimization. A new
language rule needs a source example, a diagnostic or observable outcome,
and a test for legal neighboring cases.

## Selection and compilation

The frontend is maintained inside the [CXC source tree](https://github.com/trotsky1997/CXC),
under `sdk/frontends/cpp2`, with its source, support headers, license and
`source.json` inventory. Its imported CX revision `3370abdc74` derives from
[upstream 086c43d](https://github.com/hsutter/cppfront/tree/086c43db03c6654d079d8ef57947772789078145).
It is built and versioned as part of CXC, not installed as a separate project.
It parses and resolves Cpp2, checks the syntax tree and emits ISO C++.
CXC compiles the resulting C++ translation units and ordinary C++ files into
native objects using the same target, standard library, ABI and link settings.
A Cpp2 build in CX requires this language version and at least Strict.
`legacy` cannot disable those checks. Verified adds its own C++ requirements.
The upstream executable is an independent test reference and cannot replace
the CX fork in a build.

CX recognizes `.cpp2` and imported `.h2` sources. The profile requires C++20
or later. The interoperability suite uses C++23. These settings make the
mixed profile explicit.

```toml
[package]
name = "bridge"
cpp = 23

[cppfront]
dialect = "cx"
language = "cx.cpp2/1"
mode = "mixed"

[safety]
mode = "strict"
```

`mixed` permits ordinary C++ and Cpp2 in one source. `pure` also selects the
front end's pure-language restrictions and standard header support. Use
`cx tool cppfront info --json` to inspect the executable, support headers,
language, hash and `provider: "cxc"`. A complete base CX toolchain includes the
host CXC component at `libexec/cxc/cppfront` (Windows `cppfront.exe`), with
support files under `include/cxc/cpp2`. `share/cxc/cpp2.json` is bound by the
main `share/cxc/sdk.json`; CX validates the program, headers and license in both
inventories. It uses the selected host CXC SDK, including for cross builds,
and does not select an independent executable through PATH or old
`CX_CPPFRONT*` variables. Upgrade and offline transfer use the complete toolchain.
CX probes `-cx-version` for exactly `cx.cpp2/1`; the ordinary `-version` retains
the upstream base version. Normal builds need no Lean, Python or extra frontend
installation. CXC's own C++29 workspace/bootstrap builds and seals this component;
external per-generation receipts retain the actual producers and commands.

## Initialization and lifetime

An uninitialized local and an `out` parameter expose no readable payload
before a complete write. Evaluate the right-hand side first. A first
assignment such as `value = value + 1` fails with `CX2007`, even when a
particular caller holds an already initialized object. All reachable
normal paths must establish the value before a read. A later
`value += 1` is valid after both branches initialize it.

```cpp2
fill: (out value: int, first: bool) = {
    if first {
        value = 41;
    } else {
        value = 17;
    }
    value += 1;
}

main: () -> int = {
    local: int;
    fill(out local, true);
    return local - 42;
}
```

In the support library, `cpp2::impl::deferred_init<T>` reserves aligned
storage. A successful first construction starts the lifetime of its
payload. Later writes to a live payload assign to it. The `out<T>` tag
identifies the active target pointer throughout the wrapper's lifetime.
A write through a deferred target always uses that target, including
after the first successful construction. A null parent fails the runtime
contract before the wrapper reads its tag.

A chain of forwarded output wrappers shares a construction flag. During
exception propagation a freshly created object is destroyed once and the
flag is cleared. If the storage already held a live object, a completed
assignment stays visible. For example, writing 9 over 1 and then throwing
leaves 9. A throwing assignment has the guarantee of the underlying C++
type. Do not rely on restoration of arbitrary previous values. The
proof assumes ordinary destruction, no concurrent mutation and no alias
outside the modeled chain.

## Calls, borrows and transfer

The table describes the C++ parameter *after* ordinary function-type
adjustments. The support header defines the detailed type traits.

| Cpp2 parameter | Emitted C++ surface | Obligation |
| --- | --- | --- |
| `in` or unmarked | `cpp2::impl::in<T>` | Read only. The tested `int` and `bool` pass by value, class types including `std::string` by `const T&`. |
| `in_ref` | `const T&` | A shared observation requires a live referent. |
| `copy` | `T` | The callee owns its parameter. An actual move construction can consume the source. |
| `inout` | `T&` | A live caller object is writable and exclusive for this call. |
| `out` | `cpp2::impl::out<T>` | Caller writes `out x`. First construct or assign the target before reading. |
| `move` | `T&&` | Binding alone leaves the object live. The selected operation decides whether a transfer occurs. |
| `forward` | forwarding template | Preserve the source category when forwarding. Analyze the selected destination. |

For a named argument the front end uses declaration identity. A sibling
argument cannot also access a target passed via `out`, a recognized
`inout`, or a known transfer. This includes a read in a nested argument
expression. The source rule is conservative even where a C++ scalar argument
would be copied. Evaluate such a value in a separate statement before
taking the exclusive argument. Passing two different objects is legal.

A plain named local remains an lvalue at an external, overloaded or unresolved
call, including at its final use. In `update(a, b)`, both arguments can bind
mutable references. `probe(x)` and `probe(move x)` choose different members
of an ordinary `int&` / `int&&` overload pair. An already forwarding parameter
can retain its caller's category. An unambiguous Cpp2 `copy` or `move`
parameter can still receive a safe inferred last-use move. Request a move
explicitly when an opaque sink requires ownership of a move-only object.

For the resolved case of a writable, explicitly typed `std::string` passed
with `move` to an exact `copy std::string` parameter, the front end marks
the value consumed. A subsequent read requires a full assignment or a
normally completed output write. A conditional transfer leaves the value
unavailable at a join if the transfer path can reach the join. Merely
casting to an rvalue, binding a reference or copying a scalar provides no
transfer evidence. CXC performs additional type-directed analysis on the
selected C++ operations.

## C++ interfaces and exceptions

Use one ordinary header at both definition and call sites. Agree on qualified
names, linkage, return type, reference categories, exception specification,
ABI options, libraries and ownership. A linker's matching symbol alone
cannot validate a return type. For example, the mixed suite changes the
return declaration and then changes `const int&` to `int`. Both edits must
produce compiler errors. Public interfaces benefit from plain C++ types.
Keep output wrappers and forwarding templates internal or distribute the
same matching headers throughout the build.

The [interop fixture](../tests/cppfront_fixtures/interop/src) pairs an ordinary
header with C++ and Cpp2 definitions in namespace `bridge`. It exercises
C++ calling Cpp2 and calling back into C++, mutable integer and Boolean
references, class arguments, forwarding through a shared `.h2`, exception
propagation in both directions and cleanup of a tracked object. It checks
the GNU C++ symbols used on the tested x86-64 ELF and MinGW COFF targets
and relinks static libraries with independently translated objects.
Cross-library exception handling requires compatible native runtimes.
These tests do not establish a stable ABI across incompatible compilers,
standard libraries, build options or a C boundary. A reference returned to a
caller must outlive its use. Returning a reference to a local, a by-value
parameter or an expired temporary cannot satisfy that requirement.

## Exporting template definitions from a named module

Use the ordinary `[package]` graph to build and order named modules.
The [module project](../tests/cppfront_fixtures/modules) uses this path in mixed
mode. With a separate `[native]` source list, use `modules = true` to enable
module compilation. A single interface can build as a static archive this
way. Its consumers still need the matching module interface file. This
setting does not schedule an import graph. Putting the three sources below
in a manual list can fail with `CX4012` when an importer runs first. The
`flags` list rejects a literal `-fmodules` option.
A C++ interface provides overloads and templates in `relay.native`.
An interface in `relay.cpp2` imports that module and exports the definitions
in a Cpp2 header. Consumers in C++ and Cpp2 both write `import relay.api;`.
Put each declaration and each literal include on its own line.

```cpp
module;
#include "ticket.hpp"
#include <utility>
export module relay.api;
import relay.native;

export {
#include "templates.h2"
}
```

Two definitions from the header illustrate forwarding and reference updates.

```cpp2
route: (forward value) -> int = classify(value);
update: <T: type> (inout value: T) -> int = change(value);
```

When the interface contains only C++ directives, its first translated
Cpp2 definition can come from the header inside the export block. If
`cpp2util.h` is first included there, library declarations can become
attached to the named module and conflict with ordinary C++ declarations.
CX loads the guarded support header in the global fragment before entering
the named module. Keep dependencies of the exported header, including
ordinary C++ library headers, in that fragment. CX adjusts the physical
line map for its added lines. The module interface and its C++ importer
rebuild when a template definition changes. A failed dependent lookup in
`stamp(41)` produces `CX4002` at the C++ instantiation and records the
original `.h2` definition as a related location. A failed `static_assert`
in the interface reports `CX4009` on the original `.cpp2` line.

The fixture checks `int&`, `const int&` and `int&&` overload selection and
the identity of the object written through `inout`. A reference returned
by the forwarding template still borrows its input. Forwarding an owner to
a read-only observer leaves it usable. Moving it into a by-value parameter
transfers the payload. A handler that resumes after such a call must
reinitialize the owner before another read. Both languages exercise that
contract. The [negative callers](../tests/cppfront_fixtures/module_calls)
require `CX2002` for stale reads and `CX2004` for escaping references to
locals or temporaries. The [module checks](../formal/cppfront/README.md#module-checks)
use one CXC and standard library for the whole graph. Rebuild module
interfaces with the selected toolchain when distributing sources.

## Borrowed views and exceptional control flow

The [ownership project](../tests/cppfront_fixtures/ownership) shares a single
C++ header between both languages. Its C++ and Cpp2 functions return
`std::string_view` and `std::span<const int>` borrowed from a caller's
`const std::string&` and `const std::vector<int>&`. The CXC declaration
`[[cx::returns_borrowed_from(1)]]` names the first explicit parameter as
the source. This information must agree with the definition. A copied
view still depends on its original storage.

The [compile-only cases](../tests/cppfront_fixtures/borrow) cover returns
through a C++ reference and calls in the opposite direction. CXC Strict
diagnoses a local or temporary owner escaping via a returned view with
`CX2004`, replacement of a string with a live view with `CX2008`, and use
of a span after clearing its vector with `CX2003`. A mutation after the
last observation is legal in the positive project. The same project
passes `std::unique_ptr<int>` by value through both languages. A later
read of the moved owner requires recovery, even on an exceptional path
that a handler can resume.

The [exit cases](../tests/cppfront_fixtures/exit) distinguish a throwing
arm from a continuing one. Given a `copy std::string` sink, the following
read on the normal path uses the original string.

```cpp
if flag {
    take(move s);
    throw (42);
}
return cpp_observe(s);
```

The earlier fork at `db1bcd98cb` rejected this valid program with `CX2002`. It
also missed a source-level rejection when `take(move s)` throws before
the next assignment and a catch handler resumes execution. CXC Strict
catches the latter case in generated C++. The pinned fork at `3370abdc74` accounts for
both outcomes before emission. It keeps the
incoming transfers and those observed in a protected block for handlers
that may resume. A final unconditional return or throw removes an arm
from normal continuation. A jump that can bypass that final statement
prevents this inference.

The source checker
cannot infer restoration from an unbound name in a handler. It can be
conservative about a handler that reassigns a variable. Full C++ overload
resolution, exception types, handler effects, arbitrary loops and
destructors remain outside the exit proof. See the
[reproduction instructions](../formal/cppfront/README.md#ownership-and-exception-checks).

## Evidence and diagnostics

| Source rule | C++ side of the contract | Executable Lean results |
| --- | --- | --- |
| `CX2007` evaluates the RHS before first publication and checks branch initialization | CXC checks recognized `out` and deferred payload operations in generated C++ | `rhs_first`, `weak_admits_self_read`, `join_rejects_partial`, `outputs_ready` |
| `CX2001` disallows conflicting uses of the same named object | CXC analyzes typed borrows and recognized output arguments. A C++ reference lacks the Cpp2 parameter intent | `exclusive_unique`, `same_argument_is_not_two_objects` |
| `CX2002` requires recovery after an actual transfer | CXC checks the selected operation, including genuine moves and recovery | `transfer_evidence`, `binding_does_not_transfer`, `transfer_requires_recovery` |
| Structured exception exits | CXC follows a move across a throwing call and a resuming handler | `may_continue`, `after_sound`, `read_after_continuation`, `call_before_reset` |
| Last-use optimization preserves the category of a named argument at a C++ boundary | Actual overloads and reference binding are selected by CXC | `last_use_inout_binds`, `external_named_stable`, `implicit_move_changes_overload` |
| Storage and rollback follow the active pointer and lifetime | The runtime chooses the active union member and tracks fresh construction | `stale_selector_counterexample`, `output_refines_call`, `writes_and_nested_unwind`, `unwind_preserves_initialization` |
| Exported Cpp2 template in a named module | Load the guarded support header in the global fragment. Importers preserve forwarding categories and owner lifetime obligations | `global_before_export`, `same_overload`, `relay_lifetime`, `exactly_one_release` |
| Shared declaration and caller lifetime | CXC checks declarations and rejects supported escaping borrows, including `CX2004` cases | `boundary_sound`, `bidirectional`, `borrowed_lifetime`, `mismatch_hidden_by_name` |

The frontend recognizes simple named objects and same-context Cpp2 calls
with unambiguous arity. Complex alias paths, pointers, overload-dependent
conversions, foreign code and arbitrary control flow may require other checks.
A successful translation alone cannot certify general memory safety.
The Lean results concern an executable abstraction of slots, call effects,
control-flow certificates, output storage and interface equality. They assume
correct name resolution and effect summaries. The parser, emitter, C++ ABI,
optimizer, allocator, CXC implementation and machine code remain outside
the proof. See [proof scope and commands](../formal/cppfront/README.md).

The fork emits a `.cxmap` beside each generated file under `-cx-map`.
Rows give one-based generated and original physical line numbers separated
by a tab. Generated lines strictly increase. The first located token
determines each entry. Synthetic lines can lack entries. The emitter
introduces no synthetic `#line`. CX retains the generated location and
reports line-level precision for a remapped downstream error. The mapping
never claims an inferred column is exact. Frontend errors already point
to Cpp2 source positions.
