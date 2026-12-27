import MemoriaAnularis.Word

/-!
# MemoriaAnularis, the loculi of a ring on any count of threads

The state holds the lock words of the C and the keepout table. Each thread runs one atomic step at a time, and the
threads interleave in any order. The steps of a thread are the steps of `memoria_anularis.c`:

* `loculus_ready` loads the free word and then the pinned word of lock word 0. Where no loculus is ready there and the
  build has a second word, it loads the two words of lock word 1. `loculus_next` then gives the lowest ready bit plus
  the first loculus of the word.

* `loculus_hold` sets the bit with one fetch-or. A thread that finds the bit clear took the loculus, and it then
  writes the three fields of the keepout, one at a time. A caller can hold any index, with or without
  `loculus_ready`, so a step takes any index.

* `loculus_drop` clears the bit with one fetch-and. The thread that took the loculus drops it. An index that names no
  loculus clears nothing.

* `loculus_mark` sets a free bit with one fetch-or.

The build has `N` loculi and lock words of `W` bits, with `N` at most `2 * W`. The theorems hold for one word and for
two, in each state that the threads can reach:

* `one_holder`: no two threads hold one loculus.

* `hold_exact`: a hold takes the loculus where no thread holds it, and is refused where one does. An index past the
  loculi is always refused.

* `drop_only`: a drop frees its own loculus and leaves each other loculus of both words as it was.

* `keepout_kept`: from the end of its hold to its drop, the keepout of a thread is the region that it gave.

* `second_word`: a thread goes to the second word only where each loculus of the first word was held at its load.

* `pick_free`: the loculus that `loculus_next` gives is one of the build, and it was free at the load of its word.
  Each lower loculus of that word was held at that load.

* `pick_none`: where `loculus_next` gives -1, each loculus was held at the load of its word.

* `room`: where fewer than `N` loculi are held, `loculus_ready` and `loculus_next` give a loculus to a thread that no
  other thread interrupts, and the hold of it succeeds. The drops can come in any order.
-/

namespace MemoriaAnularis.Loculi

/-- A function with the value at one point changed. -/
def put {β : Type} (f : Nat → β) (k : Nat) (v : β) : Nat → β := fun j => if j = k then v else f j

@[simp] theorem put_same {β : Type} (f : Nat → β) (k : Nat) (v : β) : put f k v k = v := by simp [put]

@[simp] theorem put_other {β : Type} (f : Nat → β) (k j : Nat) (v : β) (h : j ≠ k) : put f k v j = f j := by
  simp [put, h]

/-- The build: the width of a lock word, the count of loculi, and the count of the zeros below the lowest bit. -/
structure Build where
  W : Nat
  N : Nat
  trail : BitVec W → Nat
  wide : 0 < W
  fits : N ≤ 2 * W
  lowest : ∀ m : BitVec W, m ≠ 0 → Lowest m (trail m)

/-- The three widths of the library, each with its own `ring_trail`. -/
def build16 (N : Nat) (h : N ≤ 32) : Build := ⟨16, N, fun m => (trail16 m).toNat, by decide, h, trail_16⟩
def build32 (N : Nat) (h : N ≤ 64) : Build := ⟨32, N, fun m => (trail32 m).toNat, by decide, h, trail_32⟩
def build64 (N : Nat) (h : N ≤ 128) : Build := ⟨64, N, fun m => (trail64 m).toNat, by decide, h, trail_64⟩

/-- `mmgr_ring_span`: the region that a loculus keeps out. -/
structure Span where
  buf : Nat
  bytes : Nat
  readOffset : Nat
  deriving DecidableEq

/-- Where a thread is. `loads w` is ahead of the load of the free word of lock word `w`. `loaded w g` has that word.
`picked i` and `full` have the answer of `loculus_next`. `writes i sp k` holds loculus `i` and wrote `k` fields of its
keepout. `holds i sp` holds it with the keepout written. -/
inductive Phase (W : Nat) where
  | idle
  | loads (w : Nat)
  | loaded (w : Nat) (g : BitVec W)
  | picked (i : Nat)
  | full
  | writes (i : Nat) (sp : Span) (k : Nat)
  | holds (i : Nat) (sp : Span)
  | refused

/-- The loculus that a thread holds. -/
def Phase.held {W : Nat} : Phase W → Option Nat
  | .writes i _ _ => some i
  | .holds i _ => some i
  | _ => none

structure State (W : Nat) where
  gratis : Nat → BitVec W
  pinned : Nat → BitVec W
  keepout : Nat → Span
  threads : Nat → Phase W

variable (B : Build)

/-- Whether loculus `i` is held: its bit of its pinned word. -/
def pin (s : State B.W) (i : Nat) : Bool := (s.pinned (i / B.W)).getLsbD (i % B.W)

/-- `ring_word_ready`: the loculi of lock word `w` that are free and not pinned. -/
def ready (g p : BitVec B.W) (w : Nat) : BitVec B.W := g &&& ~~~p &&& allOf B.W B.N w

/-- The answer of the two loads of lock word `w`: the loculus of the lowest ready bit, the second word, or none. -/
def answer (g p : BitVec B.W) (w : Nat) : Phase B.W :=
  if ready B g p w ≠ 0 then .picked (w * B.W + B.trail (ready B g p w))
  else if w = 0 ∧ B.W < B.N then .loads 1
  else .full

/-- The write of field `k` of a keepout. -/
def field (old sp : Span) : Nat → Span
  | 0 => { old with buf := sp.buf }
  | 1 => { old with bytes := sp.bytes }
  | _ => { old with readOffset := sp.readOffset }

