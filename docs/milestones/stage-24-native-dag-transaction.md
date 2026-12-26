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
physical output. Actual results await the single shared S24 CX build.

ELF header and section-layout reference (System V ABI):
https://gabi.xinuos.com/elf/02-eheader.html
https://gabi.xinuos.com/elf/03-sheader.html
