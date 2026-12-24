# Native Cap’n Proto schema imports

The import graph preserves each local document identity, declaration path and source position. In the command-line tooling, an imported file must be inside the input schema directory or the explicit import root. Imported files are parsed once for each graph. The core graph API supports a caller-supplied source loader.

`cx capnp imports --from root.capnp` emits the original document graph. `cx capnp layout --from root.capnp` links reachable imported declarations into a schema document for the existing native layout engine, reporting both the generated type names and the original file/name/source point in `linkedDeclarations`. `cx capnp generate-bound --from root.capnp --namespace sample --out model.hpp` uses that same linked document to emit native C++ owning model types and wire descriptors.

Root declarations retain their names. Imported declarations receive unambiguous names as needed, and the linker maps field references, nested types and list elements to those names without changing field ordinals, defaults, declared IDs, or existing Cap’n Proto data layout rules. Unsupported or unresolvable imports and recursive owned-type graphs surface as existing schema/code generation errors. The graph does not resolve references by guessing a similarly named package.

The interface parser accepts explicit using/import declarations and dotted method parameter/result types. `cx capnp generate-interface` uses the same local loader and linked schema graph for generated request/result records, including list elements of imported structures. Interface inheritance continues to require a separate resolved implementation.
