# S35 - Bounded explicit environment ownership

## Production scope

The new cx/system/environment.hpp owns an explicit bounded environment,
not the process-global environment. It stores up to eight case-sensitive
records in insertion order; existing-key replacement preserves that
order and does not consume another entry. Names are ASCII identifiers
with a leading letter/underscore and remaining letters/underscore/digits,
1 through 31 bytes. A complete key=value record may use at most 63
bytes before the NUL terminator. Values may be empty or contain '='
and nonzero octets, but not embedded NUL. This is the exact bounded
Native task-process ABI profile, not a claim about all host environment
names or encodings.

Set validates both owned ByteBuffer inputs before writing the new
record; failures, including capacity and full table, leave all old
records intact. Get copies into caller-owned ByteBuffer storage,
preserves output and capacity on invalid name/missing/insufficient
room, and distinguishes empty from missing. The process wrapper uses
checked try_entry to copy a complete NUL-terminated record to a
caller-owned region; all extent checks precede writing and no reference
or pointer to internal record storage escapes. It never implicitly
inherits, queries, enumerates or mutates ambient process environment.

The separate native_environment.hpp adapter calls the actual selected
CXC Linux x64 cx_sys_env_get ABI with an explicitly supplied startup
or authored local vector and one requested key. It does not access
global environ/getenv. It validates key shape, uses bounded staging,
maps missing/invalid/too-large/native failure, preserves caller output
on every rejected path, and distinguishes a valid empty result.
The explicit vector's native runtime validates the full bounded
record set before copying, including duplicate keys and the maximum
eight entries. No untrusted arbitrary pointer or OS-helper body
Strict proof is claimed. The actual process wrapper separately
passes the owned environment to the real child process ABI; no
implicit ambient inheritance or shell expansion.

Reference system interface: the upstream Linux manual pages
[execve(2)](https://man7.org/linux/man-pages/man2/execve.2.html) and
[environ(7)](https://man7.org/linux/man-pages/man7/environ.7.html)
describe explicit NUL-terminated key=value vectors, case sensitivity
and embedded NUL restrictions; the three-argument main is a Linux
extension rather than a portable POSIX requirement. This stage's
narrow actual profile is explicit; no global read/set/unset, arbitrary
shell command, network, later OS abstractions or general Strict
external-call proof.

## Test and evidence boundary

The real ordinary Native fixture tests owned set/get, upsert without
adding an entry, stable order, exact record bytes/terminator,
transactional failure for malformed names/embedded NUL and insufficient
record storage, then the actual explicit startup environment receiver.
The child is executed with only two authored task-local keys, one
nonempty and one empty, and checks the absence of a third known sample
key. It never prints environment values or inspects unknown secrets.
Controlled local literal vectors test duplicate keys and nine entries
and must fail before altering output; no malformed pointer is used.
Actual internal link validation and exit 42 must hold. The separate
host reference unit tests eight-entry capacity, update at capacity,
missing/too-large/invalid and exact stable owned record copy. Host
unit is not Native evidence. Actual first-candidate ordinary Native environment CLI passed 3/3
in 0.110488393 s. Actual Course object compile 17.488538 ms, internal
link 5.567008 ms and execution exit 42 in 0.729209 ms. Actual validated
link accepted three objects, two archive inputs, three decoded and
one selected archive member, 218 relocations and a 20480-byte
executable. The regular minimal SDK archive decoded two and selected
zero; the explicit selected system archive decoded one and selected
one actual member. Native startup provided the explicit child vector,
and execution returned 42 only after owned transactional checks,
nonempty/empty/missing requested sample keys, insufficient caller
output preservation, duplicate and nine-entry vector refusal, and
null explicit vector refusal. The task-only environment was provided
without inspecting or copying the runner's inherited environment.
No environment values were printed. This is actual ordinary Native
execution, not generalized Strict OS-helper or pointer proof.

Separate pure normal host reference unit compiled in 0.285559153 s
and executed in 0.005236841 s, exit zero. Actual receipt:
CORE_SYSTEM_ENVIRONMENT_UNIT_PASS entries=8 stableUpsert=1 boundedCopy=1.
This is not Native evidence. Actual process observations and link
receipt are retained in the stage environment evidence directory.
No rerun or redundant compiler build.
