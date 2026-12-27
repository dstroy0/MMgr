import LocusCarcerum.Record

/-!
# LocusCarcerum, the mover's readings

The mover (`mmgr_movable_run`) sleeps, reads the cellblock (`carcer_mover_read`), and sorts where the reading calls for
it (`carcer_sort_run`). A reading under the threshold is settled. Over it, a sort needs a change since the last step
that moved nothing. Two rules start it.

* Under the knee a sort is a best attempt. It waits out the hold-off, and it waits for a count of steady readings in a
  row. Steady means no pass since the last reading and few lanes open. A sort that moved nothing, or that met a pass and
  backed off, doubles the hold-off. A sort that moved cells until none was left ends it.
* At the knee and over it a sort has a hard start, at the reading itself. It needs a change of the bytes in use or of
  the end, since a pass alone can be a read of a cell.

The theorems.

* `sort_needs`: a sort runs only over the threshold and after a change.
* `hard_start`: a change of the tier at the knee starts a sort at that reading, steady or not, in a hold-off or not.
* `reads_alone`: passes that change no byte in use and no end start no sort while they run, at the knee too.
* `hold_spaces`: under the knee no sort runs until the hold-off has passed, unless the reading rises over the record.
* `sorts_from`, `sorts_by`: after a change, steady readings hold a sort once the hold-off has passed and the count is
  reached.
* `fits_sorts`: a named cell that a free run holds is sorted for within that time. `Record.unchanged_fits_none` gives
  the change, and so no order of takes and gives hides the cell.
* `wait_bounds`, `hold_bounds`: each wait lies from the reading's time to the idle bound, and each hold-off is at max
  the bound of the backoff.
* `hold_doubles`, `hold_clears`: what a sort does to the hold-off.
* `rise_wakes`: the first reading over the threshold after a settled one takes the wait back to the reading's time.
-/

namespace LocusCarcerum.Mover

/-- The settings of the build. -/
structure Build where
  settle : Nat
  knee : Nat
  readings : Nat
  readMs : Nat
  idleMs : Nat
  backMs : Nat

/-- What the mover holds between two readings. `tried` says that the last step moved nothing. -/
structure Hold where
  wait : Nat
  hold : Nat
  due : Nat
  left : Nat
  quiet : Nat
  tried : Bool
  rested : Bool
  deriving DecidableEq, Repr

/-- How a sort ends: with no cell left to move, whether it moved one, and its record; or at a pass. -/
inductive Outcome where
  | finished (moved : Bool) (record : Nat)
  | backed

/-- One reading: the percent, whether the cellblock is steady, whether the bytes in use or the end differ from what the
last step saw, whether the passes do, and how a sort started there ends. -/
structure Read where
  percent : Nat
  steady : Bool
  relaid : Bool
  passed : Bool
  ends : Outcome

/-- A wait doubled up to a bound. -/
def doubled (wait most : Nat) : Nat := if wait < most / 2 then wait * 2 else most

section

variable (b : Build)

/-- The wait in a hold-off: what is left of it, from the reading's time to the idle bound. -/
def holdWait (due : Nat) : Nat := max (min due b.idleMs) b.readMs

/-- A change of the tier since the last step that moved nothing. A sort that backed off leaves cells it did not try. -/
def laid (h : Hold) (r : Read) : Bool := !h.tried || r.relaid

/-- A change over the threshold. -/
def changed (h : Hold) (r : Read) : Bool := decide (b.settle ≤ r.percent) && (laid h r || r.passed)

/-- What is left of the hold-off at a reading. -/
def dueAt (h : Hold) (r : Read) : Nat :=
  if r.percent < b.settle ∨ h.left < r.percent ∨ h.due ≤ h.wait then 0 else h.due - h.wait

/-- The steady readings in a row, counted up to those that a sort needs. -/
def quietAt (h : Hold) (r : Read) : Nat :=
  if (changed b h r && r.steady) = true then (if h.quiet < b.readings then h.quiet + 1 else h.quiet) else 0

/-- A hard start. -/
def hard (h : Hold) (r : Read) : Bool :=
  decide (b.settle ≤ r.percent) && laid h r && decide (b.knee ≤ r.percent)

/-- Whether the reading starts a sort. -/
def sorts (h : Hold) (r : Read) : Bool :=
  hard b h r || (changed b h r && decide (dueAt b h r = 0) && decide (b.readings ≤ quietAt b h r))

