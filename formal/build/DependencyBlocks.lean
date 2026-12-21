/-
The model is an Inputs lifetime, not a persistent digest cache. Each slot
observation may come from a different schedule or a different collision.
Only an expansion from the current lookup function can inhabit Entry.
-/
import Std

set_option autoImplicit false

namespace CX.Build.DependencyBlocks

abbrev Bytes := List UInt8
def Valid (name : Bytes) : Prop :=
  name ≠ [] ∧ 0 ∉ name ∧ 10 ∉ name ∧ 13 ∉ name
abbrev Name := {name : Bytes // Valid name}

-- A normalized depfile block contains whole LF-terminated records.
def encode : List Name → Bytes
  | [] => []
  | name :: tail => name.val ++ 10 :: encode tail

def pushByte (b : UInt8) : List Bytes → List Bytes
  | [] => []
  | head :: tail => (b :: head) :: tail

def decode : Bytes → List Bytes
  | [] => []
  | b :: tail => if b = 10 then [] :: decode tail else pushByte b (decode tail)

theorem decode_record (name rest : Bytes) (ok : 10 ∉ name) :
    decode (name ++ 10 :: rest) = name :: decode rest := by
  induction name with
  | nil => simp [decode]
  | cons b name ih =>
    have ne : b ≠ 10 := by
      intro eq
      apply ok
      simp [eq]
    have tail : 10 ∉ name := fun h => ok (List.mem_cons_of_mem _ h)
    rw [List.cons_append, decode, if_neg ne, ih tail]
    rfl

theorem decode_encode (names : List Name) :
    decode (encode names) = names.map Subtype.val := by
  induction names with
  | nil => rfl
  | cons name tail ih =>
    rw [encode, decode_record _ _ name.property.2.2.1, ih]
    rfl

-- A slot number does not establish this equality. The complete, normalized
-- input bytes must be compared even when the lengths and slot indices match.
theorem exact_hit {xs ys : List Name} (equal : encode xs = encode ys) : xs = ys := by
  have values := congrArg decode equal
  rw [decode_encode, decode_encode] at values
  clear equal
  induction xs generalizing ys with
  | nil => cases ys <;> simp_all
  | cons x xs ih =>
    cases ys with
    | nil => simp at values
    | cons y ys =>
      simp only [List.map_cons, List.cons.injEq] at values
      have heads : x = y := Subtype.ext values.1
      rw [heads, ih values.2]

-- none is a missing input or an unavailable guarded digest. Bytes contain
-- the existing per-file evidence, including header-search guards.
abbrev Lookup := Name → Option Bytes

def join : Option Bytes → Option Bytes → Option Bytes
  | some a, some b => some (a ++ b)
  | _, _ => none

theorem join_assoc (a b c : Option Bytes) :
    join (join a b) c = join a (join b c) := by
  cases a <;> cases b <;> cases c <;> simp [join, List.append_assoc]

def record (lookup : Lookup) (n : Name) : Option Bytes :=
  (lookup n).map fun digest => n.val ++ 0 :: digest

def expand (lookup : Lookup) : List Name → Option Bytes
  | [] => some []
  | name :: tail => join (record lookup name) (expand lookup tail)

theorem expand_append (lookup : Lookup) (xs ys : List Name) :
    expand lookup (xs ++ ys) = join (expand lookup xs) (expand lookup ys) := by
  induction xs with
  | nil =>
    simp only [List.nil_append, expand]
    cases expand lookup ys <;> rfl
  | cons x xs ih => rw [List.cons_append, expand, ih, expand, join_assoc]

structure Entry (lookup : Lookup) where
  paths : List Name
  wire : Bytes
  complete : expand lookup paths = some wire

-- Each frame records one partition of the request and its slot at the
-- lookup instant. An empty slot also models a bypass, cold start or eviction.
structure Frame (lookup : Lookup) where
  paths : List Name
  primary : Option (Entry lookup)
  previous : Option (Entry lookup)

variable {lookup : Lookup}
def Frame.slot (f : Frame lookup) : Option (Entry lookup) :=
  match f.primary with
  | some e => if encode e.paths = encode f.paths then some e else f.previous
  | none => f.previous

def Frame.hit (f : Frame lookup) : Bool :=
  match f.slot with
  | none => false
  | some e => encode e.paths == encode f.paths

def Frame.probe (f : Frame lookup) : Option Bytes :=
  match f.slot with
  | none => expand lookup f.paths
  | some e =>
    if encode e.paths = encode f.paths then some e.wire else expand lookup f.paths

theorem probe_eq (f : Frame lookup) : f.probe = expand lookup f.paths := by
  unfold Frame.probe
  cases f.slot with
  | none => rfl
  | some e =>
    simp only
    split
    next same => rw [← exact_hit same, e.complete]
    next => rfl

def paths (fs : List (Frame lookup)) : List Name := fs.flatMap Frame.paths

def cached : List (Frame lookup) → Option Bytes
  | [] => some []
  | f :: fs => join f.probe (cached fs)

theorem cached_eq (fs : List (Frame lookup)) :
    cached fs = expand lookup (paths fs) := by
  induction fs with
  | nil => rfl
  | cons f fs ih =>
    change join f.probe (cached fs) = expand lookup (f.paths ++ paths fs)
    rw [expand_append, probe_eq, ih]

theorem encode_append (xs ys : List Name) :
    encode (xs ++ ys) = encode xs ++ encode ys := by
  induction xs with
  | nil => rfl
  | cons x xs ih => simp [encode, ih, List.append_assoc]

def chunks (fs : List (Frame lookup)) : Bytes :=
  fs.flatMap fun f => encode f.paths

theorem chunks_eq (fs : List (Frame lookup)) :
    chunks fs = encode (paths fs) := by
  induction fs with
  | nil => rfl
  | cons f fs ih =>
    change encode f.paths ++ chunks fs = encode (f.paths ++ paths fs)
    rw [ih, encode_append]

-- Thus no block-size or alignment assumption is needed beyond cutting at
-- record boundaries and consuming exactly the supplied bytes in order.
theorem aligned_partition (fs : List (Frame lookup)) (names : List Name)
    (complete : chunks fs = encode names) :
    cached fs = expand lookup names := by
  rw [chunks_eq] at complete
  rw [cached_eq, exact_hit complete]

-- Charge a full incoming block for routing and another block for each of
-- two candidate comparisons. Bypasses and early mismatches cost no more.
def comparisonBudget : List (Frame lookup) → Nat
  | [] => 0
  | f :: fs => 3 * (encode f.paths).length + comparisonBudget fs

theorem linear_comparison_budget (fs : List (Frame lookup)) :
    comparisonBudget fs = 3 * (chunks fs).length := by
  induction fs with
  | nil => rfl
  | cons f fs ih =>
    rw [comparisonBudget, ih]
    change _ = 3 * (encode f.paths ++ chunks fs).length
    rw [List.length_append, Nat.mul_add]

-- Appending a hit copies its output once. Charge a miss for publishing at
-- most one copy each of its own paths and its own output. Bypassed blocks
-- with no publication are conservatively included in this second charge.
def emitted : List (Frame lookup) → Nat
  | [] => 0
  | f :: fs => (f.probe.getD []).length + emitted fs

def publications : List (Frame lookup) → Nat
  | [] => 0
  | f :: fs =>
    (if f.hit then 0 else (encode f.paths).length + (f.probe.getD []).length) +
      publications fs

theorem append_volume (fs : List (Frame lookup)) (wire : Bytes)
    (complete : cached fs = some wire) : emitted fs = wire.length := by
  induction fs generalizing wire with
  | nil =>
    simp [cached] at complete
    simp [complete, emitted]
  | cons f fs ih =>
    rw [cached] at complete
    cases head : f.probe <;> cases tail : cached fs <;>
      simp [head, tail, join] at complete
    rw [emitted, head, ih _ tail, ← complete, List.length_append]
    rfl

theorem publication_bound (fs : List (Frame lookup)) :
    publications fs ≤ (chunks fs).length + emitted fs := by
  induction fs with
  | nil => simp [publications]
  | cons f fs ih =>
    rw [publications, emitted]
    change _ ≤ (encode f.paths ++ chunks fs).length + _
    rw [List.length_append]
    cases f.hit <;> simp only [Bool.false_eq_true, ↓reduceIte] <;> omega

theorem linear_copy_budget (fs : List (Frame lookup)) (wire : Bytes)
    (complete : cached fs = some wire) :
    emitted fs + publications fs ≤ (chunks fs).length + 2 * wire.length := by
  have := append_volume fs wire complete
  have := publication_bound fs
  omega

theorem missing_input (names : List Name) (n : Name) (mem : n ∈ names)
    (absent : lookup n = none) : expand lookup names = none := by
  induction names with
  | nil => contradiction
  | cons x tail ih =>
    rcases List.mem_cons.mp mem with h | h
    · subst x
      simp [expand, record, absent, join]
    · rw [expand, ih h]
      cases record lookup x <;> rfl

theorem missing_never_hits (fs : List (Frame lookup)) (n : Name)
    (mem : n ∈ paths fs) (absent : lookup n = none) : cached fs = none := by
  rw [cached_eq, missing_input _ n mem absent]

-- Calendar evidence is revalidated outside the shared blocks. The fixed
-- prefix contains the compiler action, environment and directory snapshot.
def guarded (contextBytes marker today : Bytes) (stamp : Option Bytes)
    (body : Option Bytes) : Option Bytes :=
  match stamp with
  | none => join (some contextBytes) body
  | some day =>
    if day = today ∧ today ≠ [] then
      join (some (contextBytes ++ marker ++ day ++ 0 :: day)) body
    else none

theorem stale_day (contextBytes marker today day : Bytes) (changed : day ≠ today)
    (fs : List (Frame lookup)) :
    guarded contextBytes marker today (some day) (cached fs) = none := by
  simp [guarded, changed]

-- The finalizer is opaque. Equality holds on its exact input independently
-- of any properties of the finalizer and for every record-aligned partition.
theorem same_key (finalize : Bytes → Bytes) (contextBytes marker today : Bytes)
    (stamp : Option Bytes) (fs : List (Frame lookup)) (expected : List Name)
    (partition : paths fs = expected) :
    (guarded contextBytes marker today stamp (cached fs)).map finalize =
    (guarded contextBytes marker today stamp (expand lookup expected)).map finalize := by
  rw [cached_eq, partition]

-- Count requested guarded-digest lookups, not elapsed time. A missing record
-- can stop execution early, so scheduled is an upper bound in that case.
def scheduled : List (Frame lookup) → Nat
  | [] => 0
  | f :: fs => (if f.hit then 0 else f.paths.length) + scheduled fs

def saved : List (Frame lookup) → Nat
  | [] => 0
  | f :: fs => (if f.hit then f.paths.length else 0) + saved fs

theorem accounting (fs : List (Frame lookup)) :
    scheduled fs + saved fs = (paths fs).length := by
  induction fs with
  | nil => rfl
  | cons f fs ih =>
    rw [scheduled, saved]
    change _ = (f.paths ++ paths fs).length
    rw [List.length_append]
    cases f.hit <;> simp only [Bool.false_eq_true, ↓reduceIte] <;> omega

theorem lookup_bound (fs : List (Frame lookup)) : scheduled fs ≤ (paths fs).length := by
  have := accounting fs
  omega

theorem beneficial (fs : List (Frame lookup)) (reuse : 0 < saved fs) :
    scheduled fs < (paths fs).length := by
  have := accounting fs
  omega

-- Consider a serial stream of qualifying low-overlap depfiles. Eligibility
-- increments the cold counter on a trial and on a bypass in this stream.
-- On the zero-based call n, test the first three and then each multiple of 16.
-- Interleaved workers or reset after a good hit are outside this count. The
-- equality theorems above allow arbitrary bypasses in either case.
def attempts : Nat → Nat
  | 0 => 0
  | n + 1 => attempts n + if n < 3 ∨ n % 16 = 0 then 1 else 0

theorem periodic_trials (n : Nat) :
    attempts (n + 1) = min (n + 1) 3 + n / 16 := by
  induction n with
  | zero => decide
  | succ n ih =>
    rw [attempts, ih]
    split <;> omega

-- An index and length alone can accept a stale block. These two legal,
-- equal-length records differ even under a constant per-file observation.
def a : Name := ⟨[65], by simp [Valid]⟩
def b : Name := ⟨[66], by simp [Valid]⟩

-- Without the boundary check, one name containing a raw LF can be
-- indistinguishable from two legal names.
theorem raw_lf_ambiguous : ([65, 10, 66] : Bytes) ++ [10] = encode [a, b] := by decide

example : (encode [a]).length = (encode [b]).length ∧
    expand (fun _ => some [1]) [a] ≠ expand (fun _ => some [1]) [b] := by decide

end CX.Build.DependencyBlocks
