import Lifetime

/-!
A finite parameter model for the four types exercised by the mixed C++
fixture. The target is the C++ declaration emitted by cx.cpp2/1.
"Plain" denotes a shared, non-template C++ interface that does not expose
the experimental out<T> wrapper. This is a design constraint on a public
interface, not a restriction on which sources CX can pass to cppfront.
-/
namespace Cpp2.Boundary

inductive Ty where
  | i32 | boolean | string | tracked
  deriving DecidableEq, Repr

structure Param where
  ty : Ty
  mode : Mode
  deriving DecidableEq, Repr

inductive Passing where
  | value | constRef | mutableRef | rvalueRef | wrapper | forwardingTemplate
  deriving DecidableEq, Repr

structure CxxParam where
  ty : Ty
  passing : Passing
  deriving DecidableEq, Repr

/-- In this universe only int and bool are cheap nonclass inputs. -/
def byValue : Ty → Bool
  | .i32 | .boolean => true
  | .string | .tracked => false

def emitted (p : Param) : CxxParam := ⟨p.ty,
  match p.mode with
  | .input => if byValue p.ty then .value else .constRef
  | .inputRef => .constRef
  | .copy | .transfer => .value
  | .output => .wrapper
  | .update => .mutableRef
  | .rvalueRef => .rvalueRef
  | .forwardBorrow | .forwardConsume => .forwardingTemplate⟩

def plain : CxxParam → Bool
  | ⟨_, .wrapper⟩ | ⟨_, .forwardingTemplate⟩ => false
  | _ => true

/-- Independent source-side policy. The public header contains ordinary
    parameter types. Keep output construction and forwarding behind it. -/
def exportMode : Mode → Bool
  | .output | .forwardBorrow | .forwardConsume => false
  | _ => true

theorem parameter_boundary (p : Param) : plain (emitted p) = exportMode p.mode := by
  obtain ⟨t, m⟩ := p
  cases t <;> cases m <;> rfl

theorem readonly_input (t : Ty) :
    (emitted ⟨t, .input⟩).passing = .value ∨
    (emitted ⟨t, .input⟩).passing = .constRef := by
  cases t <;> decide

theorem scalar_copy_and_input (t : Ty) (small : byValue t = true) :
    emitted ⟨t, .copy⟩ = emitted ⟨t, .input⟩ := by simp [emitted, small]

theorem distinct_references (t : Ty) :
    emitted ⟨t, .inputRef⟩ ≠ emitted ⟨t, .update⟩ ∧
    emitted ⟨t, .update⟩ ≠ emitted ⟨t, .rvalueRef⟩ ∧
    emitted ⟨t, .output⟩ ≠ emitted ⟨t, .update⟩ := by
  cases t <;> decide

/-- A cast enabling a T&& binding has no transfer effect in itself. A
    call whose implementation consumes the referent needs a separate
    summary. A by-value parameter reached by a known class move is a
    transfer even though its C++ signature is the ordinary value type. -/
def argumentEffect (param : Param) (explicitMove writable : Bool) : Mode :=
  if param.mode = .copy ∧ param.ty = .string ∧ explicitMove ∧ writable then
    .transfer
  else
    param.mode

theorem transfer_evidence (param : Param) (move writable : Bool)
    (initial : param.mode ≠ .transfer)
    (changed : argumentEffect param move writable = .transfer) :
    param.mode = .copy ∧ param.ty = .string ∧ move = true ∧ writable = true := by
  unfold argumentEffect at changed
  split at changed
  · assumption
  · exact False.elim (initial changed)

theorem conversion_preserves_signature (param : Param) (move writable : Bool) :
    emitted {param with mode := argumentEffect param move writable} = emitted param := by
  unfold argumentEffect
  split
  · rename_i evidence
    simp [emitted, evidence.1]
  · rfl

theorem binding_does_not_transfer (slot : Slot) (s : Frame) :
    (Source.call [⟨slot, .rvalueRef⟩] none).step s = s := by
  rfl

theorem transfer_requires_recovery (slot : Slot) (f : Facts) :
    let after := (Source.call [⟨slot, .transfer⟩] none).post f
    (Source.observe [slot]).check after = false ∧
    (Source.observe [slot]).check ((Source.compute [] slot).post after) = true ∧
    (Source.observe [slot]).check ((Source.call [⟨slot, .output⟩] none).post after) = true := by
  simp [Source.check, Source.valid, Source.inputs, Source.post, Source.writes,
    Argument.writes, latest, Need.check, Phase.only]

theorem scalar_cast_preserves_owner (writable : Bool) :
    argumentEffect ⟨.i32, .copy⟩ true writable = .copy := by
  simp [argumentEffect]

theorem cast_only_rule_is_too_strong :
    let read := Source.observe [0]
    let ready : Facts := fun _ => Phase.ready.only
    read.check ((Source.call [⟨0, .transfer⟩] none).post ready) = false ∧
    read.check ((Source.call [⟨0, .rvalueRef⟩] none).post ready) = true := by decide

inductive Origin where
  | automatic | byValueParameter | fullExpression | caller | staticStorage
  deriving DecidableEq, Repr

/-- A by-value result has no escaping reference. A caller-owned reference
    must carry evidence that its storage outlives the intended use. -/
