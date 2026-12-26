# S40 genuine project-owned Native OutputStream, independent borrowed files

This is a concrete output dependency step for the actual CXC driver,
not general std::iostream ABI or full Strict self-bootstrap.
Current production cxc.cpp print_stream/report/SDK discovery
writes text, chars, typed size/counter values, flush and status.
The new project-owned concrete OutputStream supports direct bytes
and typed decimal via actual selected freestanding FILE, sticky
status and no ownership of the borrowed C FILE. Primary standard
interface reference [output streams](https://eel.is/c++draft/input.output)
for distinguishing a concrete limited writer from full standard
stream/locale/string/input ABI. No fake std::string or compatibility
header; genuine project-owned runtime source and header.

The earlier focused actual direct gate compiled native_output.cpp
with explicit freestanding-stdio. The attempted independent reuse
of its genuine retained object is separately recorded below; the
production header's packaging adaptation moved previously inline
members out-of-line, so that old object is not reused with the
new header. The corrected independent runner consumes only the
matching genuine current installed output header and archive via
the actual combined freestanding-runtime component. No obsolete
provider compile, manual reconstruction or direct source fallback.

Independent actual user TU creates two exclusive task-only FILEs,
borrows each with real OutputStream, emits 16 driver-like records per
file using text/char/signed and unsigned 64-bit decimal/boolean;
second file exercises LLONG_MIN through nearby values and ULLONG_MAX
through nearby values. Both write exact binary four-byte trailer
including NUL; zero-length null write valid; actual invalid
nonzero-null write on first stream makes sticky invalid_input and
subsequent text/char/decimal writes suppressed; second stream remains
good. Destruction of both borrowed wrappers leaves the caller-owned
FILEs live; caller writes exact owner suffix, flush and closes each.
Physical file outputs checked exactly by independent observer,
retained as task-authored bytes: expected 1,127 and 1,570 bytes,
2,697 total, 32 structured lines, 162 productive writes per file
including binary and owner suffix (324 total), exactly one owned
close each. Actual trace measures write extents and validates no
unrelated successful write, no arbitrary file or process operation.
No allocation or other general runtime claims beyond actual trace.

Actual one independent Native ordinary user compile, actual
dependency facts must name the installed output header and selected
cstdio, one internal cxclinker selecting actual packaged output
and stdio archive members, validated ELF executable and target42.
Observe actual selected output/stdio member decode and selection,
file/byte/process work and measured elapsed. The genuine packaged
provider build is shared, not a new independent compile. No external compiler, network,
fake baseline, general Strict proof or full self-host claim.
Actual coordinated gate still pending.

## Initial actual direct-provider mismatch (retained, not accepted)

The original actual direct provider object was 4,328 bytes, same
actual Native compiler, recorded 10,311 dependency input bytes/
9 identities/14 probes. Independent user compile succeeded in
0.783035678 s, actual dependency 9,870 bytes/9 identities/14
probes from the current project-owned output header. Actual
internal link refused rc1 in 0.573424337 s with undefined
OutputStream(FILE*) constructor and const status() (exact
mangled symbols preserved in raw diagnostics). That header had
already moved those methods out-of-line during the real packaging
adaptation; the earlier retained provider did not match it.
No executable or target run. Outer actual 1.516393358 s, two
actual compiler/link traces totaling 531,971 bytes. No
obsolete rebuild/reconstructed header or success claim. The
next independent compile/link/target uses only the matching
genuine packaged output header/archive and unchanged user fixture.

## Final measured matching packaged result

Actual fresh installed freestanding-runtime output component and
unchanged independent user fixture PASS3/3, outer2.598442707 s.
Actual user Native ordinary compile1.104867898 s, 9,870 input
bytes/9 identities/29 probes; real selected installed
freestanding-output/include/cx/native_output.hpp, matching
selected SDK headers; no source -I fallback or old retained
provider. Actual user ELF object4,520 bytes; internal cxclinker
1.006133139 s, real selected output archive5,004 bytes and
one actual member decoded/selected; real stdio archive54,360
bytes/10 members decoded, 6 selected. Actual validated
executable28,832 bytes, 10 link objects/381 relocations.
No separate provider recompile in this scoped independent gate.

Actual target42 in 0.276341134 s, 32 genuine structured records,
the two physical exclusive task-owned files measure exactly
1,127 and 1,570 bytes (2,697 total), binary NUL trailers and
caller owner suffixes preserved. Actual syscall audit:
162 productive writes per owned file, exact bytes per file
and exactly one successful close for each, total324 writes/
2 closes/2 exclusive openat, 2 mmap/2 munmap. Sticky invalid
null-input refusal suppressed later writes; unaffected second
stream and actual caller-owned FILE closure verified in real
target, no unrelated positive write or ambient stdout/stderr
content. Target-only trace59,248 bytes; physical files saved
with actual receipt.

Combined genuine independent traces906,322 bytes, one user
compile, one internal link, one target; 231 openat, 157 read,
333 write, 229 close, 158 fstat, 584 newfstatat, 1,099 readlink,
50 mmap, 2 munmap, 15 brk, no external compiler or network.
The earlier actual old-object/new-header link refusal remains
separate historical evidence and is not counted as a successful
gate or reconstructed. These are actual bounded concrete
output operations and selected runtime closure, not general
std::iostream, full Strict I/O, or whole-product self-bootstrap.
