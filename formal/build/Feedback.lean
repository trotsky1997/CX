/-
SPDX-License-Identifier: Apache-2.0
Model of CI observations and admissible latency samples. The driver supplies
the facts and a monotonic clock. This file does not establish those premises.
-/
import Std

namespace CX.Build.Feedback

inductive Verdict where
  | passed | failed | blocked | stale | diverged
  deriving Repr, DecidableEq

def gate (covered collected observed stale diverged failed : Bool) : Verdict :=
  if stale then .stale
  else if diverged then .diverged
  else if covered && collected && observed then
    if failed then .failed else .passed
  else .blocked

def complete (v : Verdict) : Bool := v == .passed || v == .failed

theorem valid_completion (a b c d e f : Bool) :
    complete (gate a b c d e f) = true ↔
      a = true ∧ b = true ∧ c = true ∧ d = false ∧ e = false := by
  cases a <;> cases b <;> cases c <;> cases d <;> cases e <;> cases f <;> decide

theorem verified_success (a b c d e f : Bool) :
    gate a b c d e f = .passed ↔
      a = true ∧ b = true ∧ c = true ∧ d = false ∧ e = false ∧ f = false := by
  cases a <;> cases b <;> cases c <;> cases d <;> cases e <;> cases f <;> decide

theorem stale_dominates (a b c e f : Bool) : gate a b c true e f = .stale := rfl

def sample (start stop : Nat) (v : Verdict) : Option Nat :=
  if start ≤ stop ∧ complete v then some (stop - start) else none

theorem inadmissible (a b : Nat) (v : Verdict) (h : complete v = false) :
    sample a b v = none := by simp [sample, h]

theorem ordered (start early finish : Nat) (v : Verdict) (n : Nat)
    (h : sample start finish v = some n) (order : early ≤ finish) :
    early - start ≤ n := by
  unfold sample at h
  split at h
  · cases h
    omega
  · contradiction

-- Counterexample to treating the first available time as a successful build.
theorem shortcut_lies : sample 0 1 (gate false true true false false false) = none ∧
    sample 0 40 (gate true true true false false false) = some 40 := by decide

structure Handoff where
  reported : Bool
  distinct : Bool
  matched : Bool

def reproduced (h : Handoff) : Bool := h.reported && h.distinct && h.matched

def hits : List Handoff → Nat
  | [] => 0
  | x :: xs => (if reproduced x then 1 else 0) + hits xs

theorem bounded (xs : List Handoff) : hits xs ≤ xs.length := by
  induction xs with
  | nil => simp [hits]
  | cons x xs ih =>
    simp only [hits, List.length_cons]
    split <;> omega

theorem absent_in_denominator (xs : List Handoff) (d m : Bool) :
    hits (⟨false,d,m⟩ :: xs) = hits xs ∧
    (Handoff.mk false d m :: xs).length = xs.length + 1 := by
  simp [hits, reproduced]

theorem same_runner (r m : Bool) : reproduced ⟨r,false,m⟩ = false := by
  simp [reproduced]

def bit (i mask : Nat) : Bool := (i &&& mask) != 0

def label : Verdict → String
  | .passed => "passed"
  | .failed => "failed"
  | .blocked => "blocked"
  | .stale => "stale"
  | .diverged => "diverged"

def rows : IO Unit := do
  for i in [:64] do
    let v := gate (bit i 1) (bit i 2) (bit i 4) (bit i 8) (bit i 16) (bit i 32)
    IO.println s!"gate {i} {label v} {if complete v then 1 else 0}"
  for i in [:8] do
    let valid := reproduced ⟨bit i 1, bit i 2, bit i 4⟩
    IO.println s!"count {i} {if valid then 1 else 0}"

end CX.Build.Feedback

open CX.Build.Feedback
#print axioms valid_completion
#print axioms verified_success
#print axioms stale_dominates
#print axioms inadmissible
#print axioms ordered
#print axioms shortcut_lies
#print axioms bounded
#print axioms absent_in_denominator
#print axioms same_runner
#eval rows
