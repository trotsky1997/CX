# Editor project configuration

The explicit project configuration command returns a read-only `cx-editor-project/1` document for the project root supplied by the caller. It reads the declared `cx.toml` through the manifest reader and validator. It does not plan or run compilation, create a compilation database, build an index, access the network, or open paths supplied in request parameters.

The response contains the normalized root, project metadata, targets, dependency declarations, language/source mapping defaults, compile context hints, declared debug profiles, and provider requirements. Target and toolchain declarations are preserved as metadata so MSVC and CXC configuration can remain distinct. A workspace response lists its declared member references without opening each member.

`compileContexts.database` advertises `.cx/compile_commands.json` and `compile_commands.json` as conventional locations. These paths are suggestions; the command does not inspect them. The default source mapping is regex mode over common C and C++ source/header locations, with manifest-declared source entries included when present. Provider facts follow `cx-editor-facts/1`; semantic types are expected from the provider rather than inferred from source text.

Configuration details are descriptive only. The response does not establish that a compiler, SDK, dependency, output path, debug profile, or compile database exists or is usable. Environment values under names indicating secrets are redacted in exposed metadata.
