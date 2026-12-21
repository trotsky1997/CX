import Std

/-!
The Cpp2 fragment modeled here observes initialization, lifetime and the
read/write/move contract of a call. An integer slot is a fresh lexical name.
A block of generated C++ may be split into several single-operation nodes.
A consumed value may be destroyed or reassigned. Demanding reassignment
before reading it again applies to an actual transfer. A cast to an rvalue
or binding a reference alone leaves the caller's object ready.
Other values and the choice between CFG successors are abstracted away.
-/
namespace Cpp2

abbrev Slot := Nat
abbrev PC := Nat

inductive Phase where
  | empty | ready | consumed
  deriving DecidableEq, Repr

/-- The three possible-state bits of a conservative checker. -/
structure Mask where
  empty : Bool
  ready : Bool
  consumed : Bool
  deriving DecidableEq, Repr

def Phase.only : Phase → Mask
  | .empty    => ⟨true, false, false⟩
  | .ready    => ⟨false, true, false⟩
  | .consumed => ⟨false, false, true⟩

def Mask.allows (m : Mask) : Phase → Bool
  | .empty => m.empty
  | .ready => m.ready
  | .consumed => m.consumed

def Mask.join (a b : Mask) : Mask :=
  ⟨a.empty || b.empty, a.ready || b.ready, a.consumed || b.consumed⟩

theorem join_exact (a b : Mask) (p : Phase) :
    (a.join b).allows p = (a.allows p || b.allows p) := by
  cases p <;> rfl

abbrev Frame := Slot → Phase
abbrev Facts := Slot → Mask

def Covers (f : Facts) (s : Frame) : Prop := ∀ i, (f i).allows (s i) = true

def Included (a b : Facts) : Prop := ∀ i p, (a i).allows p = true → (b i).allows p = true

def join (a b : Facts) : Facts := fun i => (a i).join (b i)

theorem included_left (a b : Facts) : Included a (join a b) := by
  intro i p h
  simp [join, join_exact, h]

theorem included_right (a b : Facts) : Included b (join a b) := by
  intro i p h
  simp [join, join_exact, h]

theorem join_least {a b c : Facts} (ha : Included a c) (hb : Included b c) :
    Included (join a b) c := by
  intro i p h
  rw [join, join_exact, Bool.or_eq_true] at h
  exact h.elim (ha i p) (hb i p)

inductive Mode where
  | input | inputRef | copy | output | update | rvalueRef | transfer | forwardBorrow | forwardConsume
  deriving DecidableEq, Repr

structure Argument where
  slot : Slot
  mode : Mode
  deriving DecidableEq, Repr

def Mode.exclusive : Mode → Bool
  | .output | .update | .transfer | .forwardConsume => true
  | _ => false

def Argument.compatible (a b : Argument) : Bool :=
  a.slot != b.slot || !(a.mode.exclusive || b.mode.exclusive)

def disjoint : List Argument → Bool
  | [] => true
  | x :: xs => xs.all (x.compatible ·) && disjoint xs

theorem exclusive_unique {a b : Argument} {xs : List Argument}
    (checked : disjoint (a :: xs) = true) (later : b ∈ xs)
    (exclusive : a.mode.exclusive = true ∨ b.mode.exclusive = true) : a.slot ≠ b.slot := by
  rw [disjoint, Bool.and_eq_true] at checked
  have both := checked.1
  have good := List.all_eq_true.mp both b later
  intro eq
  rcases exclusive with ha | hb
  · simp [Argument.compatible, eq, ha] at good
  · simp [Argument.compatible, eq, hb] at good

inductive Need where
  | usable | initialized
  deriving DecidableEq, Repr

structure Demand where
  slot : Slot
  need : Need
  deriving DecidableEq, Repr

def Need.check (condition : Need) (m : Mask) : Bool :=
  match condition with
  | .usable => decide (m = Phase.ready.only)
  | .initialized => !m.empty

def Need.holds (condition : Need) (p : Phase) : Bool :=
  match condition with
  | .usable => decide (p = .ready)
  | .initialized => decide (p ≠ .empty)

theorem demand_sound {m : Mask} {p : Phase} {n : Need}
    (included : m.allows p = true) (checked : n.check m = true) : n.holds p = true := by
  cases n with
  | usable =>
    have eq : m = Phase.ready.only := of_decide_eq_true checked
    subst m
    cases p <;> simp_all [Mask.allows, Phase.only, Need.holds]
  | initialized =>
    cases p <;> simp_all [Mask.allows, Need.check, Need.holds]

structure Update where
  slot : Slot
  phase : Phase
  deriving DecidableEq, Repr

