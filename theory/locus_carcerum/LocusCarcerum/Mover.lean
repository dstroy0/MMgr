import LocusCarcerum.Record

/-!
# LocusCarcerum, the mover's readings

The mover (`mmgr_movable_run`) sleeps, reads the cellblock (`carcer_mover_read`), and sorts where the reading calls for
it (`carcer_sort_run`). A reading takes the fragmentation as a percent, and it reads whether the cellblock is steady.
Steady means no pass since the last reading and few lanes open. The mover holds four values from one reading to the
next: the wait, the record of the last sort, the count of quiet readings, and whether the last reading was settled.

* A reading under the threshold is settled. It clears the record. A steady one doubles the wait up to the idle bound.
* A reading at or over the threshold and over the record has risen. A steady one counts, and any other ends the count.
  The mover sorts at the count of `readings`.
* A sort that ends with nothing left to move gives its record. A sort that meets a pass backs off and doubles the wait.

The theorems.

* `sort_needs`: a sort runs only at a reading that is over the threshold, over the record, and steady.
* `no_early`: from a count of 0, no sort runs in fewer readings than the count needs.
* `sorts_in`: the readings of the count in a row, each risen and steady, hold a sort.
* `rests`: a reading at or under the record starts no sort.
* `wait_bounds`: each wait lies from the reading's time to the bound of the backoff.
* `rise_wakes`: the first reading over the threshold after a settled one takes the wait back to the reading's time.
* `release_sorts`: a give that a sort did not see starts a sort within that count of quiet readings. The cell holds a
  hundredth of the tier or more, and the readings stay over the threshold.
-/

namespace LocusCarcerum.Mover

/-- The settings of the build. -/
structure Build where
  settle : Nat
  readings : Nat
  readMs : Nat
  idleMs : Nat
  backMs : Nat

/-- What the mover holds between two readings. -/
structure Hold where
  wait : Nat
  left : Nat
  quiet : Nat
  rested : Bool
  deriving DecidableEq, Repr

/-- How a sort ends: with its record, or at a pass. -/
inductive Outcome where
  | finished (record : Nat)
  | backed

/-- One reading: the percent, whether the cellblock is steady, and how a sort started there ends. -/
structure Read where
  percent : Nat
  steady : Bool
  ends : Outcome

/-- A wait doubled up to a bound. -/
def doubled (wait most : Nat) : Nat := if wait * 2 < most then wait * 2 else most

section

variable (b : Build)

/-- A reading at or over the threshold, and over the record. -/
def Risen (h : Hold) (r : Read) : Prop := b.settle ≤ r.percent ∧ h.left < r.percent

instance (h : Hold) (r : Read) : Decidable (Risen b h r) := inferInstanceAs (Decidable (_ ∧ _))

/-- The quiet readings in a row with this one. -/
def count (h : Hold) (r : Read) : Nat := if Risen b h r ∧ r.steady = true then h.quiet + 1 else 0

/-- Whether the reading starts a sort. -/
def Sorts (h : Hold) (r : Read) : Prop := Risen b h r ∧ b.readings ≤ count b h r

instance (h : Hold) (r : Read) : Decidable (Sorts b h r) := inferInstanceAs (Decidable (_ ∧ _))

/-- The wait that a reading sets, ahead of a sort. -/
def waited (h : Hold) (r : Read) : Nat :=
  if r.percent < b.settle then (if r.steady then doubled h.wait b.idleMs else b.readMs)
  else if h.rested then b.readMs else h.wait

/-- The record after a reading, ahead of a sort: a settled reading clears it. -/
def kept (h : Hold) (r : Read) : Nat := if r.percent < b.settle then 0 else h.left

/-- What the mover holds after a reading, and after the sort where one ran. -/
def next (h : Hold) (r : Read) : Hold :=
  if Sorts b h r then
    match r.ends with
    | .finished record => ⟨b.readMs, record, 0, decide (r.percent < b.settle)⟩
    | .backed => ⟨doubled (waited b h r) b.backMs, kept b h r, 0, decide (r.percent < b.settle)⟩
  else ⟨waited b h r, kept b h r, count b h r, decide (r.percent < b.settle)⟩

/-- Whether a run of readings holds a sort. -/
def Holds : Hold → List Read → Prop
  | _, [] => False
  | h, r :: rest => Sorts b h r ∨ Holds (next b h r) rest

variable {b}

