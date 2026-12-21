import Lifetime

/-!
A slot represents a resolved, initialized owner. Its bit records a real
transfer, not an rvalue cast. The question is whether it may still be
consumed when control reaches the next statement. Handler effects here
are limited to resuming, returning and rethrowing. The model contains
no loops, aliases, destructor effects or hidden transfers in handlers.
-/
namespace Cpp2.Exits

abbrev Ledger := Slot → Bool

def clear : Ledger := fun _ => false
def mark (s : Ledger) (slot : Slot) (v : Bool) : Ledger :=
  fun i => if i = slot then v else s i
def merge (s t : Ledger) : Ledger := fun i => s i || t i
def Below (s t : Ledger) : Prop := ∀ i, s i = true → t i = true

theorem left (s t : Ledger) : Below s (merge s t) := by
  intro i h
  simp [merge, h]

theorem right (s t : Ledger) : Below t (merge s t) := by
  intro i h
  simp [merge, h]

theorem mark_mono {s t : Ledger} (h : Below s t) (slot : Slot) (v : Bool) :
    Below (mark s slot v) (mark t slot v) := by
  intro i
  by_cases same : i = slot
  · simp [mark, same]
  · simpa [mark, same] using h i

inductive Exit where
  | next | returned | raised
  deriving DecidableEq, Repr

inductive Block where
  | skip
  | consume (i : Slot)
  | reset (i : Slot)
  | leave
  | raise
  | seq (first last : Block)
  | either (yes no : Block)
  | guard (body : Block) (handler : Exit)
  deriving Repr

/-- The by-value parameter is already constructed when the callee throws.
    The handler observes that transfer even if a later statement would
    have replaced the owner's value. Branches are nondeterministic. -/
inductive Exec : Block → Ledger → Exit → Ledger → Prop where
  | skip : Exec .skip s .next s
  | take (ok : s i = false) : Exec (.consume i) s .next (mark s i true)
  | fail (ok : s i = false) : Exec (.consume i) s .raised (mark s i true)
  | reset : Exec (.reset i) s .next (mark s i false)
  | leave : Exec .leave s .returned s
  | raise : Exec .raise s .raised s
  | seq (a : Exec l s .next m) (b : Exec r m e t) : Exec (.seq l r) s e t
  | stop (a : Exec l s e t) (done : e ≠ .next) : Exec (.seq l r) s e t
  | yes (a : Exec l s e t) : Exec (.either l r) s e t
  | no (a : Exec r s e t) : Exec (.either l r) s e t
  | pass (a : Exec b s e t) (ok : e ≠ .raised) : Exec (.guard b handler) s e t
  | handle (a : Exec b s .raised t) : Exec (.guard b handler) s handler t

/-- Sufficient evidence that the final complete statement cannot resume.
    Earlier throw sites do not by themselves close the surrounding block. -/
def Block.stops : Block → Bool
  | .leave | .raise => true
  | .seq _ r => r.stops
  | .either l r => l.stops && r.stops
  | .guard b handler => b.stops && handler != .next
  | _ => false

def Block.transfers : Block → Ledger
  | .consume i => mark clear i true
  | .seq l r | .either l r => merge l.transfers r.transfers
  | .guard b _ => b.transfers
  | _ => clear

/-- Pending exceptions see the entry set and all transfers in the try
    region. In particular an ordinary assignment cannot clear this set. -/
def Block.after : Block → Ledger → Ledger
  | .skip, s | .leave, s | .raise, s => s
  | .consume i, s => mark s i true
  | .reset i, s => mark s i false
  | .seq l r, s => r.after (l.after s)
  | .either l r, s =>
    if r.stops then l.after s
    else if l.stops then r.after s
    else merge (l.after s) (r.after s)
  | .guard b handler, s =>
    if handler == .next then merge (b.after s) (merge s b.transfers)
    else b.after s

