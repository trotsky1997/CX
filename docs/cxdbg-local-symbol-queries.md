# CXDBG local symbol, type and DIE queries

DebugMaterials now owns immutable indexes over the explicitly supplied program
and symbol bytes. ELF64 loading exposes .debug_info alongside .debug_abbrev
and .debug_str and builds the existing common-form DWARF DIE index. PE/PDB
loading feeds the actual MSF/DBI/module records, TPI types and selected PE
section table into SymbolLookup. Existing line ranges remain available when
a new index reports an unsupported form or missing material.

The normal symbols command accepts one query mode:

    cx dev debug symbols --program owned.exe --symbols selected.pdb --symbol demo --json
    cx dev debug symbols --program owned.exe --symbols selected.pdb --symbol-prefix de --json
    cx dev debug symbols --program owned.exe --symbols selected.pdb --type-index 0x1000 --json
    cx dev debug symbols --program owned --die-offset 0x10 --json

The existing explicit root/directory and selected-file confinement still
apply. Embedded PDB/source paths remain data and are not opened. The numeric
inputs accept unsigned decimal or 0x forms. Name, type and DIE modes are
exclusive with one another and with existing line/range/table/address modes.
Queries return actual record data, a finite result window and explicit
unavailable/empty/truncated results. The default maximum is 256 results.

PDB symbol results retain section offset, optional length, record/stream/module
identity and actual section-derived RVA. Preferred VA is the PE image's
preferred base plus RVA; it is not evidence of a loaded process address.
Type queries return the supported pointer/modifier/argument/procedure record
shapes. Unknown records retain their unsupported classification and byte count.
Built-in type codes absent from TPI records are not fabricated as layouts.

DIE offsets identify the abbreviation-code byte in .debug_info. Results
include parent/child DIE offsets, unit offset/index and decoded scalar/string
attributes with their forms. Name matching uses actual DW_AT_name/linkage
attributes. Simple subprogram address queries consume supported direct
low_pc/high_pc address-or-constant ranges. Range-list/indexed/supplementary
forms and incomplete type layouts do not gain invented address/type data.
The actual consumer also corrects string-offset resolution and data1/flag
widths in the first DIE reader's common-form path.

The existing --offset line query also includes a symbolLookup result in its
reported offline address space. No runtime relocation is inferred.
Function names are selected only from an unambiguous actual PDB procedure
range or supported DWARF subprogram range; public data symbols do not become
stack function names.

CXDAP's existing cxdbg/symbols request consumes optional name/prefix,
typeIndex, dieOffset or dwarfDies arguments, with limit from 1 to 4096.
cxdbg/offsetToSource includes the same address-symbol result. Standard
stackTrace uses a function name only after the existing Engine has supplied
matching main-image identity and offline address-kind/offset evidence.
Raw PC/register/return-address data and unknown frames remain unchanged.
No variable memory, evaluation, attachment or source-breakpoint support is
implied by the presence of type/DIE records.

cxdbg-symbol-queries and cxdap-symbol-materials unit sources construct fixed
ELF/DWARF and PE/MSF/DBI/TPI/module bytes. They exercise actual material loading,
CLI query consumers, normal DAP launch/configuration requests over an injected
Engine, mapped source/stack descriptors, unsupported indexes and omissions.
Existing individual DIE/PDB/source-mapping unit sources are registered too.
No compilation, tests, target process or debugger execution was performed.
