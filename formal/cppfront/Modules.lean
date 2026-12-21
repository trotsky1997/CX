import Boundary
import Exits

/-!
A named interface may export translated header templates without any
Cpp2 declaration of its own. Model a guarded support header, template
reference deduction, and a unique payload passed between call frames.
-/
namespace Cpp2.Modules

inductive Region where
  | global | named (moduleId : Nat)
  deriving DecidableEq, Repr

inductive Event where
  | ordinary | support | enter (moduleId : Nat)
  deriving Repr

structure Layout where
  region : Region
  firstLoad : Option Region

def start : Layout := ⟨.global, none⟩

def step : Event → Layout → Layout
  | .ordinary, s => s
  | .enter m, s => {s with region := .named m}
  | .support, ⟨r, none⟩ => ⟨r, some r⟩
  | .support, s => s

def scan : List Event → Layout → Layout
  | [], s => s
  | e :: rest, s => scan rest (step e s)

/-- A second #include cannot repair the first attachment. -/
theorem guarded_header (rest : List Event) (r first : Region) :
    (scan rest ⟨r, some first⟩).firstLoad = some first := by
  induction rest generalizing r with
  | nil => rfl
  | cons e es ih => cases e <;> simp [scan, step, ih]

/-- A weak policy asks only whether the support declarations exist.
    In a header-only provider, the first inclusion then lands in the
    named module and disagrees with an ordinary C++ client. -/
theorem presence_is_not_attachment (m : Nat) :
    let fromHeader := (scan [.enter m, .support] start).firstLoad
    let fromClient := (scan [.support] start).firstLoad
    fromHeader.isSome = true ∧ fromHeader ≠ fromClient := by
  simp [scan, start, step]

def preamble (xs : List Bool) :=
  xs.map fun loaded => if loaded then Event.support else Event.ordinary

def emit (headers : List Bool) (m : Nat) (body : List Event) :=
  preamble headers ++ (.support :: .enter m :: body)

/-- Keep user preamble order, then force the guarded include before
    entry. Either an earlier header loaded it, or this one will. -/
theorem global_before_export (headers : List Bool) (m : Nat) (body : List Event) :
    (scan (emit headers m body) start).firstLoad = some .global := by
  induction headers with
  | nil => exact guarded_header body (.named m) .global
  | cons h hs ih =>
    cases h
    · exact ih
    · exact guarded_header (emit hs m body) .global .global

/-- All physical map entries account for the global fragment at line 1.
    The extra support lines move only entries at or after the declaration. -/
def relocate (atLine count line : Nat) : Nat :=
  (if line < atLine then line else line + count) + 1

theorem ordered_rows (atLine count a b : Nat) (h : a < b) :
    relocate atLine count a < relocate atLine count b := by
  unfold relocate
  split <;> split <;> omega

theorem synthetic_gap (atLine count row generated : Nat)
    (lo : atLine < generated) (hi : generated ≤ atLine + count) :
    relocate atLine count row ≠ generated := by
  unfold relocate
  split <;> omega

