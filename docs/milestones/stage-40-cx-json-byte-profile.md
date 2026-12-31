# S40 CP23 CX-owned byte-oriented JSON profile

Original actual CP22 CX main crossed numeric, then vendor
nlohmann/json.hpp:6467:6 requires istream under JSON_NO_IO
guard. Official vendor https://json.nlohmann.me/api/macros/json_no_io/
disables stream adapters, not just includes. Actual owned
source scan found two real stream JSON reads (CPS installed
component manifest and development session restore), and
multiple direct human JSON value insertions. The canonical
CX profile uses one explicit cx/json_profile.hpp before
vendor inclusion, including PCH, generated scenario, support
and owned consumers; actual external dependency smoke
clients remain their independent package contract. No hidden
stream alias or competing CX profile.

Migrate actual read paths to binary counted FILE core
json_bytes.hpp and exclusive owning file wrapper json_file.hpp.
CPS retains regular-file path preflight and 16 MiB cap, session
4 MiB cap and schema validation. Read at most cap+1 bytes to
detect excess, no partial destination on read/limit/open/close
failure, parsing complete owned bytes rejects trailing values.
Session only publishes restored state after full parse/schema
check; prior published state unchanged on rejection. Existing
human JSON field output uses explicit dump, preserving compact
JSON byte representation including quotes. Underlying CX stream
and other std dependencies remain actual unresolved; no claim
full Native vendor body or self-host.

Actual Native counted FILE/string unit, separate maintenance
product real parser/IO CPS and session gate, exact no stream
operators. Native vendor original frontier retry only once
matching canonical source. Tests and measured outcome pending.

Actual direct current CP22 selected Native counted FILE gate
PASS3/3 first 3.297573347 s, raw json-bytes-native.
Compile1.649634051 s, internal link1.422257147 s,
target42 .051324388 s. Genuine 24488-byte ELF object and
31 actual input identities; 13 linked objects, 568 relocations,
37024-byte executable, output selected1, stdio selected6.
Actual stdout marker exact=8 probe=1 rollback=2 empty=1;
two reads of task-owned payload including embedded NUL,
actual read 8 bytes each; excess rejected without destination
publication, read-only vs write-only mode preflight and real
close, zero-byte input physical read returned0; payload and
empty file verified unchanged. No host compiler subprocess;
this is actual byte IO/owner proof only, not vendor parser
or whole Native product proof. Actual canonical product
maintenance and CPS/session parser gate pending.

Actual build graph cxfmt target has its own support include root;
CXAnalyzer Development installed public analyzer headers now carry
the same canonical json_profile.hpp (no second adapter).

First real CX maintenance remaining pass refused after 367
CXX starts and 13 link/static actions, actual wall
321.150664890 s; retained raw cx-s40-cp23-local-maintenance-remaining.log,
no PCH repeat and prior cx image untouched. The actual
runner.cpp:562:68 budget report streamed two Json references
(observation.at(field), budget.at(field)) directly; the
canonical byte profile correctly makes this ambiguous,
revealing a missed real consumer. Exact correction explicitly
serializes both existing Json values via dump(), preserving
compact value bytes and all budget decisions. No compatibility
operator or fallback. Resume only affected remaining cache.

Actual configured current CX Hosted/maintenance product
resumed successfully after the precise budget-output fix:
442 CXX +7 links/static actions, 440.937496712 s, no PCH
repeat (mtime before/after exactly same). Initial necessary
one actual PCH 5.367603624 s; first failed remaining build
retained as above. Current genuine maintenance bin/cx
56745656 B; not a Native self-bootstrap generation.

Matching actual product JSON CPS/session positive gate
3/3: fixture compile 3.627870113 s using actual current
configured flags/PCH; link against actual rebuilt
cps_installed_component_query.cpp.o 3.678271218 s;
target42 1.923494055 s. Current CPS object 1754880 B,
fixture1779400 B, physical executable985424 B. Actual
stdout JSON_PROFILE_PRODUCTION_PASS cps=5 session=5
no_stream=2. Real manifest valid, trailing/malformed/missing/
oversize refusal; real session restore and publish, trailing/
malformed/oversize refusal preserves prior published bytes,
recovery reads valid prior. Two actual compile-time stream
capability refusals. Exact raw json-profile-production.
No repeated native counted-file direct tests, no fake
nlohmann body or self-host proof. Original main probe
remains separate actual Native Strict action.

Final actual original CX main using the new genuine coherent
maintenance producer 56745656 B and matching CP23 Native
CXC crossed vendor istream and stopped at actual
nlohmann/json.hpp:7030:2 <clocale> (localeconv), compile
2.499723218 s, outer2.770639397 s, raw
cx-entry-selected-g1-cp23-json-profile. No object/link/target.
The coherent profile removes vendor stream API dependency
without removing actual owned parse/dump/input behavior;
full CXC/CX Native Strict selfhost remains blocked.
