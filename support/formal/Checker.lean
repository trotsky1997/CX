-- SPDX-License-Identifier: Apache-2.0
-- Lean 4.19. Run with an empty project search path. Candidate modules are
-- NEVER imported into the verifier, including their initializers/extensions.
import Lean
import Lean.Replay

open Lean

private def result (status message : String) (axioms : Array String := #[]) : Json :=
  Json.mkObj [("status", toJson status), ("message", toJson message), ("axioms", toJson axioms)]

-- This is a deliberately small declaration language. Check syntax BEFORE
-- elaboration, independently of the kernel check below. In particular, an
-- ordinary source file cannot register custom parsers, plugins or commands.
private partial def forbidden : Syntax → Bool
  | .atom _ s => ["unsafe", "partial", "@[", "run_tac", "run_elab", "native_decide",
                  "native_decide!", "+native", "deriving", "extern"].contains s
  | .node _ _ args => args.any forbidden
  | _ => false

private def allowed (cmd : Syntax) : Bool :=
  [`Lean.Parser.Command.declaration, `Lean.Parser.Command.namespace,
   `Lean.Parser.Command.section, `Lean.Parser.Command.end, `Lean.Parser.Command.variable,
   `Lean.Parser.Command.universe, `Lean.Parser.Command.open,
   `Lean.Parser.Command.moduleDoc].contains cmd.getKind && !forbidden cmd

private def scan (env : Environment) (files : List String) : IO Json := do
  let mut rows := #[]
  for file in files do
    let ctx := Parser.mkInputContext (← IO.FS.readFile file) file
    let (header, start, errors) ← Parser.parseHeader ctx
    if errors.hasErrors then return result "failed" s!"{file}: invalid import header"
    let deps := Elab.headerToImports header
    if deps.any (·.runtimeOnly) then return result "blocked" s!"{file}: runtime import"
    let mut state := start
    repeat
      let (cmd, next, messages) := Parser.parseCommand ctx { env, options := {} } state {}
      if messages.hasErrors then
        return result "failed" s!"{file}:{(ctx.fileMap.toPosition state.pos).line}: invalid syntax"
      if cmd.isOfKind `Lean.Parser.Command.eoi then break
      unless allowed cmd do
        return result "blocked" s!"{file}:{(ctx.fileMap.toPosition state.pos).line}: command or execution hook outside the proof profile ({cmd.getKind})"
      state := next
    rows := rows.push (deps.map fun i => i.module.toString)
  return Json.mkObj [("imports", toJson rows)]

-- Inspect both roots in the replayed environment. Continue through the type
-- of an axiom as well: allowing one name must not implicitly allow its premises.
private partial def dependencies (env : Environment) (claim proof : Name) : IO Json := do
  let mut visited : NameSet := {}
  let mut names := [claim, proof]
  let mut axioms := #[]
  repeat
    let name :: rest := names | break
    names := rest
    if visited.contains name then continue
    visited := visited.insert name
    let some ci := env.find? name
      | return result "unsupported" s!"unresolved dependency: {name}"
    if ci matches .axiomInfo _ then axioms := axioms.push name.toString
    for dep in ci.getUsedConstantsAsSet do
      if !visited.contains dep then names := dep :: names
  return result "passed" "" axioms

private def audit (base : Environment) (claim proof : Name) (expected : Bool)
    (files : List String) : IO Json := do
  let mut env := base
  for file in files do
    let (data, _) ← readModuleData file
    let mut fresh : Std.HashMap Name ConstantInfo := {}
    for ci in data.constants do
      if fresh.contains ci.name || (env.find? ci.name).isSome then
        return result "unsupported" s!"{file}: duplicate declaration {ci.name}"
      -- Drop compiler-only definitions such as ._cstage1. Anything that
      -- actually referred to an omitted declaration will fail kernel replay.
      if ci.isPartial || ci.isUnsafe then continue
      fresh := fresh.insert ci.name ci
    -- Only declarations pass between the elaborator and verifier. Replay
    -- checks their bodies in dependency order against the kernel at trust 0.
    env ← env.replay fresh
    if file == "Spec.olean" then
      let some (.defnInfo d) := fresh[claim]?
        | return result "failed" s!"{claim} must be a definition in Spec"
      unless d.levelParams.isEmpty && Kernel.isDefEqGuarded env {} d.type (mkSort .zero) do
        return result "failed" s!"{claim} must be a closed named Prop"
      if expected && !Kernel.isDefEqGuarded env {} (mkConst claim) (mkConst `CXGenerated.claim) then
        return result "failed" "specification differs from the extracted proposition"
    if file == "Proofs.olean" then
      let some (.thmInfo d) := fresh[proof]?
        | return result "failed" s!"{proof} must be a theorem in Proofs"
      unless d.levelParams.isEmpty && Kernel.isDefEqGuarded env {} d.type (mkConst claim) do
        return result "failed" s!"the type of {proof} differs from {claim}"
  dependencies env claim proof

unsafe def main (args : List String) : IO Unit := do
  let report ← try
    match args with
    | "scan" :: files =>
      enableInitializersExecution
      let env ← importModules #[{ module := `Std }] {} (loadExts := true)
      scan env files
    | "audit" :: claim :: proof :: expected :: files =>
      let env ← importModules #[{ module := `Std }] {} (trustLevel := 0)
      audit env claim.toName proof.toName (expected == "yes") files
    | _ => pure (result "error" "invalid checker invocation")
  catch e => pure (result "unsupported" (toString e))
  IO.println report.compress
