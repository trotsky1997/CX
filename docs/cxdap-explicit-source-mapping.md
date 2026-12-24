# CXDAP explicit local source mapping

The normal own-backend debug configuration now forwards the caller's sourceMap
prefix object into CXDAP. Prefix rules are consumed by the adapter's actual
DapLoadedSources path through DapSourceMapping. They are not native Engine
inputs; Cpp2 map metadata remains a separate capability.

Rules use component boundaries, slash normalization and longest recorded
prefix selection. Destinations remain relative to or inside the explicit
local session root. Prefixes with parent traversal, duplicate prefixes and
nonlocal destinations retain the existing error boundaries. Raw recorded
identities that cannot produce a supported local path remain metadata.
No filesystem access is performed by source-prefix resolution.

Explicit sourceMap alone can now produce a Source.path for a known recorded
source. This lets loadedSources, stackTrace and breakpointLocations use the
selected local naming convention without reading that source file. Content
is a separate explicit sourceFiles registration, including empty in-memory
content. A map-only Source has no content sourceReference, and source requests
cannot manufacture a body for it.

Registered content references are positive and scoped to the session's source
snapshot. Standard source requests and breakpointLocations accept the same
registered path/reference identity. When both path and reference are supplied
they must identify the same registered source. Mapped local paths resolve back
to their actual recorded identities, including owned aliases of one selected
file. Unknown references and mixed path/reference pairs return an error.

Standard stackTrace overlays the exact Source descriptor from loadedSources
onto a frame only after its existing native main-image and line-material
mapping succeeds. Source references, explicit content and recorded identity
stay consistent across these requests. Breakpoint locations list supported
material candidates; setBreakpoints continues to report unsupported native
installation rather than claiming a verified breakpoint.

Unit source covers explicit map-only metadata, content references and mismatches,
component-prefix behavior, source aliases and actual DAP request routes using
fixed local artifacts and an injected Engine. No source file is opened from a
recorded path or a map rule. No tests, compilation or target process was run
while writing these sources.
