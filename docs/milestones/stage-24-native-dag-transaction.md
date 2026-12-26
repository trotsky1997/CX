# S24 Native DAG generation and failure transaction

The explicit ordinary Native local DAG route accepts only the current
trusted, selected local package scope. It does not claim Strict safety
for cross-package machine code whose ownership body proof is not
available. The previous independent default Native Strict route remains
distinct; no Hosted compiler or driver fallback is added. Package
dependencies are scheduled by the actual validated action DAG and its
single worker budget. The action scheduler joins active workers before
unwinding; no pending dependent is admitted after observed cancellation.

The whole attempt reserves a unique task-owned private generation
directory under .cx/native-dag, with exclusively named staged direct
children. Each object is physically regular, nonempty, <=256 MiB and
validated as a little-endian ELF64 x86-64 relocatable container, using
the real bounded 64-byte header and section-header rows (<=4096,
checked file extents and section-name indices). This is only a narrow
physical object gate, not a decoder replacement or a Strict claim. The
actual independent CXC native link still validates decoded inputs and
final image and emits a fresh physical link receipt. No external linker,
checksum verification or malformed execution is used.

The attempt declares required artifact names, rejects directory or
symlink outputs, unexpected files, missing declared products and
over-budget publication (16384 files, 2 GiB actual bytes). Only after
all scheduled actions succeed does one directory rename publish the
complete generation under its final name. A failure removes only its
own uncommitted attempt after worker quiescence; earlier committed
generations are not read, replaced or used as fallback. The actual
program launches only from the published generation. Raw compiler/link
facts retain their real staging provenance without forged paths.

The direct transaction and ELF metadata shape unit uses only controlled
small inert data (never executed or passed to the linker). The
independent CLI source in tests/s24_native_dag_transaction_cli.py
creates actual three local package sources; actual internal link/run42,
then semantic compile failure, then valid-source unresolved symbol link
failure, and actual recovery. It asserts terminal scheduler observations,
no downstream starts after cancellation, no new or pending generation,
exact preservation of earlier committed bytes/lock, and fresh successful
physical output. The single shared S24 CX build and actual acceptance completed.

ELF header and section-layout reference (System V ABI):
https://gabi.xinuos.com/elf/02-eheader.html
https://gabi.xinuos.com/elf/03-sheader.html


## Measured acceptance

Sole production CX build: 12/12 actual actions, exit zero,
41.722538104 s. The direct transaction/ELF extent unit compiled and ran
with rc0/0 (2.797429773 s compile; 3.297650 ms execution). The final
independent actual CLI runner passed all five observations in
0.403205869 s: real package lock rc0 0.032192489 s; actual internal link
and run42 0.089773168 s; actual compile rejection rc1 0.064611139 s;
actual unresolved-symbol link refusal rc1 0.073287077 s; actual recovery
run42 0.074848198 s.

The compiler failure reported undeclared name: two actions actually
started with peakActive=2, one finished successfully, one failed, and
app compilation plus final link were skipped (both start ordinals null).
The failure ordinal was 4, both started actions had terminal finish
ordinals and neither dependent started. The separate valid-source
missing-definition link refused with actual CX4010 for value: all three
package compile actions succeeded, final link failed, peakActive=2,
failure ordinal 8. In both cases no executable/output receipt, no new
or lingering pending generation, unchanged earlier committed executable
bytes, and unchanged lock were observed. Recovery ran the newly
published generation, not the earlier executable. No malformed object
was executed and no ordinary cross-package build was labeled Strict.
