import LocusCarcerum.Fragment
import LocusCarcerum.Search

/-!
# LocusCarcerum, what a sort leaves

A sort ends at a step that moves nothing. The mover holds what that step saw: the payload, the end of the tier, the
passes and the fragmentation. It sorts again where the cellblock changed since. So what the step saw must count no hole
that the step did not read. A give that is under way at the walk is then a change that the next reading finds.

The record comes from the first walk of the step (`carcer_moved`). The walk sums the payload of each cell it reads busy,
and it finds the end of the tier. A reading (`mmgr_series_cellularum_fragmentation`) takes the payload from the running
count instead. A give takes its bytes off that count first, and stores its header free after. A persistent give is in no
pass, and so it can do either of the two between any two reads of the walk.

* `record_seen`: at each instant the count holds at max what the walk summed. So the record is at max each later
  reading of the tier, until a take or a change of the end.
* `release_rises`: a give that the walk did not read free raises the reading over the record, where its cell holds a
  hundredth of the tier.
* `none_left_record`: the step that gave the record left no movable cell that a hole of the record holds.
* `late_record_hides`: a record read after the step ends can count a hole that the step did not see. The reading does
  not pass it, and a cell can still move.

The fragmentation is a percentage and not a map of the holes. Two changes lower it and let a cell move, and so the mover
asks for a change and not for a rise.

* `trim_hides`: a give at the end of the tier lowers the reading, and a second give opens a run.
* `take_hides`: a take puts a movable cell over a hole that no cell could fill, and lowers the reading.
* `unchanged_none`: where the passes and the bytes in use are what the step saw, no take, no claim and no give ran that
  the step did not see.
* `unchanged_fits_none`: and so no named cell has a free run that holds it. A sort with no change is one that moves
  nothing.
-/

namespace LocusCarcerum.Record

open LocusCarcerum.Fragment
open LocusCarcerum.Search

section

variable (H : Nat) (sz : Nat → Nat)

/-- The payload of the cells below a place that a view does not hold free. -/
def payload (free : Nat → Bool) : Nat → Nat
  | 0 => 0
  | k + 1 => payload free k + (if free k then 0 else sz k)

/-- The walk sums the payload of the cells it reads busy. -/
theorem walk_held (free : Nat → Bool) (c want n : Nat) : (walk H sz free c want n).held = payload sz free n := by
  induction n with
  | zero => rfl
  | succ k ih =>
    simp only [walk, payload]
    cases free k <;> simp [ih]

/-- The end of the tier after a walk: the start of a run open at the end, which goes back to the gap, or the end. -/
def edge (w : Walk) (n : Nat) : Nat := if w.run = 0 then pos H sz n else pos H sz w.start

theorem payload_run (free : Nat → Bool) {a n : Nat} (h : a ≤ n) (hf : ∀ j, a ≤ j → j < n → free j = true) :
    payload sz free n = payload sz free a := by
  induction n with
  | zero => have : a = 0 := by omega
            subst this; rfl
  | succ k ih =>
    by_cases hk : a = k + 1
    · subst hk; rfl
    · simp only [payload, hf k (by omega) (by omega), ite_true, Nat.add_zero]
      exact ih (by omega) fun j h1 h2 => hf j h1 (by omega)

theorem payload_pos (free : Nat → Bool) (n : Nat) : payload sz free n ≤ pos H sz n := by
  induction n with
  | zero => exact Nat.le_refl _
  | succ k ih => simp only [payload, pos]; split <;> omega

/-- The payload that a walk sums lies below the end that it finds. -/
theorem held_edge (hz : ∀ k, 0 < sz k) (free : Nat → Bool) (c want n : Nat) (hc : free c = false) :
    payload sz free n ≤ edge H sz (walk H sz free c want n) n := by
  unfold edge
  split
  · exact payload_pos H sz free n
  · next hr =>
    obtain ⟨h1, h2, _, _⟩ := (walk_inv H sz hz free c want hc n).opened hr
    rw [payload_run sz free (Nat.le_of_lt h1) h2]
    exact payload_pos H sz free _

/-- The fragmentation that a walk records. -/
def record (w : Walk) (n : Nat) : Nat := reading (edge H sz w n) (edge H sz w n - w.held)

/-! ## The gives beside the walk -/

/-- The gives and the first walk of a step: the cells taken off the count, the headers stored free, the headers that the
walk read free, and the place that the walk is at. -/
structure State where
  gone : Nat → Bool
  free : Nat → Bool
  seen : Nat → Bool
  at_ : Nat

def set (f : Nat → Bool) (k : Nat) (b : Bool) : Nat → Bool := fun j => if j = k then b else f j