def Argument.reads (a : Argument) : List Demand :=
  match a.mode with
  | .output => []
  | _ => [⟨a.slot, .usable⟩]

def Argument.writes (a : Argument) : List Update :=
  match a.mode with
  | .output | .update => [⟨a.slot, .ready⟩]
  | .transfer | .forwardConsume => [⟨a.slot, .consumed⟩]
  | _ => []

/-- The checked source has already resolved names, types and last uses. A call
    may publish a return value only into its own fresh temporary. -/
inductive Source where
  | beginLocal (slot : Slot)
  | endLocal (slot : Slot)
  | compute (reads : List Slot) (target : Slot)
  | call (args : List Argument) (result : Option Slot)
  | observe (reads : List Slot)
  | returnFrom (outputs : List Slot)
  deriving DecidableEq, Repr

def Source.valid : Source → Bool
  | .call args none => disjoint args
  | .call args (some dst) => disjoint args && args.all (fun a => a.slot != dst)
  | _ => true

def Source.inputs : Source → List Demand
  | .beginLocal _ => []
  | .endLocal i => [⟨i, .initialized⟩]
  | .compute rs _ | .observe rs | .returnFrom rs => rs.map (fun i => ⟨i, .usable⟩)
  | .call args _ => args.flatMap Argument.reads

def Source.writes : Source → List Update
  | .beginLocal i | .endLocal i => [⟨i, .empty⟩]
  | .compute _ i => [⟨i, .ready⟩]
  | .call args dst =>
    args.flatMap Argument.writes ++ dst.toList.map (fun i => ⟨i, .ready⟩)
  | .observe _ | .returnFrom _ => []

def Source.check (op : Source) (f : Facts) : Bool :=
  op.valid && op.inputs.all (fun d => d.need.check (f d.slot))

/-- Independent, pointwise source semantics: consult the final update to
    this particular slot, if there was one. -/
def latest (i : Slot) : List Update → Option Phase
  | [] => none
  | u :: us =>
    match latest i us with
    | some p => some p
    | none => if i = u.slot then some u.phase else none

def Source.step (op : Source) (s : Frame) : Frame :=
  fun i => (latest i op.writes).getD (s i)

def Source.post (op : Source) (f : Facts) : Facts :=
  fun i => match latest i op.writes with
           | none => f i
           | some p => p.only

theorem abstract_preservation (op : Source) {s : Frame} {f : Facts}
    (covered : Covers f s) : Covers (op.post f) (op.step s) := by
  intro i
  unfold Source.post Source.step
  cases latest i op.writes with
  | none => exact covered i
  | some p => cases p <;> rfl

/-- Safety-relevant projection of emitted C++ operations. A guarded read
    returns none on an uninitialized or consumed cell. -/
inductive Instruction where
  | require (demand : Demand)
  | set (update : Update)
  deriving DecidableEq, Repr

def lower (op : Source) : List Instruction :=
  op.inputs.map Instruction.require ++ op.writes.map Instruction.set

def store (s : Frame) (u : Update) : Frame :=
  fun i => if i = u.slot then u.phase else s i

def run : List Instruction → Frame → Option Frame
  | [], s => some s
  | .require d :: code, s => if d.need.holds (s d.slot) then run code s else none
  | .set u :: code, s => run code (store s u)

theorem run_updates (updates : List Update) (s : Frame) :
    run (updates.map Instruction.set) s =
      some (fun i => (latest i updates).getD (s i)) := by
  induction updates generalizing s with
  | nil => rfl
  | cons u us ih =>
    simp only [List.map_cons, run, ih]
    congr 1
    funext i
    simp only [latest]
    cases latest i us with
    | some p => rfl
    | none => by_cases h : i = u.slot <;> simp [store, h]

theorem run_guards (ds : List Demand) (code : List Instruction)
    {f : Facts} {s : Frame} (covered : Covers f s)
    (checked : ds.all (fun d => d.need.check (f d.slot)) = true) :
    run (ds.map Instruction.require ++ code) s = run code s := by
  induction ds with
  | nil => rfl
  | cons d rest ih =>
    rw [List.all_cons, Bool.and_eq_true] at checked
    have ok := demand_sound (covered d.slot) checked.1
    simp only [List.map_cons, List.cons_append, run, ok, if_true]
    exact ih checked.2

theorem lowering_correct {f : Facts} {s : Frame} {op : Source}
    (covered : Covers f s) (checked : op.check f = true) :
    run (lower op) s = some (op.step s) := by
  unfold lower
  rw [Source.check, Bool.and_eq_true] at checked
  rw [run_guards _ _ covered checked.2]
  exact run_updates _ _

end Cpp2
