# Canonical Conda file artifact identity

01.27/01.29 importer slice. Actual native collector source
`src/catalog_collect_conda.cpp` emits format, filename, subdir, build and
build_number in revision, format/subdir in variant and metadata size. Its
CollectionBuilder emits a registry-qualified native file identity and
copies revision/variant into the package. For newly represented exact
native identities only, canonical SQLite records the artifact key (filename)
under the existing variant/revision, with source-emitted build number and
nullable size. No independent package-revision token or artifact URL has
been supplied; those remain unknown/null. The repodata source path is not
a binary download locator. Same filename in a different subdir, or a
different file format, is a different artifact. Conflicting coordinate or
immutable size evidence rejects the staged transaction. An existing
archived stable record with no artifact association remains unchanged
rather than rewriting its published identity. Older reduced fixtures
without nativeId keep their prior behavior.

Primary [Conda package specification](https://docs.conda.io/projects/conda-build/en/stable/resources/package-spec.html):
platform subdirectories and repodata file identities distinguish package
formats and builds. The represented build number is the value supplied by
the existing collector, not independent upstream verification. Metadata-only
and denied material authorization remain independent from artifact identity.
No payload fetch, installation, upstream access, or actual HTTP parity.

Unit `python3 -I cx-index/db/tests/test_conda_artifact.py -v`;
independent SQL ancestry and pinned export:
`python3 -I cx-index/db/tests/test_conda_artifact_trace.py -v`.
Fixed native-shaped local fixture, actual SQLite. Actual Linux SQLite 3.55.0: unit 1/1, independent SQL
ancestry/export trace 1/1, affected existing Conda lifecycle and generic
identity regressions 3/3 passed.