/-- The steps, each one access. The walk reads the headers in order, and a give does its two stores at any time. -/
inductive Step : State → State → Prop where
  /-- A give takes its cell off the count. -/
  | uncount {s : State} (k : Nat) : Step s { s with gone := set s.gone k true }
  /-- The give stores its header free. -/
  | release {s : State} (k : Nat) (h : s.gone k = true) : Step s { s with free := set s.free k true }
  /-- The walk reads the header at its place. -/
  | read {s : State} : Step s { s with seen := set s.seen s.at_ (s.free s.at_), at_ := s.at_ + 1 }

/-- The steps from a closed cellblock with some cells free, each of them off the count, and no header read. -/
inductive Reach (free : Nat → Bool) : State → Prop where
  | start : Reach free ⟨free, free, fun _ => false, 0⟩
  | step {s s' : State} : Reach free s → Step s s' → Reach free s'

theorem set_true {f : Nat → Bool} {k j : Nat} (h : f j = true) : set f k true j = true := by
  unfold set; split
  · rfl
  · exact h

/-- Each header that the walk read free is off the count. -/
theorem seen_gone {free : Nat → Bool} {s : State} (h : Reach free s) :
    (∀ k, s.seen k = true → s.free k = true) ∧ (∀ k, s.free k = true → s.gone k = true) := by
  induction h with
  | start => exact ⟨(by intro k h; cases h), fun _ h => h⟩
  | @step s _ _ st ih =>
    obtain ⟨h1, h2⟩ := ih
    cases st with
    | uncount k => exact ⟨h1, fun j hj => set_true (h2 j hj)⟩
    | release k hk =>
      refine ⟨fun j hj => set_true (h1 j hj), ?_⟩
      intro j hj
      by_cases hjk : j = k
      · subst hjk; exact hk
      · exact h2 j (by simpa [set, hjk] using hj)
    | read =>
      refine ⟨?_, h2⟩
      intro j hj
      by_cases hjk : j = s.at_
      · simp only [set, hjk, ite_true] at hj; rw [hjk]; exact hj
      · simp only [set, hjk, ite_false] at hj; exact h1 j hj

theorem payload_less {seen gone : Nat → Bool} (h : ∀ k, seen k = true → gone k = true) (n : Nat) :
    payload sz gone n ≤ payload sz seen n := by
  induction n with
  | zero => exact Nat.le_refl _
  | succ k ih =>
    simp only [payload]
    cases hs : seen k
    · simp only [Bool.false_eq_true, ite_false]; split <;> omega
    · rw [h k hs]; simpa using ih

/-- A cell off the count that the walk did not read free takes its payload off the sum. -/
theorem payload_drop {seen gone : Nat → Bool} (h : ∀ k, seen k = true → gone k = true) {k n : Nat} (hk : k < n)
    (hg : gone k = true) (hs : seen k = false) : payload sz gone n + sz k ≤ payload sz seen n := by
  induction n with
  | zero => omega
  | succ m ih =>
    simp only [payload]
    by_cases hkm : k = m
    · subst hkm
      have := payload_less sz h k
      rw [hg, hs]; simp; omega
    · have := ih (by omega)
      cases hsm : seen m
      · simp only [Bool.false_eq_true, ite_false]; split <;> omega
      · rw [h m hsm]; simpa using this

/-! ## The record against a later reading -/

theorem reading_mono (occupied : Nat) {less more : Nat} (h : less ≤ more) :
    reading occupied less ≤ reading occupied more := by
  unfold reading
  split
  · exact Nat.div_le_div_right h
  · exact Nat.le_refl _

/-- A hundredth more of holes raises the reading. -/
theorem reading_rises (occupied less more : Nat) (h100 : 100 ≤ occupied) (h : less + hundredth occupied ≤ more) :
    reading occupied less < reading occupied more := by
  have hp := hundredth_pos occupied h100
  unfold reading
  rw [ite_eq_left h100, ite_eq_left h100]
  calc less / hundredth occupied < less / hundredth occupied + 1 := Nat.lt_succ_self _
    _ = (less + hundredth occupied) / hundredth occupied := (Nat.add_div_right less hp).symm
    _ ≤ more / hundredth occupied := Nat.div_le_div_right h

variable {free : Nat → Bool} {s : State}

/-- The record is at max each reading from then on, whichever gives ran beside the walk or after it. -/
theorem record_seen (h : Reach free s) (c want n : Nat) :
    let w := walk H sz s.seen c want n
    record H sz w n ≤ reading (edge H sz w n) (edge H sz w n - payload sz s.gone n) := by
  intro w
  have h1 := payload_less sz (fun k hk => (seen_gone h).2 k ((seen_gone h).1 k hk)) n
  have h2 : w.held = payload sz s.seen n := walk_held H sz s.seen c want n
  exact reading_mono _ (by omega)

/-- A give that the walk did not read free raises the reading over the record, where its cell holds a hundredth of the
tier. The give can be under way at the walk, with its bytes off the count and its header busy. -/
theorem release_rises (hz : ∀ k, 0 < sz k) (h : Reach free s) {c want n k : Nat} (hc : s.seen c = false) (hk : k < n)
    (hg : s.gone k = true) (hs : s.seen k = false) :
    let w := walk H sz s.seen c want n
    100 ≤ edge H sz w n → hundredth (edge H sz w n) ≤ sz k →
      record H sz w n < reading (edge H sz w n) (edge H sz w n - payload sz s.gone n) := by
  intro w h100 hsize
  have h1 := payload_drop sz (fun k hk => (seen_gone h).2 k ((seen_gone h).1 k hk)) hk hg hs
  have h2 : w.held = payload sz s.seen n := walk_held H sz s.seen c want n
  have h3 := held_edge H sz hz s.seen c want n hc
  have h4 : payload sz s.seen n ≤ edge H sz w n := h3
  exact reading_rises _ _ _ h100 (by omega)

/-- The step that gave the record left no movable cell that a hole of the record holds. The first view of the step is
the walk that the record comes from. -/
theorem none_left_record (hz : ∀ k, 0 < sz k) {n refused : Nat} {named : List Nat} {view : Nat → Nat → Bool}
    (hv : view 0 = s.seen) (hbusy : ∀ j, ∀ k ∈ named, view j k = false) (hin : ∀ k ∈ named, k < n)
    (hg : Grows view) (hsize : ∀ k ∈ named, sz k < refused) (t : Tries H sz n named view 0 n refused none) :
    ∀ m ∈ named, ¬ Fits H sz s.seen m (sz m) := by
  intro m hm
  rw [← hv]
  exact none_left hz hbusy hin hg hsize t m hm

/-! ## The changes after the step -/

/-- The cellblock from the last walk on: the cells off the count, the takes, the claims of an entry, the passes, and the
bytes of the later takes still in use. A claim is in no pass, and so it counts one once its entry names the cell. -/
structure Since where
  gone : Nat → Bool
  takes : Nat
  claims : Nat
  passes : Nat
  added : Nat

/-- The steps after the walk. -/
inductive Change : Since → Since → Prop where
  /-- A give takes its cell off the count, a persistent one with no pass. -/
  | give {s : Since} (k : Nat) : Change s { s with gone := set s.gone k true }
  /-- A pass with no take: a read, a write, or the pass of a movable give. -/
  | pass {s : Since} : Change s { s with passes := s.passes + 1 }
  /-- A take, which is a pass. -/
  | take {s : Since} (bytes : Nat) :
      Change s { s with takes := s.takes + 1, passes := s.passes + 1, added := s.added + bytes }
  /-- A give of a cell that a later take took. -/
  | back {s : Since} (bytes : Nat) (h : 0 < s.takes) : Change s { s with added := s.added - bytes }
  /-- A claim, for a cell taken before the walk or after it. -/
  | claim {s : Since} : Change s { s with claims := s.claims + 1, passes := s.passes + 1 }

/-- The states that the changes reach from the step. -/
inductive After (gone : Nat → Bool) (passes : Nat) : Since → Prop where
  | start : After gone passes ⟨gone, 0, 0, passes, 0⟩
  | step {s s' : Since} : After gone passes s → Change s s' → After gone passes s'

theorem after_inv {gone : Nat → Bool} {passes : Nat} {s : Since} (h : After gone passes s) :
    passes + s.takes + s.claims ≤ s.passes ∧ (s.takes = 0 → s.added = 0) ∧
      ∀ k, gone k = true → s.gone k = true := by
  induction h with
  | start => exact ⟨Nat.le_refl _, fun _ => rfl, fun _ h => h⟩
  | step _ st ih =>
    obtain ⟨h1, h2, h3⟩ := ih
    cases st with
    | give k => exact ⟨h1, h2, fun j hj => set_true (h3 j hj)⟩
    | pass => exact ⟨by dsimp only; omega, h2, h3⟩
    | take bytes => exact ⟨by dsimp only; omega, by dsimp only; omega, h3⟩
    | back bytes h => exact ⟨h1, by dsimp only; omega, h3⟩
    | claim => exact ⟨by dsimp only; omega, h2, h3⟩

/-- Where the passes and the bytes in use are what the step saw, no take and no claim ran, and the step read each given
cell free. The passes here never wrap. The C counts them in a word, and a whole word of passes between two readings is
the one count that it cannot tell from none. -/
theorem unchanged_none (hz : ∀ k, 0 < sz k) {seen gone : Nat → Bool} (hs : ∀ k, seen k = true → gone k = true)
    {passes n : Nat} {s : Since} (h : After gone passes s) (hp : s.passes = passes)
    (hb : payload sz s.gone n + s.added = payload sz seen n) :
    s.takes = 0 ∧ s.claims = 0 ∧ ∀ k, k < n → s.gone k = true → seen k = true := by
  obtain ⟨h1, h2, h3⟩ := after_inv h
  have ht : s.takes = 0 := by omega
  refine ⟨ht, by omega, ?_⟩
  intro k hk hg
  cases hsk : seen k with
  | true => rfl
  | false =>
    have h4 := payload_drop sz (fun j hj => h3 j (hs j hj)) hk hg hsk
    have h5 := h2 ht
    have h6 := hz k
    omega

/-- And so no named cell has a free run that holds it, where the step moved nothing. -/
theorem unchanged_fits_none (hz : ∀ k, 0 < sz k) {n refused passes : Nat} {named : List Nat}
    {view : Nat → Nat → Bool} {gone : Nat → Bool} (hs : ∀ k, view 0 k = true → gone k = true)
    (hbusy : ∀ j, ∀ k ∈ named, view j k = false) (hin : ∀ k ∈ named, k < n) (hg : Grows view)
    (hsize : ∀ k ∈ named, sz k < refused) (t : Tries H sz n named view 0 n refused none) {s : Since}
    (h : After gone passes s) (hp : s.passes = passes)
    (hb : payload sz s.gone n + s.added = payload sz (view 0) n) :
    ∀ m ∈ named, ¬ Fits H sz s.gone m (sz m) := by
  intro m hm hfit
  obtain ⟨_, _, h3⟩ := unchanged_none sz hz hs h hp hb
  obtain ⟨a, b, h4, h5, h6, h7⟩ := hfit
  have hmn := hin m hm
  exact none_left hz hbusy hin hg hsize t m hm
    ⟨a, b, h4, h5, fun j h8 h9 => h3 j (by omega) (h6 j h8 h9), h7⟩

end

/-! ## Why a rise is not enough -/

/-- Five cells of one size, packed. -/
def packed : Nat → Nat := fun _ => 1024

/-- No cell free, and then the two lowest. -/
def busyAll : Nat → Bool := fun _ => false
def lowTwo : Nat → Bool := fun k => decide (k < 2)

/-- The step sees five packed cells, and the two lowest go after it. A record read then is the reading itself, so no
later reading passes it, and the cell above the holes can still move. The record of the walk is under the reading. -/
theorem late_record_hides :
    let w := walk 16 packed busyAll 4 1024 5
    let now := reading (pos 16 packed 5) (pos 16 packed 5 - payload packed lowTwo 5)
    let late := now
    now = 40 ∧ ¬ late < now ∧ record 16 packed w 5 < now ∧ Fits 16 packed lowTwo 2 (packed 2) := by
  refine ⟨by decide, by decide, by decide, 0, 2, by decide, by decide, ?_, by decide⟩
  intro j _ h; simp [lowTwo, h]

/-- The cells of `trim_hides`: a pinned cell, a hole, the movable cell, a hole, and a pinned cell at the end. -/
def pinned : Nat → Nat
  | 0 => 200
  | 1 => 150
  | 2 => 300
  | 3 => 900
  | _ => 100

def twoHoles : Nat → Bool := fun k => decide (k = 1 ∨ k = 3)

/-- The two pinned cells go after the step. The end of the tier falls to the movable cell, and the reading falls with
it. The run below the cell is now long enough for it, and the bytes in use are not what the walk summed. -/
theorem trim_hides :
    let w := walk 16 pinned twoHoles 2 300 5
    let now := reading (pos 16 pinned 3) (pos 16 pinned 3 - 300)
    w.found = none ∧ 25 ≤ now ∧ now < record 16 pinned w 5 ∧ 300 ≠ w.held ∧
      Fits 16 pinned (fun k => decide (k ≠ 2)) 2 300 := by
  refine ⟨by decide, by decide, by decide, by decide, 0, 2, by decide, by decide, ?_, by decide⟩
  intro j _ h
  have : j ≠ 2 := by omega
  simp [this]

/-- The cells of `take_hides`: a pinned cell, a hole, a pinned cell, and the cell of a later take. -/
def later : Nat → Nat
  | 0 => 16
  | 1 => 600
  | 2 => 400
  | _ => 300

def oneHole : Nat → Bool := fun k => decide (k = 1)

/-- A take at the end after the step puts a movable cell over the hole, and lowers the reading. -/
theorem take_hides :
    let w := walk 16 later oneHole 0 16 3
    let now := reading (pos 16 later 4) (pos 16 later 4 - payload later oneHole 4)
    25 ≤ now ∧ now < record 16 later w 3 ∧ Fits 16 later oneHole 3 (later 3) := by
  refine ⟨by decide, by decide, 1, 2, by decide, by decide, ?_, by decide⟩
  intro j h1 h2
  have : j = 1 := by omega
  simp [oneHole, this]

end LocusCarcerum.Record
