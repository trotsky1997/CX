import Graph
import Output
import Boundary
import Exits
import Modules

/-! The same small initializers produce a Cpp2 fixture and its proof
    obligation. Tests never execute the ill-initialized programs. -/
namespace Cpp2.Cases

inductive Expr where
  | literal (n : Nat)
  | addSelf (n : Nat)
  deriving Repr

def Expr.render (variableName : String) : Expr → String
  | .literal n => toString n
  | .addSelf n => variableName ++ " + " ++ toString n

def Expr.operation : Expr → Source
  | .literal _ => .compute [] 0
  | .addSelf _ => .compute [0] 0

inductive Example where
  | localInit (e : Expr)
  | outInit (e : Expr)
  | branching (left : Expr) (right : Option Expr)
  | relay (e : Expr)
  deriving Repr

def startMain := "main: () -> int = {\n    local: int;\n"
def finishMain := "\n}\n"

def Example.render : Example → String
  | .localInit e =>
    startMain ++ "    local = " ++ e.render "local" ++ ";\n    return local;" ++ finishMain
  | .outInit e =>
    "fill: (out value: int) = {\n    value = " ++ e.render "value" ++ ";\n}\n\n" ++
    startMain ++ "    fill(out local);\n    return local;" ++ finishMain
  | .branching left right =>
    "fill: (out value: int, first: bool) = {\n    if first {\n        value = " ++
    left.render "value" ++ ";\n    }" ++
    (match right with
     | none => ""
     | some e => " else {\n        value = " ++ e.render "value" ++ ";\n    }\n    value += 1;") ++
    "\n}\n\n" ++ startMain ++ "    fill(out local, true);\n    return local - " ++
    (if right.isSome then "42" else "41") ++ ";" ++ finishMain
  | .relay e =>
    "fill: (out value: int) = {\n    value = " ++ e.render "value" ++ ";\n}\n\n" ++
    "relay: (out result: int) = {\n    fill(out result);\n}\n\n" ++
    startMain ++ "    relay(out local);\n    return local - 42;" ++ finishMain

def atPhase (phase : Phase) (op : Source) (next : List PC) : Row :=
  ⟨⟨op, next⟩, [phase.only]⟩

def ret : Row := atPhase .ready (.returnFrom [0]) []
def publish : Source := .call [⟨0, .output⟩] none

/-- The one-slot certificates model the first assignment at the definition,
    then check each output handoff starting with fresh caller storage.
    A missing branch leaves the join's required readiness unproved. -/
def Example.obligations : Example → List (List Row)
  | .localInit e => [[atPhase .empty e.operation [1], ret]]
  | .outInit e => [[atPhase .empty e.operation [1], ret], [atPhase .empty publish [1], ret]]
  | .branching left right =>
    [[atPhase .empty (.observe []) [1, 2],
      atPhase .empty left.operation [3],
      atPhase .empty (right.map Expr.operation |>.getD (.observe [])) [3],
      atPhase .ready (if right.isSome then .compute [0] 0 else .observe []) [4],
      ret],
     [atPhase .empty publish [1], ret]]
  | .relay e =>
    [[atPhase .empty e.operation [1], ret],
     [atPhase .empty publish [1], ret],
     [atPhase .empty publish [1], ret]]

def Example.check (exampleCase : Example) : Bool := exampleCase.obligations.all verify

theorem cases_sound {e : Example} (h : e.check = true) :
    ∀ table ∈ e.obligations, Certificate (graph table) (invariant table) := by
  intro table member
  exact verify_sound (List.all_eq_true.mp h table member)

def examples : List (String × Example) := [
  ("local_read", .localInit (.addSelf 1)),
  ("out_read", .outInit (.addSelf 1)),
  ("out_branch", .branching (.literal 41) (some (.literal 17))),
  ("out_partial", .branching (.literal 41) none),
  ("out_nested", .relay (.literal 42))]

theorem classification :
    examples.map (fun item => item.2.check) = [false, false, true, false, true] := by
  decide

def first : Facts := fun _ => Phase.ready.only
def second : Facts := fun _ => Phase.empty.only

/-- A rule that treats "one path initialized" as "all paths initialized"
    would allow a later read on the missing branch. -/
theorem join_rejects_partial :
    let read := Source.observe [0]
    (read.check first || read.check second) = true ∧
    read.check (join first second) = false ∧
    (run (lower read) (fun _ => .empty)).isSome = false := by decide

theorem same_argument_is_not_two_objects :
    (Source.call [⟨0, .output⟩, ⟨0, .input⟩] none).check first = false ∧
    (Source.call [⟨0, .output⟩, ⟨1, .input⟩] none).check first = true := by decide

theorem preserve_category :
    let read := Source.observe [0]
    let borrow := Source.call [⟨0, .forwardBorrow⟩] none
    let consume := Source.call [⟨0, .forwardConsume⟩] none
    read.check (borrow.post first) = true ∧ read.check (consume.post first) = false := by decide

theorem reject_stale_loop_certificate :
    verify [atPhase .ready (.call [⟨0, .transfer⟩] none) [0]] = false ∧
    verify [atPhase .ready (.call [⟨0, .transfer⟩] none) [1],
            atPhase .consumed (.compute [] 0) [0]] = true := by decide

/-! Calls in the examples start with a ready local. A shared declaration
    corresponds to the same slot even when the arguments have different
    names in the callee. An actual transfer can be followed by a full write. -/
inductive Binding where
  | copyString | bindRvalue | bindConst | scalar
  deriving DecidableEq, Repr