theorem may_continue {b s e t} (h : Exec b s e t) : e = .next → b.stops = false := by
  induction h <;> simp_all [Block.stops]

theorem transfer_bound {b s e t} (h : Exec b s e t) :
    ∀ i, t i = true → s i = true ∨ b.transfers i = true := by
  induction h with
  | skip | leave | raise => exact fun _ hi => Or.inl hi
  | @take s j _ | @fail s j _ =>
    intro i hi
    by_cases same : i = j
    · exact Or.inr (by simp [same, Block.transfers, mark])
    · exact Or.inl (by simpa [mark, same] using hi)
  | @reset j s =>
    intro i hi
    by_cases same : i = j
    · simp [mark, same] at hi
    · exact Or.inl (by simpa [mark, same] using hi)
  | seq _ _ first last =>
    intro i hi
    rcases last i hi with hmid | hfinal
    · rcases first i hmid with hs | hfirst
      · exact Or.inl hs
      · exact Or.inr (left _ _ i hfirst)
    · exact Or.inr (right _ _ i hfinal)
  | stop _ _ ih | yes _ ih =>
    intro i hi
    exact (ih i hi).imp_right (left _ _ i)
  | no _ ih =>
    intro i hi
    exact (ih i hi).imp_right (right _ _ i)
  | pass _ _ ih | handle _ ih => exact ih

/-- Every actual continuation is bounded by the static result. The two
    uses of may_continue justify removing a terminated alternative. -/
theorem after_sound {b s e t} (h : Exec b s e t) :
    ∀ estimate, e = .next → Below s estimate → Below t (b.after estimate) := by
  induction h with
  | skip => exact fun _ _ hs => hs
  | take _ | reset => exact fun _ _ hs => mark_mono hs _ _
  | fail _ | leave | raise => intro _ eq; contradiction
  | seq _ _ first last => exact fun a eq hs => last _ eq (first a rfl hs)
  | stop _ done _ => exact fun _ eq _ => (done eq).elim
  | yes path ih =>
    intro a eq hs
    simp only [Block.after, may_continue path eq, Bool.false_eq_true, if_false]
    split
    · exact ih a eq hs
    · exact fun i hi => left _ _ i (ih a eq hs i hi)
  | no path ih =>
    intro a eq hs
    simp only [Block.after, may_continue path eq, Bool.false_eq_true, if_false]
    split
    · exact ih a eq hs
    · exact fun i hi => right _ _ i (ih a eq hs i hi)
  | pass _ _ ih =>
    intro a eq hs
    simp only [Block.after]
    split
    · exact fun i hi => left _ _ i (ih a eq hs i hi)
    · exact ih a eq hs
  | handle path _ =>
    intro a eq hs i hi
    simp only [Block.after, eq, beq_self_eq_true, if_true]
    apply right _ _ i
    rcases transfer_bound path i hi with prev | during
    · exact left _ _ i (hs i prev)
    · exact right _ _ i during

theorem read_after_continuation {b s t upper i} (path : Exec b s .next t)
    (before : Below s upper) (ok : b.after upper i = false) : t i = false := by
  cases observed : t i with
  | false => rfl
  | true =>
    have bad := after_sound path upper rfl before i observed
    simp [ok] at bad

/-- Connect the transfer bit to the existing checked C++ lowering. -/
def consumed (s : Frame) : Ledger := fun i => decide (s i = .consumed)

theorem lowered_transfer (s : Frame) (i : Slot) (live : s i = .ready) :
    (run (lower (.call [⟨i, .transfer⟩] none)) s).map consumed =
      some (mark (consumed s) i true) := by
  simp [lower, Source.inputs, Source.writes, Argument.reads, Argument.writes,
    run, Need.holds, live]
  funext j
  by_cases same : j = i <;> simp [consumed, store, mark, same]

def escape : Block := .either (.seq (.consume 0) .raise) .skip
def replacement : Block := .seq (.consume 0) (.reset 0)