/-- `loculus_hold`: the fetch-or on the pinned word. -/
def holdStep (s : State B.W) (u i : Nat) (sp : Span) : State B.W :=
  if i < B.N then
    { s with
      pinned := put s.pinned (wordOf B.W B.N i) (s.pinned (wordOf B.W B.N i) ||| bitOf B.W B.N i)
      threads := put s.threads u
        (if (s.pinned (wordOf B.W B.N i) &&& bitOf B.W B.N i) ≠ 0 then .refused else .writes i sp 0) }
  else { s with threads := put s.threads u .refused }

/-- `loculus_drop`: the fetch-and on the pinned word. -/
def dropWord (p : Nat → BitVec B.W) (i : Nat) : Nat → BitVec B.W :=
  put p (wordOf B.W B.N i) (p (wordOf B.W B.N i) &&& ~~~bitOf B.W B.N i)

/-- One atomic step of one thread. -/
inductive Step : State B.W → State B.W → Prop where
  | ask {s} (u : Nat) (h : (s.threads u).held = none) : Step s { s with threads := put s.threads u (.loads 0) }
  | loadFree {s} (u w : Nat) (h : s.threads u = .loads w) :
      Step s { s with threads := put s.threads u (.loaded w (s.gratis w)) }
  | loadPinned {s} (u w : Nat) (g : BitVec B.W) (h : s.threads u = .loaded w g) :
      Step s { s with threads := put s.threads u (answer B g (s.pinned w) w) }
  | hold {s} (u i : Nat) (sp : Span) (h : (s.threads u).held = none) : Step s (holdStep B s u i sp)
  | writeField {s} (u i : Nat) (sp : Span) (k : Nat) (h : s.threads u = .writes i sp k) :
      Step s { s with keepout := put s.keepout i (field (s.keepout i) sp k),
                      threads := put s.threads u (if k < 2 then .writes i sp (k + 1) else .holds i sp) }
  | drop {s} (u i : Nat) (sp : Span) (h : s.threads u = .holds i sp) :
      Step s { s with pinned := dropWord B s.pinned i, threads := put s.threads u .idle }
  | dropNone {s} (i : Nat) (h : B.N ≤ i) : Step s { s with pinned := dropWord B s.pinned i }
  | mark {s} (i : Nat) :
      Step s { s with gratis := put s.gratis (wordOf B.W B.N i) (s.gratis (wordOf B.W B.N i) ||| bitOf B.W B.N i) }

/-- `mmgr_anular_init`: each loculus free, none pinned. -/
def start : State B.W := ⟨fun w => allOf B.W B.N w, fun _ => 0, fun _ => ⟨0, 0, 0⟩, fun _ => .idle⟩