inductive Recovery where
  | none | assign | outCall
  deriving DecidableEq, Repr

inductive UseCase where
  | aliases (output same : Bool)
  | passing (kind : Binding) (recovery : Recovery) (conditional : Bool)
  deriving Repr

def Binding.parameter : Binding → Boundary.Param
  | .copyString => ⟨.string, .copy⟩
  | .bindRvalue => ⟨.string, .rvalueRef⟩
  | .bindConst => ⟨.string, .inputRef⟩
  | .scalar => ⟨.i32, .copy⟩

def Binding.spelling : Binding → String
  | .copyString => "copy item: std::string"
  | .bindRvalue => "move item: std::string"
  | .bindConst => "in_ref item: std::string"
  | .scalar => "copy item: int"

def Recovery.action : Recovery → Source
  | .none => .observe []
  | .assign => .compute [] 0
  | .outCall => publish

def UseCase.render : UseCase → String
  | .aliases output same =>
    let param := if output then "out " else "inout "
    let arg := if output then "out " else ""
    let secondName := if same then "a" else "b"
    "update: (" ++ param ++ "x: int, " ++ param ++ "y: int) = {\n" ++
    (if output then "    x = 3;\n    y = 4;\n" else "    x += 1;\n    y += 1;\n") ++
    "}\n\nmain: () -> int = {\n    a: int = 1;\n" ++
    (if same then "" else "    b: int = 2;\n") ++
    "    update(" ++ arg ++ "a, " ++ arg ++ secondName ++ ");\n" ++
    (if same then "    return a;\n" else
     if output then "    return a + b - 7;\n" else "    return a + b - 5;\n") ++ "}\n"
  | .passing kind recovery conditional =>
    let number := kind == .scalar
    (if number then "" else "#include <string>\n") ++
    "take: (" ++ kind.spelling ++ ") = {\n    _ = " ++
    (if number then "item + 1" else "item.size()") ++ ";\n}\n" ++
    (if recovery == .outCall then
       "reset: (out item: std::string) = {\n    item = \"new\";\n}\n"
     else "") ++
    "\nmain: () -> int = {\n    local: " ++
    (if number then "int = 1;" else "std::string = \"old\";") ++
    "\n" ++ (if conditional then "    if true { take(move local); }\n"
             else "    take(move local);\n") ++
    (match recovery with
      | .none => ""
      | .assign => "    local = \"new\";\n"
      | .outCall => "    reset(out local);\n") ++
    "    _ = " ++ (if number then "local + 1" else "local.size()") ++ ";\n    return 0;\n}\n"

def UseCase.obligations : UseCase → List Row
  | .aliases output same =>
    let intention := if output then Mode.output else Mode.update
    let args : List Argument := [⟨0, intention⟩, ⟨if same then 0 else 1, intention⟩]
    let ready := [Phase.ready.only, Phase.ready.only]
    [⟨⟨.call args none, [1]⟩, ready⟩,
     ⟨⟨.observe (if same then [0] else [0, 1]), []⟩, ready⟩]
  | .passing kind recovery conditional =>
    let mode := Boundary.argumentEffect kind.parameter true true
    let transfer := Source.call [⟨0, mode⟩] none
    let after := if conditional then join first (transfer.post first) else transfer.post first
    let restored := recovery.action.post after
    [atPhase .ready (.observe []) (if conditional then [1, 2] else [1]),
     atPhase .ready transfer [2],
     ⟨⟨recovery.action, [3]⟩, [after 0]⟩,
     ⟨⟨.observe [0], []⟩, [restored 0]⟩]

def UseCase.check (sample : UseCase) : Bool := verify sample.obligations

theorem use_case_sound {sample : UseCase} (ok : sample.check = true) :
    Certificate (graph sample.obligations) (invariant sample.obligations) := verify_sound ok

def UseCase.expected (sample : UseCase) : String :=
  if sample.check then "accept"
  else match sample with
  | .aliases .. => "CX2001"
  | .passing .. => "CX2002"

def calls : List (String × UseCase) := [
  ("alias_out", .aliases true true),
  ("alias_inout", .aliases false true),
  ("distinct_out", .aliases true false),
  ("distinct_inout", .aliases false false),
  ("transfer_read", .passing .copyString .none false),
  ("conditional_read", .passing .copyString .none true),
  ("transfer_reset", .passing .copyString .assign false),
  ("transfer_out", .passing .copyString .outCall false),
  ("rvalue_bind", .passing .bindRvalue .none false),
  ("const_bind", .passing .bindConst .none false),
  ("scalar_move", .passing .scalar .none false)]

theorem classify_calls :
    calls.map (fun item => item.2.check) =
    [false, false, true, true, false, false, true, true, true, true, true] := by
  decide

end Cpp2.Cases

def main (args : List String) : IO Unit := do
  let [output] := args | throw (IO.userError "expected a new output directory")
  let directory : System.FilePath := output
  if ← directory.pathExists then throw (IO.userError "output directory already exists")
  IO.FS.createDirAll directory
  for (name, item) in Cpp2.Cases.examples do
    IO.FS.writeFile (directory / (name ++ ".cpp2")) item.render
    IO.println (name ++ " " ++ (if item.check then "accept" else "CX2007"))
  for (name, item) in Cpp2.Cases.calls do
    IO.FS.writeFile (directory / (name ++ ".cpp2")) item.render
    IO.println (name ++ " " ++ item.expected)
  Cpp2.Exits.generate (directory / "exit")
  Cpp2.Modules.generate (directory / "module")
