# Configuration pattern conditions

Configuration conditions provide declarative matching over a supplied JSON object. A condition object may contain `all`, `any`, and `none`, each an array of predicates:

```json
{
  "all": [{"field":"target.os","pattern":"windows"}],
  "any": [{"field":"target.arch","pattern":{"regex":"^(x64|arm64)$","mode":"full","flags":["ignore-case"]}}],
  "none": [{"field":"build.tags","pattern":"experimental"}]
}
```

A field is a dotted sequence of object keys. Only objects are traversed; no array indexing, JSONPath, environment lookup, interpolation, or shell access is performed. The final value must be a string or an array containing only strings. Arrays match when any element matches. Missing fields evaluate as non-matches.

Patterns follow the configuration pattern contract: a string is an exact literal; a pattern object supplies a regular expression and optional `full`/`search` mode and supported flags. No glob interpretation is implicit. Regular expressions use the configured byte-oriented ECMAScript engine, which has no guaranteed execution-time bound.

`all` with an empty array is true. An absent `any` is true, while `any: []` is false. `none` with an empty array is true. Supplied groups are combined with AND semantics. Unknown group or predicate keys and malformed groups are rejected. Inputs are bounded to 256 predicates total and group nesting is not supported.

The matcher is intended for configuration overlays. It does not grant filesystem authority or modify compiler constraints or compiler error status.