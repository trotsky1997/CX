import Lifetime

/-!
The observable part of cpp2util.h's deferred_init<T> and out<T> protocol.
A successful construction adds one live object. A later write to live
storage replaces its value. Distinct wrappers in an out chain share the
construction flag. During exception propagation the first wrapper that
sees this flag destroys the newly constructed object and clears the flag.
The model excludes throwing destructors, aliasing and concurrent mutation.
-/
namespace Cpp2.Output

structure Storage where
  current : Option Nat
  constructedHere : Bool
  drops : Nat
  deriving DecidableEq, Repr

def start (old : Option Nat) : Storage := ⟨old, false, 0⟩

def put (s : Storage) (n : Nat) : Storage :=
  ⟨some n, s.constructedHere || s.current.isNone, s.drops⟩

def unwind (s : Storage) : Storage :=
  if s.constructedHere then ⟨none, false, s.drops + 1⟩ else s

def propagate : Nat → Storage → Storage
  | 0, s => s
  | n + 1, s => propagate n (unwind s)

theorem unwind_idempotent (s : Storage) : unwind (unwind s) = unwind s := by
  cases s with
  | mk current constructed drops => cases constructed <;> rfl

theorem chain_unwinds_once (depth : Nat) (s : Storage) : propagate (depth + 1) s = unwind s := by
  induction depth generalizing s with
  | zero => rfl
  | succ n ih =>
    rw [propagate, ih, unwind_idempotent]

theorem live_writes (writes : List Nat) (s : Storage) (live : s.current.isSome = true) :
    (writes.foldl put s).current.isSome = true ∧
    (writes.foldl put s).constructedHere = s.constructedHere ∧
    (writes.foldl put s).drops = s.drops := by
  induction writes generalizing s with
  | nil => exact ⟨live, rfl, rfl⟩
  | cons v tail ih =>
    have h := ih (put s v) rfl
    have ready : s.current.isNone = false := by
      cases hval : s.current <;> simp_all
    simpa only [List.foldl_cons, put, ready, Bool.or_false] using h

/-- Normal return publishes an initialized value. -/
theorem normal_initializes (old : Option Nat) (first : Nat) (more : List Nat) :
    ((first :: more).foldl put (start old)).current.isSome = true :=
  (live_writes more (put (start old) first) rfl).1

/-- Fresh storage, at least one successful write and at least one wrapper.
    Rollback removes the new value exactly once, including nested forwarding. -/
theorem fresh_rollback (first depth : Nat) (more : List Nat) :
    propagate (depth + 1) ((first :: more).foldl put (start none)) = ⟨none, false, 1⟩ := by
  have h := live_writes more (put (start none) first) rfl
  rw [chain_unwinds_once, List.foldl_cons, unwind, h.2.1, h.2.2]
  rfl

/-- An already initialized object can be assigned through out. The wrapper
    does not restore its previous value when a subsequent operation throws. -/
theorem existing_no_rollback (old depth : Nat) (writes : List Nat) :
    propagate (depth + 1) (writes.foldl put (start (some old))) =
      writes.foldl put (start (some old)) := by
  have h := live_writes writes (start (some old)) rfl
  rw [chain_unwinds_once, unwind, h.2.1]
  rfl

theorem no_write_no_destruction (old : Option Nat) (depth : Nat) :
    propagate (depth + 1) (start old) = start old := by
  rw [chain_unwinds_once]
  rfl

theorem rollback_is_not_a_snapshot :
    (propagate 2 (put (start (some 1)) 9)).current = some 9 ∧
    (propagate 2 (put (start (some 1)) 9)).current ≠ some 1 := by decide

/-- A weak checker publishes the write before checking the right-hand side.
    The model runs this counterexample. Native tests only compile it. -/
def weak (op : Source) :=
  op.writes.map Instruction.set ++ op.inputs.map Instruction.require

def readBeforeInit : Source := .compute [0] 0

theorem weak_admits_self_read :
    (run (weak readBeforeInit) (fun _ => .empty)).isSome = true ∧
    (run (lower readBeforeInit) (fun _ => .empty)).isSome = false ∧
    readBeforeInit.check (fun _ => Phase.empty.only) = false := by decide

theorem rhs_first (slot : Slot) (s : Frame) (missing : s slot = .empty) :
    run (lower (.compute [slot] slot)) s = none := by
  simp [lower, Source.inputs, Source.writes, run, Need.holds, missing]

theorem self_read_allowed_after_initialization (slot : Slot) (s : Frame)
    (ready : s slot = .ready) :
    (run (lower (.compute [slot] slot)) s).isSome = true := by
  simp [lower, Source.inputs, Source.writes, run, Need.holds, ready]

/-! The out wrapper stores a tagged pointer to an ordinary object or to a
    deferred slot. The tag is independent of the chain's construction flag.
    Model an invalid arm read as a rejected operation, without executing one
    in native code. -/

