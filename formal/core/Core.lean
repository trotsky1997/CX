-- Models of the library contracts. No claim of compiler or ABI verification.
import Std

namespace CX.Core

def make (lo hi x : Int) : Option Int :=
  if lo ≤ x ∧ x ≤ hi then some x else none

theorem accepted (lo hi x : Int) :
    make lo hi x = some x ↔ lo ≤ x ∧ x ≤ hi := by
  simp [make]

theorem preserved (lo hi x y : Int) (h : make lo hi x = some y) :
    x = y := by
  unfold make at h
  split at h <;> simp_all

theorem add_fails (lo hi a b : Int) :
    make lo hi (a + b) = none ↔ a + b < lo ∨ hi < a + b := by
  unfold make
  split <;> simp <;> omega

theorem slice_bounds (size start count : Nat) :
    start ≤ size ∧ count ≤ size - start ↔ start + count ≤ size := by
  omega

theorem index_bound (i : Int) (h : make 0 99 i = some i) :
    0 ≤ 2 * i + 1 ∧ 2 * i + 1 < 200 := by
  have hi := (accepted 0 99 i).mp h
  omega

theorem copy_prefix (done chunk rest : List UInt8) :
    (done ++ chunk) ++ rest = done ++ (chunk ++ rest) := by
  exact List.append_assoc done chunk rest

end CX.Core