/-- The wait that a reading sets, ahead of a sort. -/
def waited (h : Hold) (r : Read) : Nat :=
  if r.percent < b.settle then (if r.steady then doubled h.wait b.idleMs else b.readMs)
  else if (h.rested || (changed b h r && decide (dueAt b h r = 0))) = true then b.readMs
  else if dueAt b h r ≠ 0 then holdWait b (dueAt b h r) else doubled h.wait b.idleMs

/-- What a reading leaves, ahead of a sort. A settled reading clears the hold-off and the record. -/
def before (h : Hold) (r : Read) : Hold :=
  ⟨waited b h r, if r.percent < b.settle then 0 else h.hold, dueAt b h r,
    if r.percent < b.settle then 0 else h.left, quietAt b h r, h.tried && !decide (r.percent < b.settle),
    decide (r.percent < b.settle)⟩

/-- The hold-off after a sort that moved nothing or backed off. -/
def longer (hold : Nat) : Nat := doubled (if hold = 0 then b.readMs else hold) b.backMs

/-- What a sort leaves. No reading rises over 100, and so a sort that backed off leaves no rise to end its hold-off. -/
def after (h : Hold) (isHard : Bool) : Outcome → Hold
  | .finished true record => ⟨holdWait b 0, 0, 0, record, 0, true, h.rested⟩
  | .finished false record => ⟨holdWait b (longer b h.hold), longer b h.hold, longer b h.hold, record, 0, true, h.rested⟩
  | .backed =>
    ⟨if isHard then b.readMs else holdWait b (longer b h.hold), longer b h.hold, longer b h.hold, 100, 0, false, h.rested⟩

/-- What the mover holds after a reading, and after the sort where one ran. -/
def next (h : Hold) (r : Read) : Hold :=
  if sorts b h r = true then after b (before b h r) (hard b h r) r.ends else before b h r

/-- Whether a run of readings holds a sort. -/
def Holds : Hold → List Read → Prop
  | _, [] => False
  | h, r :: rest => sorts b h r = true ∨ Holds (next b h r) rest

/-- The time that the mover sleeps ahead of the readings of a run. -/
def slept : Hold → List Read → Nat
  | _, [] => 0
  | h, r :: rest => h.wait + slept (next b h r) rest

variable {b}

theorem next_none {h : Hold} {r : Read} (hs : ¬ sorts b h r = true) : next b h r = before b h r := by
  unfold next; rw [ite_eq_right hs]

/-- A sort runs only over the threshold and after a change. -/
theorem sort_needs {h : Hold} {r : Read} (hs : sorts b h r = true) :
    b.settle ≤ r.percent ∧ (h.tried = false ∨ r.relaid = true ∨ r.passed = true) := by
  simp only [sorts, hard, changed, laid, Bool.or_eq_true, Bool.and_eq_true, decide_eq_true_eq, Bool.not_eq_true'] at hs
  rcases hs with ⟨⟨h1, h2 | h2⟩, _⟩ | ⟨⟨⟨h1, (h2 | h2) | h2⟩, _⟩, _⟩ <;> simp [h1, h2]

/-- A change of the tier at the knee starts a sort at that reading, whatever the hold-off and the passes are. -/
theorem hard_start (hk : b.settle ≤ b.knee) {h : Hold} {r : Read} (hp : b.knee ≤ r.percent)
    (hl : h.tried = false ∨ r.relaid = true) : sorts b h r = true := by
  have h1 : b.settle ≤ r.percent := Nat.le_trans hk hp
  rcases hl with hl | hl <;> simp [sorts, hard, laid, hl, hp, h1]

/-- Passes that change no byte in use and no end start no sort while they run. -/
theorem reads_alone (hq : 0 < b.readings) {h : Hold} {r : Read} (ht : h.tried = true) (hl : r.relaid = false)
    (hs : r.steady = false) : ¬ sorts b h r = true := by
  have : ¬ b.readings ≤ 0 := by omega
  simp [sorts, hard, laid, quietAt, ht, hl, hs, this]

theorem due_next {h : Hold} {r : Read} (hs : ¬ sorts b h r = true) : (next b h r).due = dueAt b h r := by
  rw [next_none hs]; rfl

/-- Under the knee no sort runs until the hold-off has passed, while no reading rises over the record. -/
theorem hold_spaces (rs : List Read) (h : Hold)
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ r.percent < b.knee ∧ r.percent ≤ h.left) (hd : slept b h rs < h.due) :
    ¬ Holds b h rs := by
  induction rs generalizing h with
  | nil => exact fun h => h
  | cons r rest ih =>
    obtain ⟨h1, h2, h3⟩ := hall r List.mem_cons_self
    simp only [slept] at hd
    have hdue : dueAt b h r = h.due - h.wait := by
      unfold dueAt; rw [ite_eq_right (by omega)]
    have hno : ¬ sorts b h r = true := by
      have h4 : ¬ b.knee ≤ r.percent := by omega
      have h5 : ¬ h.due - h.wait = 0 := by omega
      simp only [sorts, hard, h4, hdue, h5, decide_false, Bool.and_false, Bool.false_and, Bool.or_false]
      exact Bool.false_ne_true
    rintro (hs | hs)
    · exact hno hs
    · have hleft : (next b h r).left = h.left := by
        rw [next_none hno]; unfold before; dsimp only; rw [ite_eq_right (by omega)]
      refine ih _ ?_ ?_ hs
      · intro q hq; rw [hleft]; exact hall q (List.mem_cons_of_mem _ hq)
      · rw [due_next hno, hdue]; omega

