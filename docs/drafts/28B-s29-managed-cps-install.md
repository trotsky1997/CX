# S29 Native CPS managed installation

The canonical material-install operation is explicit and local:
cx interop cps install --from SOURCE.cps --prefix PREFIX
--component api --configuration Release --target linux-x64 --json.
The existing S28 model operations remain metadata-only; the reported
Native installation capability is a distinct material scope. No backend
selection, ambient search, download, arbitrary installation mapping,
external subprocess, implicit ordinary downgrade or legacy install-package
route participates.

The supported material scope is a single local relocatable package with
selected interface and C ABI static archive components and an internally
resolved component closure. The selected descriptor is projected to the
actual component/configuration closure; unselected components and their
files are not installed. CPS module means a dynamic plugin, not a C++
named-module BMI, and is not accepted here. Header material is copied
only from explicit component file_sets of type includes and exact selected
@prefix@ include roots. Archive location is explicit @prefix@ material;
ordinary bounded GNU archives must have actual little-endian x86-64
relocatable ELF members and a structurally valid bounded symbol index.
The actual Native linker, not this structural installer check, validates
the full consumed object/link image. No source/lifetime proof is implied.
Raw compile/link flags, unsupported runtime features, arbitrary system paths,
external dependencies and unknown physical components are refused.

The dedicated destination must be disjoint from the source prefix, with
an existing ordinary parent, and be either absent or a managed installation
of the same package. Physical opens are bounded and nofollow. Before a
replacement, the prior receipt must correspond to the actual projected
descriptor and exact file and directory closure; unrelated or symlinked
entries are rejected, not overwritten. All selected bytes are prepared
before publication in a unique private sibling directory, with actual
byte comparison (not hash validation or timestamp trust). Identical
installation performs zero writes and zero publication; on change only
new/changed material bytes are copied and unchanged material is reused
via same-filesystem hard links to the verified prior files. New publication
uses no-replace rename; update uses Linux atomic directory exchange with
no non-atomic fallback. Old verified files and empty directories alone
are cleaned up after a successful exchange. A failure before publication
leaves the prior valid prefix unchanged, with no partial installed success.

The durable .cx-cps-install.json receipt identifies the actual relative
descriptor, package/version, target, selected components/configurations,
and actual paths, roles and byte extents. It identifies an installed
material set, not Strict body authority. The consumer revalidates its
actual selected closure and uses only the explicit installed prefix in
the ordinary Native route. Installation work materialFiles/materialBytes,
comparedFiles/comparedBytes (prior material files and bytes actually
read for content comparison), copiedFiles/copiedBytes, reusedFiles,
publicationCount exclude metadata writes. Actual metadataFilesWritten, metadataBytesWritten,
metadataFilesReused separately identify generation metadata work. All are actual operating work,
not estimated syscall counts. Other unit/actual observer gates distinguish
real Native archive generation and explicit ordinary usage from Strict
rejection of unproved imported body. The installer gate independently
covers actual header-only installation, byte identity despite equal size
and mtime, no-change, symlink and unrelated prefix refusal, and no
subprocess or ambient material search.

Official [CPS v0.15 package schema](https://cps-org.github.io/cps/schema.html)
defines relocatable cps_path, archive location and explicit file_sets.
[Configuration merging](https://cps-org.github.io/cps/configurations.html)
permits piecemeal component/configuration installation. The
[prefix determination rules](https://cps-org.github.io/cps/searching.html)
ground the installed descriptor path. Current explicit local scope does
not claim general system package-manager installation, archive formats
outside the bounded supported GNU/Native layout, or dynamic/foreign usage.
Actual executed test timing and material counts will be recorded after
the uniquely shared product build and genuine integration tests.

