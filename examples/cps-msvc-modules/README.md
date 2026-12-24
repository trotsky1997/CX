# Consume an installed CPS named IFC

The consumer uses ordinary CPS dependencies and `native.modules`. The producer
sources declare the explicit chain `demo.core -> demo.middle -> demo.base` and
export constexpr values without a separate runtime library. Their real installed
IFCs belong at `prefix/lib/cxxmodules/demo.core.ifc`, `demo.middle.ifc` and
`demo.base.ifc`.

Supply real IFCs built with the compiler, SDK, CRT, language mode and
configuration declared in the two metadata files. The example records one
specific profile; use the actual producer/consumer identities for your install.
There is no generated IFC or binary placeholder in this example, and CX does not
build the producer implicitly. Missing or mismatched material returns an error.

Once that matching material is installed, from `consumer` use the normal entry:

```text
cx build --json
cx check --json
cx run
```

The real MSVC action passes `/reference` arguments for `demo.base`, `demo.middle`
and `demo.core` in dependency-first order and declares all three IFCs and the
metadata as inputs. The same action arguments are retained in the MSVC
compilation database. `../../docs/cps-installed-modules.md` describes explicit
graphs, cross-CPS selection and workspace propagation. Missing providers, cycles
or mismatched identities return errors.

All files here are source and install declarations. No IFC was generated and no
compiler, program or test was executed while adding them.
