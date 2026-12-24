# Public project usage and installed artifact exports

`cx cps export-project --from cx.toml --installation installation.json` retains
the existing explicit public-component export. Supplying `--artifacts build.json`
adds actual producer-report mappings to that same package descriptor:

```console
cx cps export-project --from cx.toml --installation installation.json --artifacts build.json --out installed/lib/cps/Core
```

For this form, `--out` is a directory. The command writes the returned `Core.cps`
file, combining public includes, definitions and dependencies with the installed
locations. It does not copy or build binaries. The report remains
`materialized=false`. The producer report must describe a successful build; the
caller must explicitly map every reported product identity to a public component
and an installed relative path. The installation mapping includes, for example:

```json
{
  "cps_path":"@prefix@/lib/cps/Core",
  "installedPath":"lib/libCore.a",
  "includePaths":{"support":"include"},
  "artifactDescription":{
    "components":{"Core":{}},
    "artifactMappings":[
      {"identity":"Core-debug","component":"Core","type":"archive","installedPath":"lib/libCore-d.a"},
      {"identity":"Core-release","component":"Core","type":"archive","installedPath":"lib/libCore.a"}
    ]
  }
}
```

The actual public component name comes from the selected manifest. Reported
Debug/Release products become standard component configuration overrides in the
primary `.cps` file. PE shared-library mappings use type `dylib`; an explicit
`importLibrary` mapping becomes CPS `link_location`, while the DLL remains its
runtime `location`. Type conflicts, duplicate component/configuration products,
unmapped identities and paths escaping the installation mapping are errors.
The normal `cps resolve` and ordinary installed dependency paths read the same
descriptor; no nonstandard appendix reader is required.

`cx cps cmake-target --from installed/Core.cps --component Core --cmake-target
Example::Core --out CoreTargets.cmake` emits an actual CMake imported target.
Without `--configuration` it uses the package's declared configurations; an
explicit configuration narrows that choice. It resolves each selected closure,
emits configuration-specific locations and compile/link usage, and represents the
target's own library through `IMPORTED_LOCATION`/`IMPORTED_IMPLIB` rather than
duplicating it in its interface link list. The first supported mapping uses
absolute installed paths. Multiple default roots, type changes, unmapped target
names or usage fields without an implemented CMake mapping return clear errors.
The existing aggregate `cps cmake` exporter remains available for its established
relocatable interface mapping.

`cx cps relocatable-usage --from installed/Core.cps --component Core
--install-prefix installed` renders the resolved path-valued usage as explicit
`@prefix@` declarations. Absolute include, library, module-metadata, runtime and
tool paths must be contained by that prefix. Plain library names and opaque
compiler/linker flags keep their original meaning. This command writes metadata;
it does not promise arbitrary embedded flag-path translation or materialize an
installation.