/-- A sort runs only at a reading over the threshold, over the record and steady. -/
theorem sort_needs (hq : 0 < b.readings) {h : Hold} {r : Read} (hs : Sorts b h r) :
    b.settle ≤ r.percent ∧ h.left < r.percent ∧ r.steady = true := by
  refine ⟨hs.1.1, hs.1.2, ?_⟩
  have h2 := hs.2
  unfold count at h2
  split at h2
  · next hc => exact hc.2
  · omega

/-- A reading at or under the record starts no sort. -/
theorem rests {h : Hold} {r : Read} (hr : r.percent ≤ h.left) : ¬ Sorts b h r := by
  intro hs; have := hs.1.2; omega

theorem quiet_next (h : Hold) (r : Read) : (next b h r).quiet ≤ h.quiet + 1 := by
  unfold next
  split
  · split <;> exact Nat.zero_le _
  · show count b h r ≤ _
    unfold count; split <;> omega

/-- No sort runs in fewer readings than the count still needs. -/
theorem no_early_from (rs : List Read) (h : Hold) (hl : h.quiet + rs.length < b.readings) : ¬ Holds b h rs := by
  induction rs generalizing h with
  | nil => exact fun h => h
  | cons r rest ih =>
    simp only [List.length_cons] at hl
    rintro (hs | hs)
    · have h2 := hs.2
      have : count b h r ≤ h.quiet + 1 := by unfold count; split <;> omega
      omega
    · have := quiet_next (b := b) h r
      exact ih _ (by omega) hs

/-- From a count of 0, no sort runs in fewer readings than the count needs. -/
theorem no_early (rs : List Read) (h : Hold) (h0 : h.quiet = 0) (hl : rs.length < b.readings) : ¬ Holds b h rs :=
  no_early_from rs h (by omega)

theorem sorts_from (rs : List Read) (h : Hold) (hne : rs ≠ [])
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ h.left < r.percent ∧ r.steady = true)
    (hl : b.readings ≤ h.quiet + rs.length) : Holds b h rs := by
  induction rs generalizing h with
  | nil => exact absurd rfl hne
  | cons r rest ih =>
    obtain ⟨h1, h2, h3⟩ := hall r List.mem_cons_self
    simp only [List.length_cons] at hl
    have hc : count b h r = h.quiet + 1 := by
      unfold count; rw [ite_eq_left ⟨⟨h1, h2⟩, h3⟩]
    by_cases hs : Sorts b h r
    · exact Or.inl hs
    · have hlt : count b h r < b.readings := by
        by_cases hlt : count b h r < b.readings
        · exact hlt
        · exact absurd ⟨⟨h1, h2⟩, by omega⟩ hs
      have hsettled : ¬ r.percent < b.settle := by omega
      have hn : next b h r = ⟨waited b h r, h.left, count b h r, decide (r.percent < b.settle)⟩ := by
        unfold next kept; rw [ite_eq_right hs, ite_eq_right hsettled]
      refine Or.inr (ih _ ?_ ?_ ?_)
      · intro he; subst he; simp only [List.length_nil] at hl; omega
      · intro q hq
        rw [hn]
        exact hall q (List.mem_cons_of_mem _ hq)
      · rw [hn]; show b.readings ≤ count b h r + rest.length; omega

/-- The readings of the count in a row, each risen and steady, hold a sort. -/
theorem sorts_in (hq : 0 < b.readings) (rs : List Read) (h : Hold) (hl : rs.length = b.readings)
    (hall : ∀ r ∈ rs, b.settle ≤ r.percent ∧ h.left < r.percent ∧ r.steady = true) : Holds b h rs :=
  sorts_from rs h (by intro e; subst e; simp only [List.length_nil] at hl; omega) hall (by omega)

/-- Each wait lies from the reading's time to the bound of the backoff. -/
theorem wait_bounds (h1 : b.readMs ≤ b.idleMs) (h2 : b.idleMs ≤ b.backMs) {h : Hold} (r : Read)
    (hw : b.readMs ≤ h.wait ∧ h.wait ≤ b.backMs) :
    b.readMs ≤ (next b h r).wait ∧ (next b h r).wait ≤ b.backMs := by
  have hd : ∀ w most, b.readMs ≤ w → b.readMs ≤ most → most ≤ b.backMs →
      b.readMs ≤ doubled w most ∧ doubled w most ≤ b.backMs := by
    intro w most _ _ _; unfold doubled; split <;> omega
  have ha : b.readMs ≤ waited b h r ∧ waited b h r ≤ b.backMs := by
    unfold waited
    split
    · split
      · exact hd _ _ hw.1 h1 h2
      · omega
    · split
      · omega
      · exact hw
  unfold next
  split
  · split
    · exact ⟨Nat.le_refl _, by show b.readMs ≤ b.backMs; omega⟩
    · exact hd _ _ ha.1 (by omega) (Nat.le_refl _)
  · exact ha

