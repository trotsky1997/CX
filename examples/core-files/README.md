# Native files and model values

This C++29 Strict project imports `cx.fs` and `cx.core.model`, without textual
Core/Model/FS headers or a standard-library module. The separate `cxcore-fs`
0.1.0 and `cxcore-model` 0.3.0 packages both depend on Core 0.7.0. Core itself
does not depend on files, Model, or JSON. Model 0.3.0 retains the 0.2.0 bridge
implementation and changes its manifest to select Core 0.7.0; older releases
and their materials remain unchanged.

Use a matching local CXC SDK selected by `CX_CXC`, from this directory:

```sh
cx add cxcore-fs@0.1.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

The example decodes owning Text/Path model fields, writes the 12 exact bytes
of `A`, NUL, `小`, `满`, and `🚀`, then flushes/closes, reads text, and copies
the file back to an owning buffer with a three-byte caller-owned scratch.
It checks model schema output, Unicode scalar length, a closed-file error,
and a rejected NUL path's field location and byte offset without echoing input.

The **only file created or truncated** is `.cx/core-files-小满.bin`, under
this project's existing build directory. The fixed JSON path is checked before
open. It is deliberately left in place so repeated `cx run` calls can reuse
the same private example file; this is not a general command accepting paths
from users. No directories are created by the File API. Flushing C stdio
buffers does not promise durable storage, atomic replacement, containment,
or rollback after errors.

The module's exported `extern "C++"` definitions have the same ordinary C++
entity attachment as the header. `File`'s stdio primitives remain private;
module export does not expose raw handles or bypass C++ access checks.
