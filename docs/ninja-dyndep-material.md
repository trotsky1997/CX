# Existing Ninja dyndep material

The normal `cx migrate ninja` and `cx project generate ninja` frontends consume explicitly
available local Ninja dyndep files before lowering the selected graph. The
material must already exist inside the declared Ninja build tree and be named
as an explicit, implicit or order-only input of each edge using its `dyndep`
binding. No scan rule or other Ninja recipe is executed to obtain missing data.

```ninja
rule generate
  command = python3 generator.py seed.txt generated.cpp generated.hpp
rule compile
  command = c++ -std=c++20 -I. -c $in -o $out
rule link
  command = c++ $in -o $out
build generated.cpp: generate seed.txt | generator.py || generated.dd
  dyndep = generated.dd
build generated.o: compile generated.cpp || generated.dd
  dyndep = generated.dd
build app: link generated.o
default app
```

The existing `generated.dd` can describe:

```text
ninja_dyndep_version = 1
build generated.cpp | generated.hpp: dyndep | extra.txt
  restat = 1
build generated.o: dyndep | generated.hpp config.hpp
```

The generator's newly declared header output and additional material input become
real native generator outputs/inputs. The compile edge consumes that producer
through its ordinary generated-source/header closure. Additional existing headers
remain target material, and declared compiled prerequisites become existing
native build dependencies rather than being inserted into the link operand list.

## Binding and source locations

The frontend keeps an owned copy of each edge and uses `parse_dyndep` plus
`bind_dyndep` to bind records through actual graph-output identity. Explicit
command inputs and outputs retain their original `$in`/`$out` behavior; dyndep
additions are implicit. Original parser edges are not mutated.

Material is loaded on the selected dependency closure, including dependencies
introduced by dyndep. An unrelated target with a missing dyndep file does not
force a load. A loaded file still has to describe its expected bound edges
consistently; unknown, missing or repeated records and conflicting outputs retain
the parser/binder's errors.

Every added path retains its `.dd` line and column. The Ninja binding also keeps
its original binding location. Generator and target provenance records the
material, record and added-path origins, `restat`, and that no producer was
executed. The existing path loader retains source/build boundaries and indirect
path refusal. Separate build-tree material is captured as a virtual configured
file under `cx-generated/ninja/<profile>/dyndep`, so an exported candidate does
not refer to an uncopied external build-tree file.

## Supported boundary

The initial supported subset consists of C/C++ source/header and ordinary data
dependencies, declared static generator outputs, and compiled build
prerequisites that the existing native graph can represent. Static generators
continue to use explicit argv and declared files. Shell bodies and compiled
build-stage tools retain their existing refusal. Execution of exported native
generator actions still requires `--allow-tools`.

An additional compiler/link output cannot be translated into a generic generator
artifact. Such outputs are refused at their `.dd` output location. BMI/header-unit
inputs such as `.pcm`, `.ifc`, `.gcm`, `.mod` and `.smod` also fail at their dyndep
location because this Ninja lowering has no corresponding explicit native
module provider. This does not claim general C++/Fortran dynamic module support.
Dyndep combined with Ninja validations needs an explicit native rule and is
refused at its binding location.

Existing material captures one dependency graph. If the file has a declared
scanner producer, that producer remains an unrepresented configuration
regeneration constraint; it is not converted into a native scan action and no
freshness is claimed. Missing material fails instead of attempting the scanner.
A later change in dynamic graph contents requires re-migration. This stage does
not introduce a live Ninja dyndep scheduler into native builds.

## Native restat observations

`native.generators.actions[].restat` is an optional boolean, default false.
Ninja's `restat` binding, including `restat = 1` added by dyndep, reaches this
field for lowered generator actions.

When enabled, the native runner observes declared output existence and mtime
immediately before and after the action. Its `restat` result records each
observation, `changedOutputs`, `unchangedOutputs` and whether observations were
complete. A new/removed output or a changed mtime counts as changed. Unknown
observations conservatively count as changed. The basis is `output-mtime`;
contents are not read or hashed to make this decision, and output timestamps
are not rewritten.

This preserves the actual restat observation and allows callers to consume it.
The existing generator runner still executes its declared action sequence;
`generatorPruning = false` makes that scope explicit. Native compiler consumers
retain their existing material/cache behavior. Default generator execution and
the existing permission requirement remain unchanged.

## Unit and CLI source

`tests/ninja_dyndep_material.cpp` is an independent-main unit source. It consumes
the real Ninja parser and lowerer, checks owned edge binding, native generator
inputs/outputs, build-only dependencies, mandatory tool permission and timestamp
report composition. Its optional first argument selects the fixed fixture root;
the default is the adjacent `fixtures/ninja_dyndep` directory.

`tests/ninja_dyndep_material.py --cx PATH_TO_CX` contains migration/generator-plan
CLI cases for the supported path, selected-closure behavior, missing material,
BMI outputs/inputs, validations, declared-input requirements, scanner constraints
and separate build-tree material. It launches no Ninja recipes, C/C++ compilers
or generated applications. `tests/fixtures/ninja_dyndep` contains the static graph
and dyndep material used by those sources.

The implementation and test sources were written without compiling or running
them in this development stage. No runtime observation or completed migration
validation is claimed.
