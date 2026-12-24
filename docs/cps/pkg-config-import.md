# Importing an explicit local pkg-config declaration

`cx cps pkg-config-import --from ./Local.pc --out ./Local.cps --json` parses the
supplied file and writes a CPS 0.15 descriptor. The report on stdout contains that
descriptor plus source and conversion metadata. `--name` overrides the package
name (otherwise the file stem); `--component` changes its default `main` component.
No package discovery, `pkg-config` process, shell command or installation runs.

The initial mapping supports bounded `${variable}` expansion, `$$`, quoted flag
tokens and continued lines. Absolute `-I` paths, `-D` definitions and the remaining
GNU compile flags become the component's public usage. GNU `Libs` flags preserve
their order. Public `Requires` entries become declared CPS package requirements;
comparisons such as `Other >= 1.2, Other < 2` use the same version-expression
consumer as ordinary installed CPS dependencies. Supply the required local CPS
descriptors through the normal `--from`, `--prefix` or dependency `paths` fields.

`Libs.private` produces an additional `main-private` component and an explicit
`main-static` entry point. The default `main` does not acquire private libraries.
For example:

```console
cx cps resolve --from ./Local.cps --component main-static --backend gnu
```

The source may describe unbuilt libraries. Importing its declaration grants no
material or execution permission. Expanded absolute paths are recorded as
`relocatable=false`; use the workspace installation exporter when an actual
relocatable installation mapping is available. GNU raw link flags are identified
as `pkg-config-gnu-flags`; this mapping does not translate them into MSVC flags.
Relative include/search paths, literal library file operands, framework operands,
nonempty `Requires.private` and `Conflicts` require a separate explicit mapping
and return an unsupported error. Undefined/cyclic variables, unterminated quoting
and exceeded byte/flag bounds return errors with the local source identity.

The existing `cx cps pkg-config` export uses the resolved public/private split,
so link-only dependency libraries are emitted through `Libs.private` while the
public compile interface stays in `Cflags`.