/-- After a change, steady readings hold a sort once the hold-off has passed and the count is reached. -/
theorem sorts_from (rs : List Read) (h : Hold) (hne : rs ≠ [])
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ r.steady = true ∧
      (h.tried = false ∨ r.relaid = true ∨ r.passed = true))
    (hq : b.readings ≤ h.quiet + rs.length) (hd : h.due ≤ slept b h rs) : Holds b h rs := by
  induction rs generalizing h with
  | nil => exact absurd rfl hne
  | cons r rest ih =>
    obtain ⟨h1, h2, h3⟩ := hall r List.mem_cons_self
    simp only [List.length_cons] at hq
    simp only [slept] at hd
    have hc : changed b h r = true := by
      rcases h3 with h3 | h3 | h3 <;> simp [changed, laid, h1, h3]
    have hquiet : quietAt b h r = if h.quiet < b.readings then h.quiet + 1 else h.quiet := by
      unfold quietAt; rw [ite_eq_left (by rw [hc, h2]; rfl)]
    by_cases hs : sorts b h r = true
    · exact Or.inl hs
    · have hdue : dueAt b h r ≤ h.due - h.wait := by unfold dueAt; split <;> omega
      have hrest : rest ≠ [] := by
        intro he
        subst he
        simp only [List.length_nil, slept, Nat.add_zero] at hq hd
        have h4 : dueAt b h r = 0 := by omega
        have h5 : b.readings ≤ quietAt b h r := by rw [hquiet]; split <;> omega
        exact hs (by simp [sorts, hc, h4, h5])
      refine Or.inr (ih _ hrest ?_ ?_ ?_)
      · intro q hq'
        obtain ⟨h4, h5, h6⟩ := hall q (List.mem_cons_of_mem _ hq')
        refine ⟨h4, h5, h6.imp_left ?_⟩
        intro ht; rw [next_none hs]; simp [before, ht]
      · have h4 : (next b h r).quiet = quietAt b h r := by rw [next_none hs]; rfl
        have h5 : 0 < rest.length := List.length_pos_iff.2 hrest
        rw [h4, hquiet]; split <;> omega
      · rw [due_next hs]; omega

/-! ## The bounds of the waits -/

/-- The bounds that hold between readings. -/
def Bounded (b : Build) (h : Hold) : Prop :=
  b.readMs ≤ h.wait ∧ h.wait ≤ b.idleMs ∧ h.hold ≤ b.backMs ∧ h.due ≤ h.hold

theorem doubled_bounds {wait most least : Nat} (h1 : least ≤ wait) (h2 : least ≤ most) :
    least ≤ doubled wait most ∧ doubled wait most ≤ most := by
  unfold doubled; split <;> omega

theorem doubled_most (wait most : Nat) : doubled wait most ≤ most := by
  unfold doubled; split <;> omega

theorem holdWait_bounds(h1 : b.readMs ≤ b.idleMs) (due : Nat) :
    b.readMs ≤ holdWait b due ∧ holdWait b due ≤ b.idleMs := by
  unfold holdWait; omega

theorem before_bounded (h1 : b.readMs ≤ b.idleMs) {h : Hold} (r : Read) (hb : Bounded b h) :
    Bounded b (before b h r) := by
  obtain ⟨w1, w2, w3, w4⟩ := hb
  have hw : b.readMs ≤ waited b h r ∧ waited b h r ≤ b.idleMs := by
    unfold waited
    split
    · split
      · exact doubled_bounds w1 h1
      · omega
    · split
      · omega
      · split
        · exact holdWait_bounds h1 _
        · exact doubled_bounds w1 h1
  refine ⟨hw.1, hw.2, ?_, ?_⟩
  · unfold before; dsimp only; split <;> omega
  · unfold before dueAt; dsimp only; split <;> split <;> omega

theorem next_bounded (h1 : b.readMs ≤ b.idleMs) {h : Hold} (r : Read) (hb : Bounded b h) : Bounded b (next b h r) := by
  have hl : ∀ hold, longer b hold ≤ b.backMs := fun _ => doubled_most _ _
  unfold next
  split
  · unfold after
    split
    · exact ⟨(holdWait_bounds h1 _).1, (holdWait_bounds h1 _).2, Nat.zero_le _, Nat.le_refl _⟩
    · exact ⟨(holdWait_bounds h1 _).1, (holdWait_bounds h1 _).2, hl _, Nat.le_refl _⟩
    · refine ⟨?_, ?_, hl _, Nat.le_refl _⟩
      · dsimp only; split
        · exact Nat.le_refl _
        · exact (holdWait_bounds h1 _).1
      · dsimp only; split
        · exact h1
        · exact (holdWait_bounds h1 _).2
  · exact before_bounded h1 r hb

/-- Each wait lies from the reading's time to the idle bound. -/
theorem wait_bounds (h1 : b.readMs ≤ b.idleMs) {h : Hold} (r : Read) (hb : Bounded b h) :
    b.readMs ≤ (next b h r).wait ∧ (next b h r).wait ≤ b.idleMs :=
  ⟨(next_bounded h1 r hb).1, (next_bounded h1 r hb).2.1⟩

/-- Each hold-off is at max the bound of the backoff. -/
theorem hold_bounds (h1 : b.readMs ≤ b.idleMs) {h : Hold} (r : Read) (hb : Bounded b h) :
    (next b h r).due ≤ b.backMs :=
  Nat.le_trans (next_bounded h1 r hb).2.2.2 (next_bounded h1 r hb).2.2.1

theorem slept_least (h1 : b.readMs ≤ b.idleMs) (rs : List Read) (h : Hold) (hb : Bounded b h) :
    rs.length * b.readMs ≤ slept b h rs := by
  induction rs generalizing h with
  | nil => simp [slept]
  | cons r rest ih =>
    have h2 := ih _ (next_bounded h1 r hb)
    have h3 := hb.1
    simp only [List.length_cons, slept, Nat.succ_mul]; omega

/-- After a change, a count of steady readings holds a sort. The count is what a sort needs, and enough of them to
sleep out the longest hold-off. -/
theorem sorts_by (h1 : b.readMs ≤ b.idleMs) (rs : List Read) (h : Hold) (hb : Bounded b h) (hne : rs ≠ [])
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ r.steady = true ∧
      (h.tried = false ∨ r.relaid = true ∨ r.passed = true))
    (hq : b.readings ≤ rs.length) (hd : b.backMs ≤ rs.length * b.readMs) : Holds b h rs := by
  have h2 := slept_least h1 rs h hb
  have h3 := hb.2.2
  exact sorts_from rs h hne hall (by omega) (by omega)