inductive Result where
  | unit
  | owned (ty : Ty)
  | borrowed (ty : Ty) (fromWhere : Origin) (outlivesUse : Bool)
  deriving DecidableEq, Repr

def stable : Result → Bool
  | .borrowed _ .staticStorage _ => true
  | .borrowed _ .caller evidence => evidence
  | .borrowed .. => false
  | _ => true

theorem borrowed_lifetime {t : Ty} {o : Origin} {b : Bool}
    (ok : stable (.borrowed t o b) = true) :
    o = .staticStorage ∨ (o = .caller ∧ b = true) := by
  cases o <;> simp_all [stable]

inductive ReturnType where
  | unit | owned (ty : Ty) | reference (ty : Ty)
  deriving DecidableEq, Repr

def Result.type : Result → ReturnType
  | .unit => .unit
  | .owned t => .owned t
  | .borrowed t _ _ => .reference t

/-- Same target, runtime, language ABI, exception and standard library
    settings are a premise. They are represented by an opaque context key. -/
structure Contract where
  context : String
  qualifiedName : String
  parameters : List Param
  returns : Result
  mayThrow : Bool
  deriving DecidableEq, Repr

structure Signature where
  context : String
  qualifiedName : String
  parameters : List CxxParam
  returns : ReturnType
  mayThrow : Bool
  deriving DecidableEq, Repr

def signature (f : Contract) : Signature :=
  ⟨f.context, f.qualifiedName, f.parameters.map emitted, f.returns.type, f.mayThrow⟩

def accept (f : Contract) (peer : Signature) : Bool :=
  f.parameters.all (fun p => exportMode p.mode) &&
  stable f.returns && decide (signature f = peer)

theorem boundary_sound {f : Contract} {peer : Signature} (ok : accept f peer = true) :
    peer = signature f ∧ stable f.returns = true ∧ ∀ p ∈ peer.parameters, plain p = true := by
  rw [accept, Bool.and_eq_true, Bool.and_eq_true] at ok
  have eq := of_decide_eq_true ok.2
  refine ⟨eq.symm, ok.1.2, ?_⟩
  rw [← eq]
  intro param member
  obtain ⟨p, inside, rfl⟩ := List.mem_map.mp member
  exact (parameter_boundary p).trans (List.all_eq_true.mp ok.1.1 p inside)

theorem bidirectional {left right : Contract} {common : Signature}
    (l : accept left common = true) (r : accept right common = true) :
    signature left = signature right :=
  (boundary_sound l).1.symm.trans (boundary_sound r).1

/-- A non-template GNU C++ name normally omits its result type.
    A simulated names-and-parameters-only comparison accepts this pair. -/
def byCopy : Contract :=
  ⟨"native", "bridge::by_copy", [⟨.i32, .copy⟩], .owned .i32, true⟩

def wrongReturn : Signature := {signature byCopy with returns := .owned .boolean}

theorem mismatch_hidden_by_name :
    (signature byCopy).qualifiedName = wrongReturn.qualifiedName ∧
    (signature byCopy).parameters = wrongReturn.parameters ∧
    accept byCopy wrongReturn = false := by decide

theorem lifetime_not_in_signature :
    let good := {byCopy with returns := .borrowed .i32 .staticStorage true}
    let bad := {byCopy with returns := .borrowed .i32 .automatic true}
    signature good = signature bad ∧ accept good (signature good) = true ∧
    accept bad (signature good) = false := by decide

/-! Category selection for a simple, mutable named argument. A downstream
    C++ overload set need not be available in Cpp2 name lookup. This model
    compares an ordinary T& / T&& pair and has no conversion ranking. -/
inductive Category where
  | lvalue | rvalue
  deriving DecidableEq, Repr

inductive Syntax where
  | named
  | explicitMove
  | forward (origin : Category)
  deriving DecidableEq, Repr

inductive Destination where
  | inout | external | knownSink
  deriving DecidableEq, Repr

def category (target : Destination) (lastUse : Bool) : Syntax → Category
  | .explicitMove => .rvalue
  | .forward origin => origin
  | .named => if lastUse && target == .knownSink then .rvalue else .lvalue

def overload : Category → Passing
  | .lvalue => .mutableRef
  | .rvalue => .rvalueRef

def canBind (target : Passing) (actual : Category) : Bool :=
  match target with
  | .mutableRef => actual == .lvalue
  | .rvalueRef => actual == .rvalue
  | _ => true

theorem last_use_inout_binds (last : Bool) :
    canBind .mutableRef (category .inout last .named) = true := by
  cases last <;> rfl

theorem external_named_stable (last : Bool) :
    overload (category .external last .named) = .mutableRef ∧
    overload (category .external last .explicitMove) = .rvalueRef := by
  cases last <;> exact ⟨rfl, rfl⟩

theorem forwarding_preserves_overload (actual : Category) (last : Bool) :
    overload (category .external last (.forward actual)) = overload actual := by rfl

def implicitLastUse (last : Bool) := if last then Category.rvalue else Category.lvalue

theorem implicit_move_changes_overload :
    canBind .mutableRef (implicitLastUse true) = false ∧
    overload (implicitLastUse true) ≠ overload (category .external true .named) := by decide

end Cpp2.Boundary
