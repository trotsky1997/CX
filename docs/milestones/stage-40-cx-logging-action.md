# S40 CP40: exact synchronous borrowed tool action

The actual matching CP39 original CX main crossed the prior editor deque
dependency and stopped at support/cx/logging/event.hpp:4:2 <chrono>, via
logger/file_sink/logging_config/main.cpp:24. Actual 4.517704320 s, rc1,
no object/link/target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp39-editor-cli-declaration.

Main uses the full logging header only for four actual logged_tool inline
calls. Other actual logged_tool calls (CXTSP, CXDAP, CXLSP, CXDBG mains and
two in commands.cpp) and three actual logged_operation callers use synchronous
nonmutable int-return lambdas. The current implementation never stores the
action, transfers it to another thread or copies it after call. A mere
declaration split retaining std::function<int()> would retain an actual
unsupported generic owning function dependency.

The new narrow logging_action.hpp exposes the actual synchronous APIs and
wraps the named caller lvalue for the full expression. ToolActionRef carries
only one private context pointer and one typed invocation pointer, no
allocation or owning copy, no raw/nullable/mutable callable constructor,
copy/move deleted, no rvalue role construction. The exact const object call
must return int. Invocation is not noexcept and the same caller exception
propagates. The temporary lambda remains alive until the synchronous wrapper
returns; no arbitrary retained/escaping borrow proof. Standard object-pointer
roundtrip to the exact thunk type, actual addressof, no reinterpret or union.
The real logging_config implementation changes only two parameter types.
The no-manifest/off direct behavior, real logging start/finish/fail, timestamps,
sink selection, file/async flush and rethrow are unchanged. Complete logging
header owners still retain their actual types; main alone switches to the
narrow header. No generic std::function or chrono facade, fake clock, logging
suppression or new SDK component. Strict remains fail-closed.

Direct actual Native gate uses the real role: 16B, caller-ref mutation,
status 5/19/42, distinct no-throw control with three calls and allocation
trace, typed exception control with four calls and actual EH trace. Compile
and link once; reject raw null function pointer, temporary role, copy and
mutable closure, plus actual Strict dynamic borrowed scope refusal. No
assumption about generalized closure proof or EH arena lifetime; measure
actual physical mappings. The real hosted product fixture uses actual
logged_tool/operation and real manifest: no-manifest and explicit off direct,
normal nonzero finish, same typed exception rethrow, four flushed actual
JSON log records with real timestamps, levels, command/target and exitCode.
Target only changed actual logging_config.cpp, fixture and genuinely retained
unchanged implementation objects, assertions enabled/no PCH. No broad
product rebuild or previous logging suite replay. After actual gates, one
causal original main compile on matching selected CXC. Actual direct and targeted hosted results below; not a Native self-bootstrap generation.

## Actual Native direct and hosted log behavior

Raw /evidence/S40/receipts/tool-action-ref-native, all nine actual actions reached expected result. Current genuine CP39
selected SDK, no overlay. Actual compile 1.071948196 s, 4888B
physical object/20 input identities; internal link 0.275138983 s,
3 objects/155 relocations/12400B image, EH2/RTTI1.
Actual no-throw target42 0.016755852 s, three callback calls, 16B role,
zero mmap/munmap observed. Distinct actual throw target42 0.017395056 s,
four callback calls and typed exception propagation, one exact matched
map/release and no remainder. No retained callback/heap allocation in the
no-throw role; the throw run traces actual EH. Both use the same genuine
compiled/linked artifact. Actual refusals (all rc1, no object):
- null: 0.228245250 s, member access on a non-class.
- temporary: 0.242199223 s, no viable function for the call.
- copy: 0.230095332 s, use of a deleted function.
- mutable: 0.236003730 s, no viable function for const call.
- strict-refusal: 0.591817762 s, class declaration outside checked fixed scalar-field object scope.

Targeted actual hosted raw /evidence/S40/receipts/tool-action-config-maintenance. The 76 actual dependency-audit rows
established retained provider legitimacy; the actual system.cpp dependency
logging_config.hpp changed, so system.cpp was recompiled with the changed
logging_config.cpp and fixture. Eight unchanged retained actual providers,
seven verified configured libraries, no PCH or full product build. All five
actual actions rc0:
- fixture: 3.893821256 s, 1555312B.
- logging-config: 3.723889730 s, 1132912B.
- system: 2.975123689 s, 477992B.
- link: 5.908576144 s, 3595640B.
- target: 0.029603369 s.

Actual assertions cover absence/off direct call, status7/11/5, no off log
created, same typed exception19 rethrown, four actual flushed JSON records
including started/finished, started/failed with real numeric timestamp,
severity and exact command/target/exitCode. No existing broader logging
suite repeated. Actual original main causal result below; not a Native
product or completed self-bootstrap generation.

## Actual original CX main frontier

One actual matching CP40 original CX main compile crossed the prior chrono
blocker and stopped at bounded.hpp:18:2 <ranges>, via text/regex/config_patterns/
pattern_consumers and main.cpp:25. Actual 4.020986499 s, rc1, no object,
link or target. Raw /evidence/S40/receipts/cx-entry-selected-g1-cp40-logging-action.
This is a distinct dependency path from the prior CP37 API service header;
no claim of full Native CX product or self-bootstrap generation.