/-! ## What a sort leaves -/

/-- A sort that moved nothing, or that backed off, starts a hold-off twice as long as the last, up to the bound. -/
theorem hold_doubles {h : Hold} {r : Read} (hs : sorts b h r = true)
    (he : r.ends = .backed ∨ ∃ record, r.ends = .finished false record) :
    (next b h r).due = longer b h.hold ∧ (next b h r).hold = longer b h.hold := by
  have h1 : ¬ r.percent < b.settle := by have := (sort_needs hs).1; omega
  unfold next
  rw [ite_eq_left hs]
  rcases he with he | ⟨record, he⟩ <;> rw [he] <;> simp [after, before, h1]

/-- A sort that moved cells until none was left ends the hold-off. -/
theorem hold_clears {h : Hold} {r : Read} (hs : sorts b h r = true) {record : Nat}
    (he : r.ends = .finished true record) : (next b h r).due = 0 ∧ (next b h r).hold = 0 := by
  unfold next
  rw [ite_eq_left hs, he]
  exact ⟨rfl, rfl⟩

/-- A reading that rises over the record ends the hold-off. -/
theorem rise_ends_hold {h : Hold} {r : Read} (hr : h.left < r.percent) : dueAt b h r = 0 := by
  unfold dueAt; rw [ite_eq_left (Or.inr (Or.inl hr))]

