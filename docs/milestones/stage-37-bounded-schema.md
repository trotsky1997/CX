# S37 - Bounded typed Model schema validation

## Exact public vocabulary

The public cx/model/bounded_schema.hpp validates the actual owning
ModelArena, not a JSON string or duplicate parser. Up to 32 typed
rules, 64 declared object fields, max64 actual model nodes and
depth16. Explicit root rule. Rule children must have lower valid
IDs: shared children allowed, unresolved references, cycles and
recursive schema prohibited. Construction returns -1/false on invalid
constraints or capacity, leaves existing rules untouched. Duplicate
field rules are rejected. Named object fields are required or optional;
all unknown fields rejected, case-sensitive exact UTF-8 key byte
equality. Empty keys are supported if valid in the model.

Exact kinds null, boolean, number, string, array and object. Number
without a range accepts the model's actual exact decimal lexeme;
integer range uses ModelArena::integer mathematical exact bounded
conversion, once per numeric rule. Fraction/exponent spelling is
not conflated with fraction value; representable 4.2e1 or 1.00e0
can satisfy integer bounds, a nonintegral mathematical value and a
mathematical integer outside signed i32 are distinct failures.
No floating approximation, arithmetic reparse or arbitrary precision
claim. Integer bounds inclusive. String bounds count actual stored
UTF-8 bytes, explicitly not JSON Schema minLength/maxLength Unicode
character counts. Arrays have homogeneous item rule and inclusive
element counts. Objects validate only declared field rules and required
presence. No allOf/oneOf, regex, remote schema references, arbitrary
validation vocabularies, coercion or model mutation.

The validator walks actual root/child/sibling handles iteratively
breadth-first through a fixed queue. Node handles and actual typed
getters checked; no borrowed unbounded view. Each child is queued
once; duplicate identity fails closed. For actual object keys a
bounded per-field scan compares exact key byte pairs, and generation
stamps track seen fields without per-field clearing at every object.
Diagnostics carry actual node/rule/parent/ordinal/depth and owned key.
A missing required field has no invented node ID (-1), names the
actual parent and requested key. Unknown field has its real node/
parent/ordinal/key and no invented rule (-1). Type mismatch reports
actual/expected typed kind, integer/range/length checked failure
preserves observed kind. Depth and budget are explicit failure states.

Work charges actual node, integer, string and container checks,
child probes/edges, key reads, field and key-byte comparisons,
required checks. Independent counters sum to work_steps; bounded
underlying model getters are not represented as internal byte counts.
Default and maximum budget 65536; any exhausted attempt returns
budget_exceeded without a valid result. Root depth0; configurable
limit 0 through16. The validator never executes or changes model data.

Primary references: [JSON Schema Validation vocabulary draft 2020-12](https://json-schema.org/draft/2020-12/json-schema-validation)
and [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259.html). The former
is a working-draft specification for a broader vocabulary; this
deliberate typed API is not a full JSON Schema implementation. Its
integer mathematical semantics and explicit byte-length adaptation
are stated rather than claiming standard character-count behavior.

## Actual test scope

A direct Native typed model unit exercises mathematical signed i32
boundary, exponent zero/integral/fractional/overflow, UTF8 byte length,
separate required/optional fields, actual depth and parent/ordinal
diagnostics and budget refusal. A separate actual Native parser to schema
fixture uses a task-like record with two objects, numeric exponent,
UTF8 escaped label, optional real decimal ratio. It checks exact work
for a valid model, then depth/budget, missing/unknown field, type,
range, nonintegral, byte length and array length refusals, and recovery
with the same valid model. These are real ordinary Native compiled
units, each internally linked and executed with exit42. No Hosted
fallback or synthetic model proof. Actual Strict fixed-storage proofs
are separate; no broad dynamic schema Strict claim.

## Evidence

Actual first-candidate schema CLI passed 6/6 in 0.233562146 s.
Both units are genuine ordinary Native, not host reference execution.
Direct typed model unit compile43.225661 ms, internal link8.972133 ms,
execution exit42 in 0.704039 ms. Actual accepted validated link
2objects/274relocations/24576-byte image, regular SDK archive
decoded2 selected0, runtime requests1/built1. The real direct unit
requires 6 node checks, 3 integer checks, 1 string check, 2 container
checks, 5 child edges, 3 key reads and maximum depth2; exact signed
i32 lower boundary and exponent zero/integral/fractional/overflow,
missing parent/key, array ordinal depth and zero-budget refusal all
pass on actual model handles.

Actual parsed model integration compile55.460604 ms, internal
link5.887297 ms, execution exit42 in 1.344065 ms. Validated actual
link 2objects/407relocations/28672-byte image, regular SDK archive
decoded2 selected0, runtime requests1/built1. The executable's valid
record result checks exact work: node12, integer3, string3,
container4, child probes11/edges11, key reads9, field comparisons21,
key-byte pair checks43, required checks9, total126, maximum depth3.
Its budget125 rejects with exact work125; limit2 refuses the actual
depth3 item field. Actual separate parsed fixtures reject missing
required field (no invented node), unknown field (no invented rule),
wrong typed value, integer overflow, nonintegral number, string byte
length and array length; restored valid model again gives work126.
These exact work values are checked by the executing Native program,
not guessed elapsed observations or internal model getter costs.
Native process and physical link receipts retained separately in the
stage schema evidence directory. No host fallback, repeat or extra
compiler build.
