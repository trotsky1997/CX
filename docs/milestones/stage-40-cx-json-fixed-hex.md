# S40 CP27 actual JSON fixed-width hex prerequisite

Actual CP26 original CX Native main stops at vendor
nlohmann/json.hpp:17570:2 iomanip. The include is stale:
no setw, setfill, hex manipulators or string streams.
Actual source uses five active snprintf calls, whose general
formatter is not in the currently selected Native stdio.
Replace those exact fixed-width cases by one private
constexpr byte/UTF16 formatter. Uppercase lexer control
diagnostics and binary-byte diagnostics, lowercase JSON
Unicode escapes. Preserve actual UTF8 DFA, existing
surrogate calculations, NUL and 6/12-byte advancement, 13-byte
buffer headroom; no general printf, iomanip or stream facade.
Remove the dead include and three now-unused unguarded
cstdio includes, leave guarded vendor FILE paths untouched.

Actual Native direct all256 uppercase/diagnostic cases,
all65536 UTF16 four-digit code unit outputs and three
surrogate pair boundaries with before/after canaries and
exact NUL. Code-unit helper is formatting only, not a UTF8
validator. Separate targeted maintenance real vendor lexer,
BSON unsupported type and CBOR invalid byte diagnostic
text/IDs; genuine BMP/astral/ASCII escaping, 256 blocks
crossing real serializer buffer flushes, exact parse/dump
roundtrip. No rerun previous ASCII/decimal/profile or product
PCH, no full Native vendor body/self-bootstrap claim.
Actual evidence pending.

RFC8259 section 7 https://www.rfc-editor.org/rfc/rfc8259.html
specifies six-byte BMP escapes and 12-byte UTF16-pair escapes.
Count actual Native target writes and mmap/munmap extents;
report process syscall work separately from stack-only helper
(no false malloc-level allocation count). Real vendor emitted
serialized wire size and separate target wall time.

Actual CP27 first Native fixed hex direct PASS3/3 outer
1.568222450 s, raw json-hex-native. Compile .556425006 s,
6520-byte ELF object and five actual input identities;
internal link .846635147 s, ten objects/386 relocations/
28832-byte image, output1, EH0; target42 .020426775 s.
Actual target verifies all 256 uppercase byte + control
diagnostic cases, all 65536 UTF16 code units, three surrogate
pairs, every terminator and surrounding canaries. Actual process
51 stdout bytes in seven write syscalls; observed zero mmap and
munmap events, no claimed malloc-level measurement. Fixed
destination helpers perform no heap allocation or generic
formatter dispatch.

Actual targeted maintenance genuine vendor profile compile/link
4.932447583 s rc0, physical executable786176 B, target42
.009370890 s. Raw json-hex-profile-maintenance. Exact output
diagnostics=3 unicode_sequences=9 blocks=256 bytes=18434.
Actual lexer control/BSON type/CBOR byte error IDs/text,
BMP/astral/long-buffer exact JSON bytes and round trips.
Three fixture warn_unused_result warnings are deliberate
caught parse refusal controls; no product warning/failure.
No prior tests or PCH repeated; full Native vendor body
still unproved.

Actual original CX main, matching CP27 selected runtime, crossed
the previous JSON <iomanip> frontier and stopped at the next
physical required header: nlohmann/json.hpp:19975:10 <any>,
under JSON_HAS_CPP_17 and JSON_HAS_STATIC_RTTI. Native compile
2.470332409 s, outer 2.641385648 s, no object/link/target.
Raw cx-entry-selected-g1-cp27-editor-static-traits. This proves
the actual header frontier advanced, not Native JSON body
completion, static RTTI support, or a self-bootstrap generation.
