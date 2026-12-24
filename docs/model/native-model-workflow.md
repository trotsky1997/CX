# Native model input, dynamic updates and local typed calls

The native Cap'n Proto components share the existing schema AST, physical wire
layout, reader/builder and model binding. Public schema/input/update entry
points are grouped by `<cx/model/capnp_schema_tools.hpp>`; local capability,
typed client and promise entry points are grouped by `<cx/model/capnp_rpc.hpp>`
and exported by `cx.model.capnp.rpc`.

`schema::describe_nested_descriptor_schema(file_name, file_id, models)` creates
the real owning `schema::Document`. Each `NestedDescriptorModel` supplies a
structure name and fields with explicit ordinal, native `schema::Type` and an
optional default expression. References may name another structure in the same
bundle, including `List(Child)`; primitive and nested list arguments retain the
same type AST used by the ordinary schema parser. Unsupported types, duplicate
names/ordinals, gaps and invalid defaults produce schema diagnostics. The
returned document is consumed directly by `layout_document`, dynamic encoding
and bound code generation. `emit_nested_descriptor_schema` emits that same
document as IDL. The file name supplies diagnostic provenance and performs no
file access. This descriptor bundle represents named structures; enum and
interface declarations continue through their existing AST APIs.

`schema::normalize_model_input` imports an owning public JSON value against a
`ModelDescription`. It resolves the root aliases already present in that
description, detects alias/canonical duplicates, collects field/list paths for
type and range failures, checks declared enum names or numeric ordinals, and
reports conflicting union selections. Explicit required root names use the
`missing_field` code when absent; schema defaults do not imply input presence.
Nested names follow their own structure declarations. `encode_model_input`
retains this report and calls the established dynamic writer only after all
input errors are absent. Its owned message and separate writer error make a
normalization failure distinguishable from a wire resource/default failure.
Depth and value budgets remain the existing `dynamic::Options` contract.

`dynamic::patch(message, layout, root, path, replacement)` returns a fresh
ordinary message. Path elements are owning field names or list indexes. It
uses the existing dynamic reader/writer, so scalar default XOR, pointer defaults,
list elements, bounds and errors have the same semantics as normal encoding.
Selecting an inactive union field removes the prior member and writes the new
discriminant through the ordinary writer. Descending through a null structure
materializes that structure's declared defaults; list indexes must still be
within an existing list. Schema default materialization is shared with the
reader instead of maintaining a separate evaluator. Failures leave the caller's
bytes unchanged. This owning decode/re-encode operation preserves other
schema-visible values; it does not retain unknown fields from a newer wire
schema or perform in-place mutations.

`rpc::TypedLocalClient<Request, Response>` owns the existing retained local
capability and borrows a `LocalRpcSession`. A submitted `TypedLocalCall` owns
the pending question and retained capability until consumption, cancellation or
destruction. The session is explicitly pumped by the caller. Destruction
cancels a pending question or consumes an already terminal response so a
discarded fulfilled call does not occupy the session's response slot. The
existing binding encodes requests and decodes responses, and codec failures
become local RPC errors. Sessions and capability tables must outlive these
borrowed clients/calls; operations remain serialized on one caller thread.

`rpc::LocalPromiseFanout` consumes one fulfilled local pipeline result and
clones its Buffer explicitly for each continuation. Child count is bounded.
All callbacks produce owned calls before any child is submitted. If submission
later fails, already queued children are cancelled and removed; no inaccessible
child jobs remain. A consumed parent remains consumed on callback/submission
failure. Empty fanout or invalid callback/count arguments leave the parent
available. Callbacks must not reenter, pump or close the pipeline/session. The
helper does not introduce a scheduler, RPC connection or network transport.

`rpc::MethodTableBridge` owns the actual `interface_dispatch::Table` and routes
explicit interface IDs/method ordinals to callbacks or existing capabilities.
Inherited methods retain their declaring interface name. Binding rejects missing
or streaming methods, duplicate routes and conflicting interface identity maps.
The first call seals registration. Calls preserve borrowed parameter bytes,
forward stop tokens, reject cancellation before publication and translate
callback exceptions into local errors. It is usable through the same
`CapabilityTable`, `LocalRpcSession` and typed client as existing service methods.
Interface IDs are supplied explicitly; no ID is derived from a C++ ABI or guessed
from a display name.

The public local RAII type keeps its established name `rpc::CapabilityRef`.
The connection bookkeeping token is now `rpc::RemoteCapabilityRef`, returned by
`CapabilityRefs` and accepted by `CapabilityReferenceLease`. The earlier same
name for both types prevented the aggregate RPC header/module from being used;
the distinct token spelling preserves the local service API and the existing
remote token fields/direction/generation. Code using inferred remote handle types
continues to use the same operations; explicitly named remote handles should
use `RemoteCapabilityRef`.

The CMake libraries remain `CX::ModelCapnpSchema` and `CX::ModelCapnpRPC`.
Schema library creation is shared by the standalone model build and the CLI
schema attachment. The RPC bridge declares its Schema dependency. Installed
consumers can request `find_package(CXModelCapnp COMPONENTS Schema RPC)`; the
package loads the corresponding Wire/Model/Bindings targets and Threads as
needed. Public schema/RPC headers and the RPC module source are installed with
their components. The original wire-only package selection remains available.
Native workspace manifests register all six new sources, and
`cx-model-capnp-workflow-tests` is the ordinary native test package for the
combined model path.

Unit sources are `tests/capnp_model_nested_descriptors.cpp`,
`capnp_model_input_errors.cpp`, `capnp_dynamic_patch.cpp`,
`capnp_typed_local_client.cpp`, `capnp_local_promise_fanout.cpp` and
`capnp_rpc_method_table_bridge.cpp`. They have actual main entry points and
authored schema/model/capability fixtures. `tests/capnp_model_workflow.cpp`
connects descriptor AST, aggregate input errors, wire encode/patch, an owning
bound nested C++ model, method-table routing, typed local calls and two fanout
results through the normal pipeline. CMake's standalone model tests and feature
unit targets include these sources. They were written without configuring,
building, executing, hashing or running any validation.

The optional module build also registers
`tests/model-capnp/rpc_workflow_module_unit.cpp`. The RPC module exports the
existing interface AST and dispatch-table construction names used to create a
MethodTableBridge, alongside the typed/fanout and local/remote reference types.