inductive Arm where
  | direct | deferred
  deriving DecidableEq, Repr

inductive Action where
  | assignDirect | assignDeferred | constructDeferred
  deriving DecidableEq, Repr

def Action.arm : Action → Arm
  | .assignDirect => .direct
  | _ => .deferred

def select : Arm → Storage → Action
  | .direct, _ => .assignDirect
  | .deferred, s => if s.current.isSome then .assignDeferred else .constructDeferred

def previous (arm : Arm) (s : Storage) : Action :=
  if arm == .direct || s.constructedHere then .assignDirect else select arm s

def admissible (arm : Arm) (s : Storage) : Bool :=
  match arm with
  | .direct => s.current.isSome && !s.constructedHere
  | .deferred => !s.constructedHere || s.current.isSome

def execute (arm : Arm) (s : Storage) (action : Action) (nextValue : Nat) : Option Storage :=
  if action.arm == arm && ((action == .constructDeferred) == s.current.isNone) then
    some (put s nextValue)
  else
    none

theorem selected_arm (arm : Arm) (s : Storage) : (select arm s).arm = arm := by
  cases arm with
  | direct => rfl
  | deferred =>
    simp only [select]
    split <;> rfl

/-- Checked output storage dispatch implements the abstract write and
    preserves its representation invariant for the next operation. -/
theorem selected_write (arm : Arm) (s : Storage) (n : Nat)
    (ok : admissible arm s = true) :
    execute arm s (select arm s) n = some (put s n) ∧
    admissible arm (put s n) = true := by
  obtain ⟨current, made, drops⟩ := s
  cases arm <;> cases current <;> cases made <;>
    simp_all [admissible, execute, select, Action.arm, put]

/-- Induction over arbitrary writes to the same slot. -/
def writeAll (arm : Arm) : List Nat → Storage → Option Storage
  | [], s => some s
  | v :: vs, s => (execute arm s (select arm s) v).bind (writeAll arm vs)

theorem writes_refine_storage (arm : Arm) (s : Storage) (values : List Nat)
    (ok : admissible arm s = true) :
    writeAll arm values s = some (values.foldl put s) := by
  induction values generalizing s with
  | nil => rfl
  | cons v vs ih =>
    have step := selected_write arm s v ok
    rw [writeAll, step.1, List.foldl_cons]
    exact ih _ step.2

theorem writes_and_nested_unwind (v depth : Nat) (vs : List Nat) :
    (writeAll .deferred (v :: vs) (start none)).map (propagate (depth + 1)) =
      some ⟨none, false, 1⟩ := by
  rw [writes_refine_storage _ _ _ (by decide), Option.map_some, fresh_rollback]

theorem stale_selector_counterexample :
    let s := put (start none) 1
    admissible .deferred s = true ∧
    execute .deferred s (previous .deferred s) 2 = none ∧
    execute .deferred s (select .deferred s) 2 = some ⟨some 2, true, 0⟩ := by decide

/-- Observation made by the caller after a successful output write.
    Independently of the old abstract phase, the concrete target is ready
    exactly when its payload has been constructed. -/
def Storage.observable (s : Storage) : Phase :=
  if s.current.isSome then .ready else .empty

def commit (slot : Slot) (caller : Frame) (s : Storage) : Frame :=
  fun i => if i = slot then s.observable else caller i

/-- A successful nonempty sequence of concrete writes implements the
    lowered output call, including recovery of a previously consumed slot.
    All other slots are preserved. The source-to-target direction for this
    call also follows from lowering_correct. -/
theorem output_refines_call (slot : Slot) (caller : Frame) (arm : Arm)
    (s : Storage) (first : Nat) (more : List Nat) (ok : admissible arm s = true) :
    (writeAll arm (first :: more) s).map (commit slot caller) =
      run (lower (.call [⟨slot, .output⟩] none)) caller := by
  rw [writes_refine_storage arm s _ ok, Option.map_some]
  have live : ((first :: more).foldl put s).current.isSome = true :=
    (live_writes more (put s first) rfl).1
  change some _ = some (store caller ⟨slot, .ready⟩)
  apply congrArg some
  funext i
  simp only [commit, Storage.observable, live, if_true, store]

/-- Exceptional return restores *initialization status*. For an existing
    target this statement concerns liveness only. It makes no claim about
    equality of values or the usability of a previously consumed object. -/
theorem unwind_preserves_initialization (old : Option Nat) (depth first : Nat) (more : List Nat) :
    ((writeAll .deferred (first :: more) (start old)).map (propagate (depth + 1))).map
      Storage.observable = some (start old).observable := by
  cases old with
  | none =>
    rw [writes_and_nested_unwind]
    rfl
  | some v =>
    rw [writes_refine_storage _ _ _ (by rfl), Option.map_some, existing_no_rollback,
        Option.map_some]
    simp only [Storage.observable, normal_initializes, if_true]
    rfl

end Cpp2.Output
