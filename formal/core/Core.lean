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

theorem rejected (lo hi x : Int) :
    make lo hi x = none ↔ x < lo ∨ hi < x := by
  unfold make
  split <;> simp <;> omega

theorem add_fails (lo hi a b : Int) :
    make lo hi (a + b) = none ↔ a + b < lo ∨ hi < a + b :=
  rejected lo hi (a + b)

theorem sub_fails (lo hi a b : Int) :
    make lo hi (a - b) = none ↔ a - b < lo ∨ hi < a - b :=
  rejected lo hi (a - b)

-- Characterizes the exact product; it does not formalize C++ signed division.
theorem mul_fails (lo hi a b : Int) :
    make lo hi (a * b) = none ↔ a * b < lo ∨ hi < a * b :=
  rejected lo hi (a * b)

-- These are the pre-operation branches in try_add and try_sub. The bounds
-- premise holds for a typed operand a. Do not first evaluate a ± b in T.
theorem add_guard (lo hi a b : Int) (h : lo ≤ a ∧ a ≤ hi) :
    ((0 < b ∧ hi - b < a) ∨ (b < 0 ∧ a < lo - b)) ↔
    make lo hi (a + b) = none := by
  rw [add_fails]
  omega

theorem sub_guard (lo hi a b : Int) (h : lo ≤ a ∧ a ≤ hi) :
    ((0 < b ∧ a < lo + b) ∨ (b < 0 ∧ hi + b < a)) ↔
    make lo hi (a - b) = none := by
  rw [sub_fails]
  omega

theorem at_bounds (lo hi size i : Int) (h : make lo hi i = some i)
    (nonneg : 0 ≤ lo) (extent : hi < size) :
    0 ≤ i ∧ i < size := by
  have bounds := (accepted lo hi i).mp h
  omega

theorem slice_bounds (size start count : Nat) :
    start ≤ size ∧ count ≤ size - start ↔ start + count ≤ size := by
  omega

theorem arena_next (capacity used count : Nat) (h : used ≤ capacity)
    (fits : count ≤ capacity - used) :
    used ≤ used + count ∧ used + count ≤ capacity := by
  omega

theorem arena_contained (capacity used count i : Nat) (h : used ≤ capacity)
    (fits : count ≤ capacity - used) (inside : i < count) :
    used ≤ used + i ∧ used + i < capacity := by
  have next := arena_next capacity used count h fits
  omega

theorem index_bound (i : Int) (h : make 0 99 i = some i) :
    0 ≤ 2 * i + 1 ∧ 2 * i + 1 < 200 := by
  have hi := (accepted 0 99 i).mp h
  omega

theorem copy_prefix (done chunk rest : List UInt8) :
    (done ++ chunk) ++ rest = done ++ (chunk ++ rest) := by
  exact List.append_assoc done chunk rest

end CX.Core

-- Public propositions used by the Core catalogue. The replay harness checks
-- each proof against this separate type, including all premises.
namespace CX.Core.Claims

def accepted : Prop := ∀ lo hi x, make lo hi x = some x ↔ lo ≤ x ∧ x ≤ hi
def preserved : Prop := ∀ lo hi x y, make lo hi x = some y → x = y
def rejected : Prop := ∀ lo hi x, make lo hi x = none ↔ x < lo ∨ hi < x
def add_fails : Prop := ∀ (lo hi a b : Int),
    make lo hi (a + b) = none ↔ a + b < lo ∨ hi < a + b
def sub_fails : Prop := ∀ (lo hi a b : Int),
    make lo hi (a - b) = none ↔ a - b < lo ∨ hi < a - b
def mul_fails : Prop := ∀ (lo hi a b : Int),
    make lo hi (a * b) = none ↔ a * b < lo ∨ hi < a * b
def add_guard : Prop := ∀ (lo hi a b : Int), (lo ≤ a ∧ a ≤ hi) →
    (((0 < b ∧ hi - b < a) ∨ (b < 0 ∧ a < lo - b)) ↔ make lo hi (a + b) = none)
def sub_guard : Prop := ∀ (lo hi a b : Int), (lo ≤ a ∧ a ≤ hi) →
    (((0 < b ∧ a < lo + b) ∨ (b < 0 ∧ hi + b < a)) ↔ make lo hi (a - b) = none)
def at_bounds : Prop := ∀ (lo hi size i : Int), make lo hi i = some i →
    0 ≤ lo → hi < size → 0 ≤ i ∧ i < size
def slice_bounds : Prop := ∀ (size start count : Nat),
    start ≤ size ∧ count ≤ size - start ↔ start + count ≤ size
def arena_next : Prop := ∀ (capacity used count : Nat), used ≤ capacity →
    count ≤ capacity - used → used ≤ used + count ∧ used + count ≤ capacity
def arena_contained : Prop := ∀ (capacity used count i : Nat), used ≤ capacity →
    count ≤ capacity - used → i < count → used ≤ used + i ∧ used + i < capacity
def index_bound : Prop := ∀ (i : Int), make 0 99 i = some i →
    0 ≤ 2 * i + 1 ∧ 2 * i + 1 < 200
def copy_prefix : Prop := ∀ (done chunk rest : List UInt8),
    (done ++ chunk) ++ rest = done ++ (chunk ++ rest)

end CX.Core.Claims

-- An executable oracle for the consumer tests, separate from the proofs.
-- Each operation emits a success byte and the low eight bits of its value.
namespace CX.Core

private def record8 (out : ByteArray) (lo hi x : Int) : ByteArray :=
  match make lo hi x with
  | none => (out.push 0).push 0
  | some v => (out.push 1).push (v + 256).toNat.toUInt8

def arithmetic8 : ByteArray := Id.run do
  let mut out := ByteArray.empty
  for lo in ([0, -128] : List Int) do
    let hi := lo + 255
    for i in [:256] do
      let a := lo + Int.ofNat i
      for j in [:256] do
        let b := lo + Int.ofNat j
        out := record8 out lo hi (a + b)
        out := record8 out lo hi (a - b)
        out := record8 out lo hi (a * b)
  return out

end CX.Core
