# Explicit dependency reports in normal MSVC planning

`cx msvc dependency-report --from report.json --root <project>` reads a bounded
explicit local MSVC `Version`/`Data` or P1689 `version`/`rules` document and
returns `cx-msvc-dependency-report/1`. Source and object output remain separate;
absent paths stay null. Logical module names retain partitions. Named imports,
header units, includes and unknown producer fields remain distinct.

The existing `cx msvc dependencies` and actual compile result collection retain
their legacy MSVC dependency fields, with the normalized report appended as
`dependencyReport`.

Normal `cx msvc plan`, `build`, `check` and `compdb` requests accept an explicit
`dependencyReport` on each `modules.units[]` declaration:

```json
{
  "source":"src/main.cpp",
  "object":"out/main.obj",
  "dependencyReport":"reports/main.json"
}
```

The value may be a local report path or an already loaded report object. File
paths use the module project directory and become compiler action inputs. The
matching report supplies real named imports to the existing module graph, so
its existing provider ordering, cycle and missing-provider errors apply. Found
include paths become dependency inputs without forcing them into the source.
Conflicting source/object/provider identities or BMI paths produce an error.

A report can provide `name`, `interface` and a declared IFC output when those
facts are present. If it omits interface status, the unit must explicitly state
`interface`. Required external modules still need existing ABI-bound
`externalModules`, and header units still need explicit `headerUnits` material
with the selected compiler ABI. The report does not authorize an arbitrary
reported BMI for this compiler or configuration. The normal manifest source
scanner remains available; this explicit report input is a local module
request path and does not run a dependency scanner or compiler during planning.