/-- The first reading over the threshold after a settled one takes the wait back to the reading's time. -/
theorem rise_wakes {h : Hold} {r : Read} (hh : h.rested = true) (hr : b.settle ≤ r.percent)
    (hs : ¬ sorts b h r = true) : (next b h r).wait = b.readMs := by
  have h1 : ¬ r.percent < b.settle := by omega
  rw [next_none hs]
  simp [before, waited, h1, hh]

/-! ## No change hides a cell -/

/-- A named cell that a free run holds is sorted for. The last step of the sort before saw `view 0` and moved nothing.
The state `s` holds each take, claim, pass and give since. Each reading compares the bytes in use and the passes with
what the step saw, as the C does. -/
theorem fits_sorts (h1 : b.readMs ≤ b.idleMs) (H : Nat) (sz : Nat → Nat) (hz : ∀ k, 0 < sz k) {n refused passes : Nat}
    {named : List Nat} {view : Nat → Nat → Bool} {gone : Nat → Bool} (hs : ∀ k, view 0 k = true → gone k = true)
    (hbusy : ∀ j, ∀ k ∈ named, view j k = false) (hin : ∀ k ∈ named, k < n) (hg : Search.Grows view)
    (hsize : ∀ k ∈ named, sz k < refused) (t : Search.Tries H sz n named view 0 n refused none) {s : Record.Since}
    (ha : Record.After gone passes s) {m : Nat} (hm : m ∈ named) (hfit : Search.Fits H sz s.gone m (sz m))
    (rs : List Read) (h : Hold) (hb : Bounded b h) (hne : rs ≠ [])
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ r.steady = true ∧
      (Record.payload sz s.gone n + s.added ≠ Record.payload sz (view 0) n → r.relaid = true) ∧
      (s.passes ≠ passes → r.passed = true))
    (hq : b.readings ≤ rs.length) (hd : b.backMs ≤ rs.length * b.readMs) : Holds b h rs := by
  refine sorts_by h1 rs h hb hne ?_ hq hd
  intro r hr
  obtain ⟨h2, h3, h4, h5⟩ := hall r hr
  refine ⟨h2, h3, Or.inr ?_⟩
  by_cases hp : s.passes = passes
  · by_cases hu : Record.payload sz s.gone n + s.added = Record.payload sz (view 0) n
    · exact absurd hfit (Record.unchanged_fits_none H sz hz hs hbusy hin hg hsize t ha hp hu m hm)
    · exact Or.inl (h4 hu)
  · exact Or.inr (h5 hp)

/-! ## A witness -/

/-- The settings of the build with no option set. -/
def standard : Build := ⟨25, 50, 3, 100, 1000, 25600⟩

/-- The case of `Record.trim_hides` meets each hypothesis of `fits_sorts`. A sort that moved nothing leaves a hold-off
of 200 ms. The two gives lower the reading, and three steady readings hold the sort that takes the cell down. -/
theorem trim_sorts :
    let sz := Record.pinned
    let view : Nat → Nat → Bool := fun _ => Record.twoHoles
    let gone : Nat → Bool := Record.set (Record.set Record.twoHoles 0 true) 4 true
    let r : Read := ⟨56, true, true, false, .backed⟩
    Search.Tries 16 sz 5 [2] view 0 5 1000 none ∧ Record.After Record.twoHoles 7 ⟨gone, 0, 0, 7, 0⟩ ∧
      Search.Fits 16 sz gone 2 (sz 2) ∧ Record.payload sz gone 5 ≠ Record.payload sz (view 0) 5 ∧
      Holds { standard with knee := 101 } ⟨200, 200, 200, 62, 0, true, false⟩ [r, r, r] := by
  refine ⟨?_, ?_, ⟨0, 2, by decide, by decide, ?_, by decide⟩, by decide, ?_⟩
  · exact .refuses (k := 2) (by decide) (by decide) (.over (by decide))
  · exact .step (.step .start (.give 0)) (.give 4)
  · intro j _ h
    have : j = 0 ∨ j = 1 := by omega
    rcases this with h | h <;> subst h <;> decide
  · refine sorts_from _ _ (by simp) ?_ (by decide) (by decide)
    intro q hq
    simp only [List.mem_cons, List.not_mem_nil, or_false, or_self] at hq
    subst hq
    exact ⟨by decide, rfl, Or.inr (Or.inl rfl)⟩

end

end LocusCarcerum.Mover
