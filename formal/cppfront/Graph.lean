import Lifetime

namespace Cpp2

structure Node where
  op : Source
  next : List PC
  deriving Repr

abbrev Graph := PC → Node
abbrev Invariant := PC → Facts

def Certificate (g : Graph) (inv : Invariant) : Prop :=
  ∀ pc, (g pc).op.check (inv pc) = true ∧
    ∀ succ ∈ (g pc).next, Included ((g pc).op.post (inv pc)) (inv succ)

def Follows (g : Graph) : PC → List PC → Prop
  | _, [] => True
  | pc, succ :: rest => succ ∈ (g pc).next ∧ Follows g succ rest

def follow (g : Graph) : PC → List PC → Frame → PC × Frame
  | pc, [], s => (pc, s)
  | pc, succ :: rest, s => follow g succ rest ((g pc).op.step s)

def lowerPath (g : Graph) : PC → List PC → List Instruction
  | _, [] => []
  | pc, succ :: rest => lower (g pc).op ++ lowerPath g succ rest

theorem run_append (first second : List Instruction) (s : Frame) :
    run (first ++ second) s = (run first s).bind (run second) := by
  induction first generalizing s with
  | nil => rfl
  | cons instruction tail ih =>
    cases instruction with
    | set u => exact ih (store s u)
    | require d =>
      simp only [List.cons_append, run]
      split
      · exact ih s
      · rfl

/-- No acyclicity or finite loop bound is assumed. A path may revisit any
    node. Each execution prefix can take a different outgoing edge. -/
theorem path_correct {g : Graph} {inv : Invariant} {entry : PC} {s : Frame}
    (cert : Certificate g inv) (covered : Covers (inv entry) s)
    (path : List PC) (legal : Follows g entry path) :
    run (lowerPath g entry path) s = some (follow g entry path s).2 ∧
    Covers (inv (follow g entry path s).1) (follow g entry path s).2 := by
  induction path generalizing entry s with
  | nil => exact ⟨rfl, covered⟩
  | cons succ rest ih =>
    have edge : succ ∈ (g entry).next := legal.1
    have transferred := abstract_preservation (g entry).op covered
    have ready : Covers (inv succ) ((g entry).op.step s) := by
      intro i
      exact (cert entry).2 succ edge i _ (transferred i)
    rw [lowerPath, run_append, lowering_correct covered (cert entry).1]
    exact ih ready legal.2

theorem outputs_ready {g : Graph} {inv : Invariant} {pc : PC} {s : Frame}
    {outputs : List Slot} (cert : Certificate g inv)
    (covered : Covers (inv pc) s) (ret : (g pc).op = .returnFrom outputs) :
    ∀ slot ∈ outputs, s slot = .ready := by
  intro slot belongs
  have checked := (cert pc).1
  rw [ret, Source.check, Bool.and_eq_true] at checked
  have inList : Demand.mk slot .usable ∈ (Source.returnFrom outputs).inputs :=
    List.mem_map.mpr ⟨slot, belongs, rfl⟩
  have guard := List.all_eq_true.mp checked.2 _ inList
  have ok := demand_sound (covered slot) guard
  exact of_decide_eq_true ok

/-- A finite certificate. Missing states are empty storage. Missing rows
    are terminal no-ops. The checker disallows edges to missing rows. -/
structure Row where
  node : Node
  facts : List Mask
  deriving Repr

def Row.view (r : Row) : Facts := fun slot => r.facts[slot]?.getD Phase.empty.only

def fetch (table : List Row) (pc : PC) : Row :=
  table[pc]?.getD ⟨⟨.observe [], []⟩, []⟩

def graph (table : List Row) : Graph := fun i => (fetch table i).node

def invariant (table : List Row) : Invariant := fun i => (fetch table i).view

def footprint (a b : Row) : List Slot :=
  List.range a.facts.length ++ List.range b.facts.length ++ a.node.op.writes.map Update.slot

def phases : List Phase := [.empty, .ready, .consumed]

def checkEdge (a b : Row) : Bool :=
  (footprint a b).all fun i =>
    phases.all fun p => !((a.node.op.post a.view i).allows p) || (b.view i).allows p

def checkRow (table : List Row) (a : Row) : Bool :=
  a.node.op.check a.view &&
  a.node.next.all (fun pc => decide (pc < table.length) && checkEdge a (fetch table pc))

def verify (table : List Row) : Bool := table.all (checkRow table)

theorem untouched {i : Slot} {writes : List Update} (h : i ∉ writes.map Update.slot) :
    latest i writes = none := by
  induction writes with
  | nil => rfl
  | cons u us ih =>
    simp only [List.map_cons, List.mem_cons, not_or] at h
    simp [latest, ih h.2, h.1]

theorem edge_sound {a b : Row} (ok : checkEdge a b = true) :
    Included (a.node.op.post a.view) b.view := by
  intro i p before
  by_cases seen : i ∈ footprint a b
  · have member : p ∈ phases := by cases p <;> simp [phases]
    have h := List.all_eq_true.mp (List.all_eq_true.mp ok i seen) p member
    simpa [before] using h
  · simp only [footprint, List.mem_append, List.mem_range, not_or, Nat.not_lt] at seen
    have fresh := untouched seen.2
    have left : a.facts[i]? = none := List.getElem?_eq_none seen.1.1
    have right : b.facts[i]? = none := List.getElem?_eq_none seen.1.2
    simpa [Source.post, fresh, Row.view, left, right] using before

theorem verify_sound {table : List Row} (verified : verify table = true) :
    Certificate (graph table) (invariant table) := by
  intro i
  have checked : checkRow table (fetch table i) = true := by
    unfold fetch
    cases hi : table[i]? with
    | none => rfl
    | some row =>
      have inside := List.mem_of_getElem? hi
      exact List.all_eq_true.mp verified row inside
  rw [checkRow, Bool.and_eq_true] at checked
  refine ⟨checked.1, ?_⟩
  intro pc edge
  have h := List.all_eq_true.mp checked.2 pc edge
  rw [Bool.and_eq_true] at h
  exact edge_sound h.2

end Cpp2