/-- Joining the state of a throwing arm as a normal outcome rejects a
    valid read. The precise result is ready for this particular program. -/
theorem old_join_rejects :
    merge ((Block.seq (.consume 0) .raise).after clear) clear 0 = true ∧
    escape.after clear 0 = false := by decide

theorem resumed_owner_is_consumed :
    Exec (.guard escape .next) clear .next (mark clear 0 true) ∧
    (Block.guard escape .next).after clear 0 = true := by
  exact ⟨.handle (.yes (.seq (.take rfl) .raise)), rfl⟩

/-- A callee can throw after parameter construction but before the
    assignment. Just taking the final state of the try block loses this
    real continuation. -/
theorem call_before_reset :
    replacement.after clear 0 = false ∧
    Exec (.guard replacement .next) clear .next (mark clear 0 true) ∧
    (Block.guard replacement .next).after clear 0 = true := by
  exact ⟨rfl, .handle (.stop (.fail rfl) (by decide)), rfl⟩

theorem terminating_handler_excludes_unwind :
    (Block.guard escape .returned).after clear 0 = false ∧
    (Block.guard escape .raised).after clear 0 = false := by decide

theorem reset_after_catch (b : Block) (s : Ledger) (i : Slot) :
    (Block.seq (.guard b .next) (.reset i)).after s i = false := by
  simp [Block.after, mark]

def examples : List (String × Block) := [
  ("throw_true", escape),
  ("throw_false", .either .skip (.seq (.consume 0) .raise)),
  ("throw_nested", .either (.seq (.consume 0) (.either .raise .leave)) .skip),
  ("catch_exit", .guard escape .returned),
  ("catch_resume", .guard escape .next),
  ("call_before_reset", .guard replacement .next),
  ("reset_after_catch", .seq (.guard escape .next) (.reset 0)),
  ("catch_outer", .guard (.guard escape .raised) .next),
  ("normal_transfer", .either (.consume 0) .skip)]

theorem classification :
    examples.map (fun item => item.2.after clear 0) =
      [false, false, false, false, true, true, false, true, true] := by decide

def Block.render (sink indent : String) : Block → String
  | .skip => indent ++ "_ = flag;\n"
  | .consume i => indent ++ sink ++ "(move s" ++ toString i ++ ");\n"
  | .reset i => indent ++ "s" ++ toString i ++ " = \"ready\";\n"
  | .leave => indent ++ "return 42;\n"
  | .raise => indent ++ "throw (42);\n"
  | .seq l r => l.render sink indent ++ r.render sink indent
  | .either l r =>
    indent ++ "if flag {\n" ++ l.render sink (indent ++ "    ") ++
    indent ++ "} else {\n" ++ r.render sink (indent ++ "    ") ++ indent ++ "}\n"
  | .guard b handler =>
    indent ++ "try {\n" ++ b.render sink (indent ++ "    ") ++
    indent ++ "}\n" ++ indent ++ "catch (code: int) { " ++
    (match handler with
     | .next => "_ = code;"
     | .returned => "return code;"
     | .raised => "throw (code);") ++ " }\n"

def render (name : String) (b : Block) : String :=
  let sink := "take_" ++ name
  "#include \"owner.hpp\"\n\n" ++
  sink ++ ": (copy payload: std::string) = { cpp_handoff(payload); }\n" ++
  name ++ ": (flag: bool, fail: bool) -> int = {\n" ++
  "    s0: std::string = cpp_initial(fail);\n" ++
  b.render sink "    " ++
  "    return cpp_observe(s0);\n}\n"

def generate (directory : System.FilePath) : IO Unit := do
  IO.FS.createDirAll directory
  for (name, item) in examples do
    IO.FS.writeFile (directory / (name ++ ".cpp2")) (render name item)
    IO.println ("exit/" ++ name ++ " " ++ (if item.after clear 0 then "CX2002" else "accept"))

end Cpp2.Exits