inductive Reach : State B.W → Prop where
  | start : Reach (start B)
  | step {s s'} : Reach s → Step B s s' → Reach s'

/-! ## The bits of a hold and a drop -/

theorem wordOf_lt (i : Nat) (hi : i < B.N) : wordOf B.W B.N i = i / B.W := wordOf_div B.W B.N i B.wide B.fits hi

/-- The fetch-or sets the bit of loculus `i` and no other bit of the two words. -/
theorem pin_or (p : Nat → BitVec B.W) (i j : Nat) (hi : i < B.N) :
    (put p (wordOf B.W B.N i) (p (wordOf B.W B.N i) ||| bitOf B.W B.N i) (j / B.W)).getLsbD (j % B.W) =
      ((p (j / B.W)).getLsbD (j % B.W) || decide (j = i)) := by
  rw [wordOf_lt B i hi]
  by_cases hw : j / B.W = i / B.W
  · rw [hw, put_same, BitVec.getLsbD_or, bitOf_bit _ _ _ _ B.wide hi]
    congr 1
    by_cases h : j = i
    · simp [h]
    · have : j % B.W ≠ i % B.W := fun e => h (same_loculus B.W j i hw e)
      simp [h, this]
  · rw [put_other _ _ _ _ hw]
    have : j ≠ i := fun e => hw (by rw [e])
    simp [this]

/-- The fetch-and clears the bit of loculus `i` and no other bit of the two words. -/
theorem pin_and (p : Nat → BitVec B.W) (i j : Nat) (hi : i < B.N) :
    (dropWord B p i (j / B.W)).getLsbD (j % B.W) = ((p (j / B.W)).getLsbD (j % B.W) && !decide (j = i)) := by
  have hm : j % B.W < B.W := Nat.mod_lt _ B.wide
  unfold dropWord
  rw [wordOf_lt B i hi]
  by_cases hw : j / B.W = i / B.W
  · rw [hw, put_same, BitVec.getLsbD_and, BitVec.getLsbD_not, bitOf_bit _ _ _ _ B.wide hi]
    by_cases h : j = i
    · simp [h]
    · have : j % B.W ≠ i % B.W := fun e => h (same_loculus B.W j i hw e)
      simp [h, this, hm]
  · rw [put_other _ _ _ _ hw]
    have : j ≠ i := fun e => hw (by rw [e])
    simp [this]

/-- A drop of an index that names no loculus changes no word. -/
theorem drop_none (p : Nat → BitVec B.W) (i : Nat) (h : B.N ≤ i) : dropWord B p i = p := by
  funext w
  have : ¬ i < B.N := by omega
  unfold dropWord put bitOf
  simp only [this, ite_false]
  split
  · rename_i e; subst e; simp
  · rfl

/-- The test of the hold, `(prev & bit) != 0`, is the bit of the loculus. -/
theorem test_is_pin (s : State B.W) (i : Nat) (hi : i < B.N) :
    (s.pinned (wordOf B.W B.N i) &&& bitOf B.W B.N i) ≠ 0 ↔ pin B s i = true := by
  have hm : i % B.W < B.W := Nat.mod_lt _ B.wide
  rw [wordOf_lt B i hi]
  constructor
  · intro h
    cases hp : pin B s i with
    | true => rfl
    | false =>
      exfalso
      apply h
      apply BitVec.eq_of_getLsbD_eq
      intro k _
      rw [BitVec.getLsbD_and, bitOf_bit _ _ _ _ B.wide hi]
      by_cases hk : k = i % B.W
      · subst hk
        have : (s.pinned (i / B.W)).getLsbD (i % B.W) = false := hp
        simp [this]
      · simp [hk]
  · intro h e
    have this : (s.pinned (i / B.W) &&& bitOf B.W B.N i).getLsbD (i % B.W) = false := by rw [e]; simp
    rw [BitVec.getLsbD_and, bitOf_bit _ _ _ _ B.wide hi] at this
    have hp : (s.pinned (i / B.W)).getLsbD (i % B.W) = true := h
    simp [hp] at this

/-! ## The invariant -/

/-- The first `k` fields of a keepout are those of `sp`. -/
def written (old sp : Span) (k : Nat) : Prop :=
  (0 < k → old.buf = sp.buf) ∧ (1 < k → old.bytes = sp.bytes) ∧ (2 < k → old.readOffset = sp.readOffset)

/-- What a thread knows of the shared state. -/
def known (s : State B.W) : Phase B.W → Prop
  | .writes i sp k => k ≤ 2 ∧ written (s.keepout i) sp k
  | .holds i sp => s.keepout i = sp
  | .loads w => w * B.W < B.N ∨ w = 0
  | .loaded w g => g = allOf B.W B.N w ∧ (w * B.W < B.N ∨ w = 0)
  | .picked i => i < B.N
  | _ => True

structure Inv (s : State B.W) : Prop where
  free : ∀ w, w < 2 → s.gratis w = allOf B.W B.N w
  heldPinned : ∀ u i, (s.threads u).held = some i → i < B.N ∧ pin B s i = true
  oneHolder : ∀ u v i, (s.threads u).held = some i → (s.threads v).held = some i → u = v
  pinnedHeld : ∀ i, i < B.N → pin B s i = true → ∃ u, (s.threads u).held = some i
  knows : ∀ u, known B s (s.threads u)

/-- The answer of the two loads holds no loculus, and it names one of the build where it names one. -/
theorem answer_held (g p : BitVec B.W) (w : Nat) : (answer B g p w).held = none := by
  unfold answer
  split
  · rfl
  · split <;> rfl

theorem ready_bit (p : BitVec B.W) (w k : Nat) (hk : k < B.W) :
    (ready B (allOf B.W B.N w) p w).getLsbD k = (decide (w * B.W + k < B.N) && !p.getLsbD k) := by
  unfold ready
  rw [BitVec.getLsbD_and, BitVec.getLsbD_and, BitVec.getLsbD_not, allOf_bit _ _ _ _ hk]
  cases decide (w * B.W + k < B.N) <;> cases p.getLsbD k <;> simp [hk]

/-- Where a word has a ready loculus, the lowest one is of the build and is not pinned, and each lower loculus of the
word is pinned. -/
theorem ready_lowest (p : BitVec B.W) (w : Nat) (h : ready B (allOf B.W B.N w) p w ≠ 0) :
    let k := B.trail (ready B (allOf B.W B.N w) p w)
    k < B.W ∧ w * B.W + k < B.N ∧ p.getLsbD k = false ∧ ∀ j, j < k → p.getLsbD j = true := by
  intro k
  obtain ⟨hin, hon, hleast⟩ := B.lowest _ h
  have hk := ready_bit B p w k hin
  rw [hon] at hk
  simp only [Bool.true_eq, Bool.and_eq_true, decide_eq_true_eq, Bool.not_eq_true'] at hk
  refine ⟨hin, hk.1, hk.2, ?_⟩
  intro j hj
  have hjw : j < B.W := Nat.lt_trans hj hin
  have := ready_bit B p w j hjw
  rw [hleast j hj] at this
  have hjn : w * B.W + j < B.N := by have := hk.1; omega
  simpa [hjn] using this

/-- Where a word has no ready loculus, each of its loculi is pinned. -/
theorem ready_none (p : BitVec B.W) (w : Nat) (h : ready B (allOf B.W B.N w) p w = 0) (k : Nat) (hk : k < B.W)
    (hn : w * B.W + k < B.N) : p.getLsbD k = true := by
  have := ready_bit B p w k hk
  rw [h] at this
  simpa [hn] using this

theorem pin_at (s : State B.W) (w k : Nat) (hk : k < B.W) : pin B s (w * B.W + k) = (s.pinned w).getLsbD k := by
  unfold pin
  have h1 : (w * B.W + k) / B.W = w := by
    rw [Nat.mul_comm, Nat.mul_add_div B.wide, Nat.div_eq_of_lt hk, Nat.add_zero]
  have h2 : (w * B.W + k) % B.W = k := by rw [Nat.mul_comm, Nat.mul_add_mod, Nat.mod_eq_of_lt hk]
  rw [h1, h2]

theorem known_answer (s : State B.W) (p : BitVec B.W) (w : Nat) : known B s (answer B (allOf B.W B.N w) p w) := by
  unfold answer
  split
  · rename_i h; exact (ready_lowest B p w h).2.1
  · split
    · rename_i h; exact Or.inl (by have := h.2; omega)
    · trivial

/-- A step that changes no lock word and no keepout, and moves one thread between phases that hold nothing. -/
theorem inv_quiet {s : State B.W} (hs : Inv B s) (u : Nat) (p : Phase B.W) (hu : (s.threads u).held = none)
    (hp : p.held = none) (hk : known B s p) : Inv B { s with threads := put s.threads u p } := by
  have old : ∀ v i, ((put s.threads u p) v).held = some i → (s.threads v).held = some i := by
    intro v i h
    by_cases hv : v = u
    · subst hv; rw [put_same, hp] at h; cases h
    · rwa [put_other _ _ _ _ hv] at h
  constructor
  · exact hs.free
  · intro v i h; exact hs.heldPinned v i (old v i h)
  · intro v w i hv hw; exact hs.oneHolder v w i (old v i hv) (old w i hw)
  · intro i hi h
    obtain ⟨v, hv⟩ := hs.pinnedHeld i hi h
    refine ⟨v, ?_⟩
    have : v ≠ u := by intro e; subst e; rw [hu] at hv; cases hv
    show ((put s.threads u p) v).held = some i
    rw [put_other _ _ _ _ this]; exact hv
  · intro v
    show known B _ ((put s.threads u p) v)
    by_cases hv : v = u
    · subst hv; rw [put_same]
      cases p <;> first | trivial | exact hk
    · rw [put_other _ _ _ _ hv]
      have := hs.knows v
      cases hph : s.threads v <;> rw [hph] at this <;> first | trivial | exact this

theorem pin_start (i : Nat) : pin B (start B) i = false := by simp [pin, start]

theorem inv_start : Inv B (start B) := by
  constructor
  · intro w _; rfl
  · intro u i h; cases h
  · intro u v i h; cases h
  · intro i _ h; rw [pin_start] at h; cases h
  · intro u; trivial

/-- What a thread knows does not change where the keepout of its own loculus does not. -/
theorem known_keep {s t : State B.W} (p : Phase B.W) (h : ∀ i, p.held = some i → t.keepout i = s.keepout i)
    (hk : known B s p) : known B t p := by
  cases p with
  | writes i sp k => show _ ∧ written (t.keepout i) sp k; rw [h i rfl]; exact hk
  | holds i sp => show t.keepout i = sp; rw [h i rfl]; exact hk
  | _ => exact hk

theorem inv_hold {s : State B.W} (hs : Inv B s) (u i : Nat) (sp : Span) (hu : (s.threads u).held = none) :
    Inv B (holdStep B s u i sp) := by
  unfold holdStep
  split
  · rename_i hi
    by_cases ht : (s.pinned (wordOf B.W B.N i) &&& bitOf B.W B.N i) ≠ 0
    · -- the loculus is held, and the fetch-or sets a bit that is on
      have hpin := (test_is_pin B s i hi).mp ht
      have same : ∀ j, pin B { s with
          pinned := put s.pinned (wordOf B.W B.N i) (s.pinned (wordOf B.W B.N i) ||| bitOf B.W B.N i),
          threads := put s.threads u .refused } j = pin B s j := by
        intro j
        show _ = _
        unfold pin
        rw [pin_or B s.pinned i j hi]
        by_cases e : j = i
        · subst e; have : (s.pinned (j / B.W)).getLsbD (j % B.W) = true := hpin; simp [this]
        · simp [e]
      have q := inv_quiet B hs u .refused hu rfl trivial
      rw [ite_eq_left ht]
      constructor
      · exact hs.free
      · intro v j h; rw [same]; exact q.heldPinned v j h
      · exact q.oneHolder
      · intro j hj h; rw [same] at h; exact q.pinnedHeld j hj h
      · intro v; exact known_keep B _ (fun _ _ => rfl) (q.knows v)
    · have hfree : pin B s i = false := by
        cases h : pin B s i with
        | false => rfl
        | true => exact absurd ((test_is_pin B s i hi).mpr h) ht
      have nobody : ∀ v, (s.threads v).held ≠ some i := by
        intro v hv; have := (hs.heldPinned v i hv).2; rw [hfree] at this; cases this
      have now : ∀ j, pin B { s with
          pinned := put s.pinned (wordOf B.W B.N i) (s.pinned (wordOf B.W B.N i) ||| bitOf B.W B.N i),
          threads := put s.threads u (.writes i sp 0) } j = (pin B s j || decide (j = i)) := by
        intro j; exact pin_or B s.pinned i j hi
      rw [ite_eq_right ht]
      have cases_held : ∀ v j, ((put s.threads u (.writes i sp 0 : Phase B.W)) v).held = some j →
          (v = u ∧ j = i) ∨ (v ≠ u ∧ (s.threads v).held = some j) := by
        intro v j h
        by_cases hv : v = u
        · subst hv; rw [put_same] at h
          exact Or.inl ⟨rfl, by cases h; rfl⟩
        · rw [put_other _ _ _ _ hv] at h; exact Or.inr ⟨hv, h⟩
      constructor
      · exact hs.free
      · intro v j h
        rw [now]
        rcases cases_held v j h with ⟨_, hj⟩ | ⟨_, hj⟩
        · subst hj; exact ⟨hi, by simp⟩
        · have := hs.heldPinned v j hj; exact ⟨this.1, by simp [this.2]⟩
      · intro v w j hv hw
        rcases cases_held v j hv with ⟨h1, h2⟩ | ⟨h1, h2⟩ <;> rcases cases_held w j hw with ⟨h3, h4⟩ | ⟨h3, h4⟩
        · rw [h1, h3]
        · subst h2; exact absurd h4 (nobody w)
        · subst h4; exact absurd h2 (nobody v)
        · exact hs.oneHolder v w j h2 h4
      · intro j hj h
        rw [now] at h
        by_cases e : j = i
        · subst e
          exact ⟨u, by show ((put s.threads u _) u).held = _; rw [put_same]; rfl⟩
        · simp only [e, decide_false, Bool.or_false] at h
          obtain ⟨v, hv⟩ := hs.pinnedHeld j hj h
          refine ⟨v, ?_⟩
          have : v ≠ u := by intro e; subst e; rw [hu] at hv; cases hv
          show ((put s.threads u _) v).held = _
          rw [put_other _ _ _ _ this]; exact hv
      · intro v
        show known B _ ((put s.threads u _) v)
        by_cases hv : v = u
        · subst hv; rw [put_same]
          exact ⟨by decide, by unfold written; omega⟩
        · rw [put_other _ _ _ _ hv]; exact known_keep B _ (fun _ _ => rfl) (hs.knows v)
  · exact inv_quiet B hs u .refused hu rfl trivial

theorem field_written (old sp : Span) (k : Nat) (hk : k ≤ 2) (h : written old sp k) :
    written (field old sp k) sp (k + 1) := by
  obtain ⟨h0, h1, h2⟩ := h
  have : k = 0 ∨ k = 1 ∨ k = 2 := by omega
  rcases this with e | e | e <;> subst e <;> refine ⟨?_, ?_, ?_⟩ <;> intro hlt <;>
    first | omega | rfl | exact h0 (by decide) | exact h1 (by decide)

theorem inv_write {s : State B.W} (hs : Inv B s) (u i : Nat) (sp : Span) (k : Nat)
    (hu : s.threads u = .writes i sp k) :
    Inv B { s with keepout := put s.keepout i (field (s.keepout i) sp k),
                   threads := put s.threads u (if k < 2 then .writes i sp (k + 1) else .holds i sp) } := by
  have hheld : (s.threads u).held = some i := by rw [hu]; rfl
  have same : ∀ v, ((put s.threads u (if k < 2 then .writes i sp (k + 1) else .holds i sp : Phase B.W)) v).held =
      (s.threads v).held := by
    intro v
    by_cases hv : v = u
    · subst hv; rw [put_same, hheld]; split <;> rfl
    · rw [put_other _ _ _ _ hv]
  constructor
  · exact hs.free
  · intro v j h; exact hs.heldPinned v j (by rw [← same v]; exact h)
  · intro v w j hv hw; exact hs.oneHolder v w j (by rw [← same v]; exact hv) (by rw [← same w]; exact hw)
  · intro j hj h
    obtain ⟨v, hv⟩ := hs.pinnedHeld j hj h
    exact ⟨v, by rw [← hv]; exact same v⟩
  · intro v
    show known B _ ((put s.threads u _) v)
    by_cases hv : v = u
    · subst hv
      rw [put_same]
      have hk := hs.knows v
      rw [hu] at hk
      obtain ⟨hk2, hw⟩ := hk
      have hnew := field_written (s.keepout i) sp k hk2 hw
      split
      · rename_i hlt
        refine ⟨by omega, ?_⟩
        show written ((put s.keepout i _) i) sp (k + 1)
        rw [put_same]; exact hnew
      · rename_i hge
        show (put s.keepout i _) i = sp
        rw [put_same]
        have e : k = 2 := by omega
        subst e
        obtain ⟨a, b, c⟩ := hnew
        have ha := a (by decide)
        have hb := b (by decide)
        have hc := c (by decide)
        cases h : field (s.keepout i) sp 2
        cases sp
        rw [h] at ha hb hc
        simp_all
    · rw [put_other _ _ _ _ hv]
      refine known_keep B _ ?_ (hs.knows v)
      intro j hj
      have : j ≠ i := by intro e; subst e; exact hv (hs.oneHolder v u j hj hheld)
      show (put s.keepout i _) j = _
      rw [put_other _ _ _ _ this]

theorem inv_drop {s : State B.W} (hs : Inv B s) (u i : Nat) (sp : Span) (hu : s.threads u = .holds i sp) :
    Inv B { s with pinned := dropWord B s.pinned i, threads := put s.threads u .idle } := by
  have hheld : (s.threads u).held = some i := by rw [hu]; rfl
  have hi := (hs.heldPinned u i hheld).1
  have now : ∀ j, pin B { s with pinned := dropWord B s.pinned i, threads := put s.threads u .idle } j =
      (pin B s j && !decide (j = i)) := fun j => pin_and B s.pinned i j hi
  have old : ∀ v j, ((put s.threads u (.idle : Phase B.W)) v).held = some j → v ≠ u ∧ (s.threads v).held = some j := by
    intro v j h
    by_cases hv : v = u
    · subst hv; rw [put_same] at h; cases h
    · rw [put_other _ _ _ _ hv] at h; exact ⟨hv, h⟩
  constructor
  · exact hs.free
  · intro v j h
    obtain ⟨hv, hj⟩ := old v j h
    have := hs.heldPinned v j hj
    have hne : j ≠ i := by intro e; subst e; exact hv (hs.oneHolder v u j hj hheld)
    rw [now]
    exact ⟨this.1, by simp [this.2, hne]⟩
  · intro v w j hv hw; exact hs.oneHolder v w j (old v j hv).2 (old w j hw).2
  · intro j hj h
    rw [now, Bool.and_eq_true] at h
    have hne : j ≠ i := by intro e; subst e; simp at h
    obtain ⟨v, hv⟩ := hs.pinnedHeld j hj h.1
    refine ⟨v, ?_⟩
    have : v ≠ u := by intro e; subst e; rw [hheld] at hv; cases hv; exact hne rfl
    show ((put s.threads u _) v).held = _
    rw [put_other _ _ _ _ this]; exact hv
  · intro v
    show known B _ ((put s.threads u _) v)
    by_cases hv : v = u
    · subst hv; rw [put_same]; trivial
    · rw [put_other _ _ _ _ hv]; exact known_keep B _ (fun _ _ => rfl) (hs.knows v)

theorem inv_mark {s : State B.W} (hs : Inv B s) (i : Nat) :
    Inv B { s with gratis := put s.gratis (wordOf B.W B.N i) (s.gratis (wordOf B.W B.N i) ||| bitOf B.W B.N i) } := by
  constructor
  · intro w hw
    show (put s.gratis _ _) w = _
    by_cases e : w = wordOf B.W B.N i
    · subst e
      rw [put_same, hs.free _ hw]
      by_cases hi : i < B.N
      · apply BitVec.eq_of_getLsbD_eq
        intro k hk
        rw [BitVec.getLsbD_or, bitOf_bit _ _ _ _ B.wide hi, allOf_bit _ _ _ _ hk]
        by_cases hki : k = i % B.W
        · have : wordOf B.W B.N i * B.W + k = i := by
            rw [wordOf_lt B i hi, hki, Nat.mul_comm]; exact Nat.div_add_mod i B.W
          rw [this]; simp [hi]
        · simp [hki]
      · simp [bitOf, hi]
    · rw [put_other _ _ _ _ e]; exact hs.free w hw
  · exact hs.heldPinned
  · exact hs.oneHolder
  · exact hs.pinnedHeld
  · intro v; exact known_keep B _ (fun _ _ => rfl) (hs.knows v)

theorem second_below (w : Nat) (h : w * B.W < B.N ∨ w = 0) : w < 2 := by
  have := B.fits
  have := B.wide
  rcases h with h | h
  · rcases Nat.lt_or_ge w 2 with h2 | h2
    · exact h2
    · have : 2 * B.W ≤ w * B.W := Nat.mul_le_mul_right _ h2
      omega
  · omega

theorem inv_step {s s' : State B.W} (hs : Inv B s) (st : Step B s s') : Inv B s' := by
  cases st with
  | ask u h => exact inv_quiet B hs u _ h rfl (Or.inr rfl)
  | loadFree u w h =>
    have hk := hs.knows u
    rw [h] at hk
    exact inv_quiet B hs u _ (by rw [h]; rfl) rfl ⟨hs.free w (second_below B w hk), hk⟩
  | loadPinned u w g h =>
    have hk := hs.knows u
    rw [h] at hk
    obtain ⟨hg, _⟩ := hk
    subst hg
    exact inv_quiet B hs u _ (by rw [h]; rfl) (answer_held B _ _ _) (known_answer B s _ w)
  | hold u i sp h => exact inv_hold B hs u i sp h
  | writeField u i sp k h => exact inv_write B hs u i sp k h
  | drop u i sp h => exact inv_drop B hs u i sp h
  | dropNone i h => rw [drop_none B s.pinned i h]; exact hs
  | mark i => exact inv_mark B hs i

theorem inv_reach {s : State B.W} (h : Reach B s) : Inv B s := by
  induction h with
  | start => exact inv_start B
  | step _ st ih => exact inv_step B ih st

/-! ## The theorems -/

/-- No two threads hold one loculus. -/
theorem one_holder {s : State B.W} (h : Reach B s) (u v i : Nat) (hu : (s.threads u).held = some i)
    (hv : (s.threads v).held = some i) : u = v := (inv_reach B h).oneHolder u v i hu hv

/-- A bit of the pinned words is on exactly where a thread holds its loculus. -/
theorem pinned_iff_held {s : State B.W} (h : Reach B s) (i : Nat) (hi : i < B.N) :
    pin B s i = true ↔ ∃ u, (s.threads u).held = some i :=
  ⟨(inv_reach B h).pinnedHeld i hi, fun ⟨u, hu⟩ => ((inv_reach B h).heldPinned u i hu).2⟩

/-- A hold takes the loculus exactly where the index names one and no thread holds it. -/
theorem hold_exact {s : State B.W} (h : Reach B s) (u i : Nat) (sp : Span) :
    ((holdStep B s u i sp).threads u).held = some i ↔ i < B.N ∧ ∀ v, (s.threads v).held ≠ some i := by
  unfold holdStep
  by_cases hi : i < B.N
  · rw [ite_eq_left hi]
    show ((put s.threads u _) u).held = some i ↔ _
    rw [put_same]
    by_cases ht : (s.pinned (wordOf B.W B.N i) &&& bitOf B.W B.N i) ≠ 0
    · rw [ite_eq_left ht]
      obtain ⟨v, hv⟩ := (pinned_iff_held B h i hi).mp ((test_is_pin B s i hi).mp ht)
      exact ⟨fun e => (by cases e), fun e => absurd hv (e.2 v)⟩
    · rw [ite_eq_right ht]
      refine ⟨fun _ => ⟨hi, ?_⟩, fun _ => rfl⟩
      intro v hv
      exact ht ((test_is_pin B s i hi).mpr ((pinned_iff_held B h i hi).mpr ⟨v, hv⟩))
  · rw [ite_eq_right hi]
    show ((put s.threads u _) u).held = some i ↔ _
    rw [put_same]
    exact ⟨fun e => (by cases e), fun e => absurd e.1 hi⟩

/-- A drop frees its loculus, and each other loculus of the two words stays as it was. -/
theorem drop_only (s : State B.W) (i j : Nat) (hi : i < B.N) :
    pin B { s with pinned := dropWord B s.pinned i } j = (pin B s j && !decide (j = i)) :=
  pin_and B s.pinned i j hi

/-- While a thread holds a loculus, the keepout is the region that the thread gave to the hold. -/
theorem keepout_kept {s : State B.W} (h : Reach B s) (u i : Nat) (sp : Span) (hu : s.threads u = .holds i sp) :
    s.keepout i = sp := by
  have := (inv_reach B h).knows u
  rw [hu] at this
  exact this

/-- A thread goes to the second lock word only where the build has one, and each loculus of the first word is held at
the load of its pinned word. -/
theorem second_word {s : State B.W} (h : Reach B s) (u w : Nat) (g : BitVec B.W) (hu : s.threads u = .loaded w g)
    (ha : answer B g (s.pinned w) w = .loads 1) :
    w = 0 ∧ B.W < B.N ∧ ∀ i, i < B.W → ∃ v, (s.threads v).held = some i := by
  have hk := (inv_reach B h).knows u
  rw [hu] at hk
  obtain ⟨hg, _⟩ := hk
  subst hg
  unfold answer at ha
  split at ha
  · cases ha
  · rename_i hr
    have hr : ready B (allOf B.W B.N w) (s.pinned w) w = 0 := Decidable.not_not.mp hr
    split at ha
    · rename_i hw
      obtain ⟨hw0, hN⟩ := hw
      subst hw0
      refine ⟨rfl, hN, ?_⟩
      intro i hi
      have hp := ready_none B (s.pinned 0) 0 hr i hi (by omega)
      rw [← pin_at B s 0 i hi] at hp
      have e : 0 * B.W + i = i := by omega
      rw [e] at hp
      exact (pinned_iff_held B h i (by omega)).mp hp
    · cases ha

/-- The loculus that `loculus_next` gives is of the build and no thread holds it at the load of its pinned word. A
thread holds each lower loculus of that word at that load. -/
theorem pick_free {s : State B.W} (h : Reach B s) (u w i : Nat) (g : BitVec B.W) (hu : s.threads u = .loaded w g)
    (ha : answer B g (s.pinned w) w = .picked i) :
    i < B.N ∧ (∀ v, (s.threads v).held ≠ some i) ∧
      ∀ j, w * B.W ≤ j → j < i → ∃ v, (s.threads v).held = some j := by
  have hk := (inv_reach B h).knows u
  rw [hu] at hk
  obtain ⟨hg, _⟩ := hk
  subst hg
  unfold answer at ha
  split at ha
  · rename_i hr
    obtain ⟨h1, h2, h3, h4⟩ := ready_lowest B (s.pinned w) w hr
    injection ha with e
    subst e
    refine ⟨h2, ?_, ?_⟩
    · intro v hv
      have := (pinned_iff_held B h _ h2).mpr ⟨v, hv⟩
      rw [pin_at B s w _ h1, h3] at this
      cases this
    · intro j hj hlt
      have hjw : j - w * B.W < B.W := by omega
      have hp := h4 (j - w * B.W) (by omega)
      rw [← pin_at B s w _ hjw] at hp
      have e : w * B.W + (j - w * B.W) = j := by omega
      rw [e] at hp
      exact (pinned_iff_held B h j (by omega)).mp hp
  · split at ha <;> cases ha

/-- Where `loculus_next` gives -1, a thread holds each loculus of the last word at its load, and `second_word` gives
the same for the first word. -/
theorem pick_none {s : State B.W} (h : Reach B s) (u w : Nat) (g : BitVec B.W) (hu : s.threads u = .loaded w g)
    (ha : answer B g (s.pinned w) w = .full) :
    (w = 1 ∨ B.N ≤ B.W) ∧ ∀ i, w * B.W ≤ i → i < B.N → ∃ v, (s.threads v).held = some i := by
  have hk := (inv_reach B h).knows u
  rw [hu] at hk
  obtain ⟨hg, hw⟩ := hk
  subst hg
  have hw2 := second_below B w hw
  unfold answer at ha
  split at ha
  · cases ha
  · rename_i hr
    have hr : ready B (allOf B.W B.N w) (s.pinned w) w = 0 := Decidable.not_not.mp hr
    split at ha
    · cases ha
    · rename_i hn
      refine ⟨by omega, ?_⟩
      intro i hlo hi
      have hfit := B.fits
      have hiw : i - w * B.W < B.W := by
        have : w = 0 ∨ w = 1 := by omega
        rcases this with e | e <;> subst e <;> omega
      have hp := ready_none B (s.pinned w) w hr (i - w * B.W) hiw (by omega)
      rw [← pin_at B s w _ hiw] at hp
      have e : w * B.W + (i - w * B.W) = i := by omega
      rw [e] at hp
      exact (pinned_iff_held B h i hi).mp hp

/-! ## Room -/

/-- `loculus_ready` with `out_index`, and `loculus_next`, where no other thread steps between the loads. -/
def pick (s : State B.W) : Phase B.W :=
  match answer B (s.gratis 0) (s.pinned 0) 0 with
  | .loads _ => answer B (s.gratis 1) (s.pinned 1) 1
  | p => p

/-- A list with no element twice, inside another list, is no longer than that list. -/
theorem nodup_le {l m : List Nat} (hn : l.Nodup) (hs : ∀ x, x ∈ l → x ∈ m) : l.length ≤ m.length := by
  induction l generalizing m with
  | nil => exact Nat.zero_le _
  | cons a l ih =>
    obtain ⟨ha, hl⟩ := List.nodup_cons.mp hn
    have ham : a ∈ m := hs a (by simp)
    have := ih (m := m.erase a) hl (by
      intro x hx
      have hxa : x ≠ a := by intro e; subst e; exact ha hx
      exact (List.mem_erase_of_ne hxa).mpr (hs x (by simp [hx])))
    rw [List.length_erase_of_mem ham] at this
    have : 0 < m.length := List.length_pos_of_mem ham
    simp only [List.length_cons]
    omega

/-- Where a loculus is free, a thread that no other thread interrupts gets a loculus that no thread holds. -/
theorem pick_some {s : State B.W} (h : Reach B s) (i : Nat) (hi : i < B.N) (hf : ∀ v, (s.threads v).held ≠ some i) :
    ∃ j, pick B s = .picked j ∧ j < B.N ∧ ∀ v, (s.threads v).held ≠ some j := by
  have hs := inv_reach B h
  have hfree : pin B s i = false := by
    cases hp : pin B s i with
    | false => rfl
    | true => obtain ⟨v, hv⟩ := (pinned_iff_held B h i hi).mp hp; exact absurd hv (hf v)
  have good : ∀ w, ready B (allOf B.W B.N w) (s.pinned w) w ≠ 0 →
      ∃ j, answer B (allOf B.W B.N w) (s.pinned w) w = .picked j ∧ j < B.N ∧ ∀ v, (s.threads v).held ≠ some j := by
    intro w hr
    obtain ⟨h1, h2, h3, _⟩ := ready_lowest B (s.pinned w) w hr
    refine ⟨_, by unfold answer; rw [ite_eq_left hr], h2, ?_⟩
    intro v hv
    have := (pinned_iff_held B h _ h2).mpr ⟨v, hv⟩
    rw [pin_at B s w _ h1, h3] at this
    cases this
  unfold pick
  rw [hs.free 0 (by decide), hs.free 1 (by decide)]
  by_cases h0 : ready B (allOf B.W B.N 0) (s.pinned 0) 0 = 0
  · -- the first word is full, so loculus i is in the second
    have hge : B.W ≤ i := by
      rcases Nat.lt_or_ge i B.W with hlt | hge
      · have := ready_none B (s.pinned 0) 0 h0 i hlt (by omega)
        rw [← pin_at B s 0 i hlt] at this
        have e : 0 * B.W + i = i := by omega
        rw [e, hfree] at this
        cases this
      · exact hge
    have hfit := B.fits
    have h1 : ready B (allOf B.W B.N 1) (s.pinned 1) 1 ≠ 0 := by
      intro h1
      have := ready_none B (s.pinned 1) 1 h1 (i - B.W) (by omega) (by omega)
      rw [← pin_at B s 1 _ (by omega)] at this
      have e : 1 * B.W + (i - B.W) = i := by omega
      rw [e, hfree] at this
      cases this
    have e : answer B (allOf B.W B.N 0) (s.pinned 0) 0 = .loads 1 := by
      unfold answer
      rw [ite_eq_right (by simp [h0]), ite_eq_left ⟨rfl, by omega⟩]
    rw [e]
    exact good 1 h1
  · obtain ⟨j, hj, hrest⟩ := good 0 h0
    rw [hj]
    exact ⟨j, rfl, hrest⟩

/-- Where the held loculi are in a list shorter than the count of the build, a thread that no other thread interrupts
gets a loculus, and its hold of that loculus succeeds. -/
theorem room {s : State B.W} (h : Reach B s) (held : List Nat)
    (hall : ∀ u i, (s.threads u).held = some i → i ∈ held) (hlen : held.length < B.N) (u : Nat) (sp : Span) :
    ∃ j, pick B s = .picked j ∧ ((holdStep B s u j sp).threads u).held = some j := by
  have hex : ∃ i, i < B.N ∧ i ∉ held := by
    apply Classical.byContradiction
    intro hno
    have hsub : ∀ x, x ∈ List.range B.N → x ∈ held := by
      intro x hx
      apply Classical.byContradiction
      intro hx'
      exact hno ⟨x, List.mem_range.mp hx, hx'⟩
    have := nodup_le List.nodup_range hsub
    rw [List.length_range] at this
    omega
  obtain ⟨i, hi, hni⟩ := hex
  obtain ⟨j, hj, hjn, hjf⟩ := pick_some B h i hi (fun v hv => hni (hall v i hv))
  exact ⟨j, hj, (hold_exact B h u j sp).mpr ⟨hjn, hjf⟩⟩

/-- A ring of 64 loculi on a 32-bit word has two lock words, and room for a hold while 63 or fewer are held. -/
theorem room_64_on_32 {s : State 32} (h : Reach (build32 64 (by decide)) s) (held : List Nat)
    (hall : ∀ u i, (s.threads u).held = some i → i ∈ held) (hlen : held.length ≤ 63) (u : Nat) (sp : Span) :
    ∃ j, pick (build32 64 (by decide)) s = .picked j ∧
      ((holdStep (build32 64 (by decide)) s u j sp).threads u).held = some j :=
  room (build32 64 (by decide)) h held hall (by show held.length < 64; omega) u sp

end MemoriaAnularis.Loculi
