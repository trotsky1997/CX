# S40 CP41: narrow actual pattern CLI declaration

One actual matching CP40 original main compile crossed the previous chrono
dependency and stopped at support/cx/core/bounded.hpp:18:2 <ranges>, via
text/regex/config_patterns/pattern_consumers and main.cpp:25. Actual
4.020986499 s, rc1, no object/link/target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp40-logging-action. This is
different from the earlier API service include chain.

Actual main includes pattern_consumers.hpp only for one actual
pattern_command(options) call. The full header also declares other JSON
pattern consumers and imports config_patterns.hpp; that imports the real
regex/text/bounded range facilities. Main does not use ConfigPattern,
LinearRegex, pattern matching, or borrowed range APIs. Among the 18 direct
full-header TUs, seven genuinely use config pattern declarations transitively;
others may have their own includes. Do not disturb them to solve this main
dependency.

Move exactly one actual declaration into pattern_cli.hpp (forward declares
the existing Options). Main includes this instead; complete pattern consumer
header retains its actual config dependency and includes the narrow
declaration. Actual pattern_command.cpp definition and all 17 remaining
complete consumers are untouched, as are real regex and bounded/text
operations and borrowed-range guards. No stub, regex facade or hidden
fallback, no broader transitive cleanup or new runtime. The actual pattern
implementation still has its own genuine dependencies.

Focused source-boundary checks exact three product path change, actual single
call and definition, direct complete owner inventory, six retained real
implementation/header byte identities and former causal edges. It records
source counts/bytes and zero compiler/link/target invocations, not runtime
success. Then one actual matching original main causal compile; only if
needed one targeted current maintenance main TU. No duplicate real pattern
test or broad product rebuild. Actual source boundary and original main observations below; no full Native
self-bootstrap claim.

## Actual CP41 source boundary and original main

Raw /evidence/S40/receipts/pattern-cli-declaration-boundary/observation.json: actual boundary passed,
1021 source files scanned, 17 remaining complete owners, six retained exact
implementation/header byte identities, six actual former causal edges, one
main call and actual definition unchanged. Main 108157 -> 108151B, complete
814 -> 804B, narrow202B. Source-check compiler/link/target invocations zero.

Separate one actual matching original main compile crossed previous ranges to
nlohmann/json.hpp:327:5 undeclared name through canonical json_profile/cx.hpp/
CPS model/main.cpp:1. Actual 4.008228025 s, rc1, no object/link/target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp41-pattern-cli-declaration.
No complete Native product or self-bootstrap generation claim.