theorem source_row_unique (atLine count a b : Nat)
    (eq : relocate atLine count a = relocate atLine count b) : a = b := by
  by_cases h : a < b
  · exact False.elim (Nat.ne_of_lt (ordered_rows atLine count a b h) eq)
  by_cases h' : b < a
  · exact False.elim (Nat.ne_of_lt (ordered_rows atLine count b a h') eq.symm)
  omega

/-! A forwarding parameter deduces a reference type for an lvalue and
    a non-reference type for an rvalue. The selected overload also
    depends on const qualification. The owner is independent of both. -/
open Boundary

structure Actual where
  category : Category
  readonly : Bool
  origin : Origin
  outlives : Bool
  deriving DecidableEq, Repr

structure Deduced where
  reference : Bool
  readonly : Bool

def deduce (a : Actual) : Deduced := ⟨a.category == .lvalue, a.readonly⟩

def collapse (t : Deduced) : Category :=
  if t.reference then .lvalue else .rvalue

def forward (a : Actual) : Actual :=
  let t := deduce a
  {a with category := collapse t, readonly := t.readonly}

def relay : Nat → Actual → Actual
  | 0, a => a
  | n+1, a => relay n (forward a)

/-- All three overloads present in the native module. A const rvalue
    binds the const reference since this set has no const T&& overload. -/
def selected (a : Actual) : Passing :=
  if a.readonly then .constRef else overload a.category

theorem forward_identity (a : Actual) : forward a = a := by
  obtain ⟨cat, c, o, b⟩ := a
  cases cat <;> rfl

theorem relay_preserves (n : Nat) (a : Actual) : relay n a = a := by
  induction n <;> simp_all [relay, forward_identity]

theorem same_overload (n : Nat) (a : Actual) :
    selected (relay n a) = selected a := by rw [relay_preserves]

def borrowed (a : Actual) : Result := .borrowed .i32 a.origin a.outlives

theorem relay_lifetime {a : Actual} {n : Nat} (ok : stable (borrowed (relay n a)) = true) :
    a.origin = .staticStorage ∨ (a.origin = .caller ∧ a.outlives = true) := by
  rw [relay_preserves] at ok
  exact borrowed_lifetime ok

theorem matching_reference_is_insufficient (n : Nat) :
    let good : Actual := ⟨.lvalue, false, .caller, true⟩
    let bad : Actual := ⟨.lvalue, false, .automatic, true⟩
    selected (relay n good) = selected (relay n bad) ∧
    (borrowed good).type = (borrowed bad).type ∧
    stable (borrowed (relay n good)) = true ∧ stable (borrowed (relay n bad)) = false := by
  simp only [relay_preserves]
  decide

/-! A move-only payload may cross several reference and value parameters.
    Each value call constructs its parameter before entering the callee.
    On return or throw, only the frame still owning the payload destroys it. -/
inductive Layer where
  | binding | value
  deriving DecidableEq, Repr

inductive Outcome where
  | returned | raised
  deriving DecidableEq, Repr

structure ResultState where
  live : Bool
  released : Nat
  exit : Outcome

def unwind : List Layer → Outcome → ResultState
  | [], outcome => ⟨true, 0, outcome⟩
  | .binding :: rest, outcome => unwind rest outcome
  | .value :: rest, outcome =>
    let inner := unwind rest outcome
    ⟨false, inner.released + (if inner.live then 1 else 0), inner.exit⟩

theorem preserves_exit (path : List Layer) (exit : Outcome) :
    (unwind path exit).exit = exit := by
  induction path with
  | nil => rfl
  | cons mode xs ih => cases mode <;> exact ih

theorem payload_balance (path : List Layer) (exit : Outcome) :
    (unwind path exit).released + (if (unwind path exit).live then 1 else 0) = 1 := by
  induction path with
  | nil => rfl
  | cons mode xs ih => cases mode <;> exact ih

def readable (path : List Layer) : Bool := !path.contains .value

theorem caller_ownership (path : List Layer) (exit : Outcome) :
    (unwind path exit).live = readable path := by
  induction path with
  | nil => rfl
  | cons mode xs ih => cases mode <;> simp_all [unwind, readable]

theorem exactly_one_release (path : List Layer) (exit : Outcome)
    (transferred : path.contains .value = true) :
    (unwind path exit).live = false ∧ (unwind path exit).released = 1 := by
  have gone : (unwind path exit).live = false := by
    rw [caller_ownership, readable, transferred]
    rfl
  exact ⟨gone, by simpa [gone] using payload_balance path exit⟩

theorem catch_does_not_return_ownership :
    let path := [Layer.value, .binding, .value]
    (unwind path .raised).live = false ∧ (unwind path .raised).released = 1 ∧
    (unwind [.binding] .raised).live = true ∧
    Exits.Exec (.guard (.consume 0) .next) Exits.clear .next (Exits.mark Exits.clear 0 true) :=
  ⟨rfl, rfl, rfl, .handle (.fail rfl)⟩

/-! Generate the same invalid use at the two sides of the module.
    Checking them separately keeps the first diagnostic observable. -/
inductive Mistake where
  | stale (exit : Outcome)
  | escape (temporary : Bool)

def Mistake.expected : Mistake → String
  | .stale exit =>
    if (unwind [.value, .value] exit).live then "accept" else "CX2002"
  | .escape temporary =>
    let actual : Actual := if temporary then ⟨.rvalue, false, .fullExpression, false⟩
                           else ⟨.lvalue, false, .automatic, false⟩
    if stable (borrowed (relay 1 actual)) then "accept" else "CX2004"

def Mistake.cpp2 : Mistake → String
  | .stale exit =>
    "#include \"ticket.hpp\"\nimport relay.api;\nprobe: (copy item: Owner) -> int = {\n" ++
    (match exit with
      | .returned => "    _ = transfer(move item, false);\n"
      | .raised =>
        "    try {\n        _ = transfer(move item, true);\n        return 1;\n" ++
        "    }\n    catch (code: int) {\n        if code != 42 { return 2; }\n    }\n") ++
    "    return observe(item);\n}\n"
  | .escape true =>
    "import relay.api;\nprobe: () -> forward const int = identity(42);\n"
  | .escape false =>
    "import relay.api;\nprobe: () -> forward const int = {\n" ++
    "    local := 42;\n    return identity(local);\n}\n"

def Mistake.cpp : Mistake → String
  | .stale exit =>
    "#include \"ticket.hpp\"\n#include <utility>\nimport relay.api;\nint probe(Owner item) {\n" ++
    (match exit with
      | .returned => "    (void)transfer(std::move(item), false);\n"
      | .raised =>
        "    try {\n        (void)transfer(std::move(item), true);\n        return 1;\n" ++
        "    } catch (int code) {\n        if (code != 42) return 2;\n    }\n") ++
    "    return observe(item);\n}\n"
  | .escape true =>
    "import relay.api;\nconst int& probe() { return identity(42); }\n"
  | .escape false =>
    "import relay.api;\nconst int& probe() {\n" ++
    "    int local = 42;\n    return identity(local);\n}\n"

def mistakes : List (String × Mistake) := [
  ("after_call", .stale .returned), ("after_catch", .stale .raised),
  ("escape_local", .escape false), ("escape_temporary", .escape true)]

theorem predictions :
    mistakes.map (fun item => item.2.expected) = ["CX2002", "CX2002", "CX2004", "CX2004"] := by
  decide

def generate (directory : System.FilePath) : IO Unit := do
  IO.FS.createDirAll directory
  for (name, exampleCase) in mistakes do
    for (suffix, text) in [(".cpp", exampleCase.cpp), (".cpp2", exampleCase.cpp2)] do
      IO.FS.writeFile (directory / (name ++ suffix)) text
      IO.println ("module/" ++ name ++ suffix ++ " " ++ exampleCase.expected)

end Cpp2.Modules