/-- The first reading over the threshold after a settled one takes the wait back to the reading's time. -/
theorem rise_wakes {h : Hold} {r : Read} (hh : h.rested = true) (hr : b.settle ≤ r.percent) (hs : ¬ Sorts b h r) :
    (next b h r).wait = b.readMs := by
  have hsettled : ¬ r.percent < b.settle := by omega
  unfold next
  rw [ite_eq_right hs]
  show waited b h r = _
  unfold waited
  rw [ite_eq_right hsettled, ite_eq_left hh]

/-- A give that a sort did not see starts a sort within the count of quiet readings. The state `s` holds the gives that
ran beside the last walk of the sort and after it, and each reading takes the holes that they left. -/
theorem release_sorts (hq : 0 < b.readings) (H : Nat) (sz : Nat → Nat) (hz : ∀ k, 0 < sz k) {free : Nat → Bool}
    {s : Record.State} (hs : Record.Reach free s) {c want n k : Nat} (hc : s.seen c = false) (hk : k < n)
    (hg : s.gone k = true) (hu : s.seen k = false) (h : Hold) (rs : List Read) (hl : rs.length = b.readings) :
    let w := Search.walk H sz s.seen c want n
    let e := Record.edge H sz w n
    h.left = Record.record H sz w n → 100 ≤ e → Fragment.hundredth e ≤ sz k →
      (∀ r ∈ rs, b.settle ≤ r.percent ∧ r.percent = Fragment.reading e (e - Record.payload sz s.gone n) ∧
        r.steady = true) →
      Holds b h rs := by
  intro w e hleft h100 hsize hall
  refine sorts_in hq rs h hl ?_
  intro r hr
  obtain ⟨h1, h2, h3⟩ := hall r hr
  refine ⟨h1, ?_, h3⟩
  rw [hleft, h2]
  exact Record.release_rises H sz hz hs hc hk hg hu h100 hsize

/-- The state that `sort_witness` reaches: five headers read busy, and then the lowest cell off the count. -/
def given : Record.State :=
  let s : Record.State := ⟨Record.busyAll, Record.busyAll, fun _ => false, 0⟩
  let read : Record.State → Record.State := fun s =>
    { s with seen := Record.set s.seen s.at_ (s.free s.at_), at_ := s.at_ + 1 }
  let r := read (read (read (read (read s))))
  { r with gone := Record.set r.gone 0 true }

/-- The settings of the build with no option set. -/
def standard : Build := ⟨25, 3, 100, 1000, 25600⟩

/-- A state that the steps reach meets each hypothesis of `release_sorts` on the tier. A give of half of a tier
that the walk read whole is one that starts a sort. -/
theorem sort_witness :
    let sz : Nat → Nat := fun k => if k = 0 then 4096 else 1024
    let w := Search.walk 16 sz given.seen 4 1024 5
    let e := Record.edge 16 sz w 5
    let now := Fragment.reading e (e - Record.payload sz given.gone 5)
    Record.Reach Record.busyAll given ∧ given.at_ = 5 ∧ given.gone 0 = true ∧ given.seen 0 = false ∧
      100 ≤ e ∧ Fragment.hundredth e ≤ sz 0 ∧ standard.settle ≤ now ∧
      Holds standard ⟨100, Record.record 16 sz w 5, 0, false⟩ (List.replicate 3 ⟨now, true, .backed⟩) := by
  refine ⟨?_, by decide, by decide, by decide, by decide, by decide, by decide, ?_⟩
  · exact .step (.step (.step (.step (.step (.step .start .read) .read) .read) .read) .read) (.uncount 0)
  · refine sorts_in (by decide) _ _ (by decide) ?_
    intro r hr
    rw [List.eq_of_mem_replicate hr]
    exact ⟨by decide, by decide, rfl⟩

end

end LocusCarcerum.Mover
