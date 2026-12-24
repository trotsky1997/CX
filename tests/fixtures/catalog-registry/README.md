This fixed fixture set is for `tests/catalog_registry.cpp`.

`mixed-view.json` contains a few observed versions, providers, registries and
variants, plus a native observation whose embedded index path is untrusted.
`native/index.json` provides an original native-index location for the source
selection tests. Its opaque source marker is a literal placeholder; no payload
is present, and the unit cases never invoke payload consumption or digest work.

The C++ test executable links the normal CX implementation objects without the
CLI `main.cpp`. Its sole argument is this fixture directory. The source covers
source-qualified lookup, ambiguity, exact revision/variant selection,
metadata-only refusal, explicit adapter/native-index delegation, retained
selection metadata and the unchanged old `cx-index` opening path.

The tests have been authored only. They have not been compiled or executed.
