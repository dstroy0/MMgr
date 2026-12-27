/-!
# LocusCarcerum, the search of a move

One step of the mover (`carcer_moved`) looks for a movable cell and a free run below it that holds the cell. It takes
the movable cell at the highest place first. A walk of the tier (`carcer_swept`) reads each header once, joins the free
cells that are together, and takes the first run that holds the cell and lies below it. Where no run holds the cell,
the step rules out each cell of that size or more, and takes the next cell down. The step ends with a move, or with no
cell left to try.

The tier is its cells by place: `sz k` is the payload of the cell at place `k`, and `pos k` is its offset. A walk has a
view, `free k`, which says whether it read the header at place `k` free. A give can store a header free between two
walks of one step. A take cannot, since the step holds the cellblock closed. So the view of a later walk holds each free
cell of the view of an earlier one, and `Grows` states that.

* `walk_found`: the run that a walk takes is free, holds the cell, and lies below it.
* `walk_none`: a walk that takes no run leaves none below the cell that holds it.
* `none_left`: a step that moves nothing leaves no movable cell that a free run of its first walk holds. The cells that
  the step ruled out with no walk of their own are among them.
* `moves_down`: a move takes a cell to a lower offset.
* `sort_ends`: a run of moves with no take between them ends. Its count is at max the sum of the offsets.
-/

namespace LocusCarcerum.Search

section

variable (H : Nat) (sz : Nat → Nat)

/-- The offset of the cell at a place: the footprints of the cells below it. -/
def pos : Nat → Nat
  | 0 => 0
  | k + 1 => pos k + (H + sz k)

theorem pos_mono {a b : Nat} (h : a ≤ b) : pos H sz a ≤ pos H sz b := by
  induction b with
  | zero => have : a = 0 := by omega
            subst this; exact Nat.le_refl _
  | succ b ih =>
    by_cases hab : a = b + 1
    · subst hab; exact Nat.le_refl _
    · have := ih (by omega)
      simp only [pos]; omega

theorem pos_lt (hz : ∀ k, 0 < sz k) {a b : Nat} (h : a < b) : pos H sz a < pos H sz b := by
  have h1 := pos_mono H sz (show a + 1 ≤ b from h)
  have h2 := hz a
  simp only [pos] at h1; omega

/-- A free run below the cell at place `c` holds `want` bytes. The run is the cells from `a` up to `b`, joined. -/
def Fits (free : Nat → Bool) (c want : Nat) : Prop :=
  ∃ a b, a < b ∧ b ≤ c ∧ (∀ j, a ≤ j → j < b → free j = true) ∧ pos H sz a + H + want ≤ pos H sz b

/-- What a walk holds at a place: the start and the bytes of the run open there, 0 for none, the run it took, and the
payload of the cells it read busy. -/
structure Walk where
  start : Nat
  run : Nat
  found : Option Nat
  held : Nat

/-- The loop of the walk over the cells below a place, for `want` bytes below the cell at place `c`. -/
def walk (free : Nat → Bool) (c want : Nat) : Nat → Walk
  | 0 => ⟨0, 0, none, 0⟩
  | k + 1 =>
    let w := walk free c want k
    if free k then
      { w with start := if w.run = 0 then k else w.start,
               run := if w.run = 0 then sz k else w.run + sz k + H }
    else
      { start := w.start, run := 0,
        found := if w.found = none ∧ w.run ≠ 0 ∧ want ≤ w.run ∧ k ≤ c then some w.start else w.found,
        held := w.held + sz k }

/-- The invariant of the loop. -/
structure WalkInv (free : Nat → Bool) (c want k : Nat) (w : Walk) : Prop where
  shut : w.run = 0 → ∀ j, j + 1 = k → free j = false
  opened : w.run ≠ 0 → w.start < k ∧ (∀ j, w.start ≤ j → j < k → free j = true) ∧
    pos H sz w.start + H + w.run = pos H sz k ∧ (∀ j, j + 1 = w.start → free j = false)
  hit : ∀ a, w.found = some a → ∃ b, a < b ∧ b ≤ c ∧ (∀ j, a ≤ j → j < b → free j = true) ∧
    pos H sz a + H + want ≤ pos H sz b
  miss : w.found = none → ∀ a b, a < b → b ≤ c → (∀ j, a ≤ j → j < b → free j = true) →
    (∃ j, b ≤ j ∧ j < k ∧ free j = false) → pos H sz b < pos H sz a + H + want

theorem walk_inv (hz : ∀ k, 0 < sz k) (free : Nat → Bool) (c want : Nat) (hc : free c = false) (k : Nat) :
    WalkInv H sz free c want k (walk H sz free c want k) := by
  induction k with
  | zero =>
    refine ⟨?_, ?_, ?_, ?_⟩
    · intro _ j hj; omega
    · intro h; exact absurd rfl h
    · intro a h; simp [walk] at h
    · rintro _ a b _ _ _ ⟨j, _, hj, _⟩; omega
  | succ k ih =>
    simp only [walk]
    generalize walk H sz free c want k = w at ih
    have hzk := hz k
    cases hf : free k with
    | true =>
      simp only [ite_true]
      refine ⟨?_, ?_, ih.hit, ?_⟩
      · intro h
        by_cases hr : w.run = 0
        · simp [hr] at h; omega
        · simp [hr] at h
      · intro _
        by_cases hr : w.run = 0
        · simp only [hr, ite_true]
          refine ⟨by omega, ?_, by simp only [pos]; omega, ih.shut hr⟩
          intro j h1 h2
          have : j = k := by omega
          subst this; exact hf
        · simp only [hr, ite_false]
          obtain ⟨h1, h2, h3, h4⟩ := ih.opened hr
          refine ⟨by omega, ?_, by simp only [pos]; omega, h4⟩
          intro j hj1 hj2
          by_cases hjk : j = k
          · subst hjk; exact hf
          · exact h2 j hj1 (by omega)
      · intro hn a b hab hbc hfree hj
        obtain ⟨j, hj1, hj2, hj3⟩ := hj
        refine ih.miss hn a b hab hbc hfree ⟨j, hj1, ?_, hj3⟩
        by_cases hjk : j = k
        · subst hjk; rw [hf] at hj3; cases hj3
        · omega
    | false =>
      simp only [Bool.false_eq_true, ite_false]
      refine ⟨?_, ?_, ?_, ?_⟩
      · intro _ j hj
        have : j = k := by omega
        subst this; exact hf
      · intro h; exact absurd rfl h
      · intro a ha
        dsimp only at ha
        split at ha
        · next h =>
          obtain ⟨_, hr, hw, hkc⟩ := h
          obtain ⟨h1, h2, h3, _⟩ := ih.opened hr
          simp only [Option.some.injEq] at ha
          subst ha
          exact ⟨k, h1, hkc, h2, by omega⟩
        · exact ih.hit a ha
      · intro hn a b hab hbc hfree hj
        dsimp only at hn
        split at hn
        · cases hn
        · next hno =>
          by_cases hbefore : ∃ j, b ≤ j ∧ j < k ∧ free j = false
          · exact ih.miss hn a b hab hbc hfree hbefore
          · -- the cell at this place is the one that ends the run
            have hbk : b ≤ k := by obtain ⟨j, hj1, hj2, _⟩ := hj; omega
            have hrun : ∀ j, a ≤ j → j < k → free j = true := by
              intro j h1 h2
              by_cases hjb : j < b
              · exact hfree j h1 hjb
              · cases hv : free j with
                | true => rfl
                | false => exact absurd ⟨j, by omega, h2, hv⟩ hbefore
            have hkc : k ≤ c := by
              by_cases hkc : k ≤ c
              · exact hkc
              · have := hrun c (by omega) (by omega)
                rw [hc] at this; cases this
            have hr : w.run ≠ 0 := by
              intro hr
              have h1 := ih.shut hr (k - 1) (by omega)
              have h2 := hrun (k - 1) (by omega) (by omega)
              rw [h1] at h2; cases h2
            obtain ⟨h1, _, h3, h4⟩ := ih.opened hr
            have hsa : w.start ≤ a := by
              by_cases hsa : w.start ≤ a
              · exact hsa
              · have h5 := h4 (w.start - 1) (by omega)
                have h6 := hrun (w.start - 1) (by omega) (by omega)
                rw [h5] at h6; cases h6
            have hw : w.run < want := by
              by_cases hw : w.run < want
              · exact hw
              · exact absurd ⟨hn, hr, by omega, hkc⟩ hno
            have p1 := pos_mono H sz hbk
            have p2 := pos_mono H sz hsa
            omega

/-- The run that a walk takes is free, holds the cell, and lies below it. -/
theorem walk_found (hz : ∀ k, 0 < sz k) (free : Nat → Bool) (c want n a : Nat) (hc : free c = false)
    (h : (walk H sz free c want n).found = some a) :
    ∃ b, a < b ∧ b ≤ c ∧ (∀ j, a ≤ j → j < b → free j = true) ∧ pos H sz a + H + want ≤ pos H sz b :=
  (walk_inv H sz hz free c want hc n).hit a h

/-- A walk that takes no run leaves none below the cell that holds it. -/
theorem walk_none (hz : ∀ k, 0 < sz k) (free : Nat → Bool) (c want n : Nat) (hc : free c = false) (hn : c < n)
    (h : (walk H sz free c want n).found = none) : ¬ Fits H sz free c want := by
  rintro ⟨a, b, hab, hbc, hfree, hw⟩
  have := (walk_inv H sz hz free c want hc n).miss h a b hab hbc hfree ⟨c, hbc, hn, hc⟩
  omega

theorem fits_more {free later : Nat → Bool} (h : ∀ k, free k = true → later k = true) {c want : Nat} :
    Fits H sz free c want → Fits H sz later c want := by
  rintro ⟨a, b, h1, h2, h3, h4⟩
  exact ⟨a, b, h1, h2, fun j p q => h j (h3 j p q), h4⟩

theorem fits_less {free : Nat → Bool} {c d want less : Nat} (hcd : c ≤ d) (hw : less ≤ want) :
    Fits H sz free c want → Fits H sz free d less := by
  rintro ⟨a, b, h1, h2, h3, h4⟩
  exact ⟨a, b, h1, by omega, h3, by omega⟩

end

/-! ## The step -/

/-- The read of the table (`carcer_entry_highest`): the places of the named cells in any order, and the highest of
them below a place that is smaller than a size. -/
def highest (sz : Nat → Nat) (below refused : Nat) : List Nat → Option Nat → Option Nat
  | [], best => best
  | k :: rest, best =>
    highest sz below refused rest
      (if k < below ∧ sz k < refused ∧ (∀ b, best = some b → b < k) then some k else best)

/-- A place the read can pick. -/
def Can (sz : Nat → Nat) (below refused : Nat) (k : Nat) : Prop := k < below ∧ sz k < refused

theorem highest_spec (sz : Nat → Nat) (below refused : Nat) (places : List Nat) (best : Option Nat)
    (hb : ∀ b, best = some b → Can sz below refused b) :
    (∀ k, highest sz below refused places best = some k →
      Can sz below refused k ∧ (k ∈ places ∨ best = some k) ∧ (∀ b, best = some b → b ≤ k) ∧
        ∀ m ∈ places, Can sz below refused m → m ≤ k) ∧
    (highest sz below refused places best = none → best = none ∧ ∀ m ∈ places, ¬ Can sz below refused m) := by
  induction places generalizing best with
  | nil =>
    refine ⟨?_, ?_⟩
    · intro k h
      simp only [highest] at h
      refine ⟨hb k h, Or.inr h, ?_, by simp⟩
      intro b hb'; rw [h] at hb'; cases hb'; exact Nat.le_refl _
    · intro h; exact ⟨h, by simp⟩
  | cons p rest ih =>
    simp only [highest]
    by_cases hp : p < below ∧ sz p < refused ∧ (∀ b, best = some b → b < p)
    · rw [ite_eq_left hp]
      obtain ⟨i1, i2⟩ := ih (some p) (by intro b h; cases h; exact ⟨hp.1, hp.2.1⟩)
      refine ⟨?_, ?_⟩
      · intro k h
        obtain ⟨h1, h2, h3, h4⟩ := i1 k h
        have hpk := h3 p rfl
        refine ⟨h1, ?_, ?_, ?_⟩
        · rcases h2 with h2 | h2
          · exact Or.inl (List.mem_cons_of_mem _ h2)
          · cases h2; exact Or.inl List.mem_cons_self
        · intro b hb'; have := hp.2.2 b hb'; omega
        · intro m hm hcan
          rcases List.mem_cons.1 hm with rfl | hm
          · exact hpk
          · exact h4 m hm hcan
      · intro h; cases (i2 h).1
    · rw [ite_eq_right hp]
      obtain ⟨i1, i2⟩ := ih best hb
      refine ⟨?_, ?_⟩
      · intro k h
        obtain ⟨h1, h2, h3, h4⟩ := i1 k h
        refine ⟨h1, h2.imp_left (List.mem_cons_of_mem _), h3, ?_⟩
        intro m hm hcan
        rcases List.mem_cons.1 hm with rfl | hm
        · by_cases hall : ∀ b, best = some b → b < m
          · exact absurd ⟨hcan.1, hcan.2, hall⟩ hp
          · cases hbest : best with
            | none => rw [hbest] at hall; exact absurd (fun b h => by cases h) hall
            | some b =>
              have hbk := h3 b hbest
              have : ¬ b < m := fun hlt => hall (fun b' h' => by rw [hbest] at h'; cases h'; exact hlt)
              omega
        · exact h4 m hm hcan
      · intro h
        obtain ⟨hbest, hrest⟩ := i2 h
        refine ⟨hbest, ?_⟩
        intro m hm hcan
        rcases List.mem_cons.1 hm with rfl | hm
        · exact hp ⟨hcan.1, hcan.2, fun b h' => by rw [hbest] at h'; cases h'⟩
        · exact hrest m hm hcan

/-- The views of the walks of one step: a later view holds each free cell of an earlier one. -/
def Grows (view : Nat → Nat → Bool) : Prop := ∀ j k, view j k = true → view (j + 1) k = true

section

variable (H : Nat) (sz : Nat → Nat) (n : Nat) (named : List Nat) (view : Nat → Nat → Bool)

/-- The loop of a step from its walk `j`, with the place and the size that bound the next cell. It ends with the place
of the cell that moves and the place of the run it moves to, or with none. -/
inductive Tries : Nat → Nat → Nat → Option (Nat × Nat) → Prop where
  | over {j below refused : Nat} (h : highest sz below refused named none = none) : Tries j below refused none
  | moves {j below refused k a : Nat} (h : highest sz below refused named none = some k)
      (hw : (walk H sz (view j) k (sz k) n).found = some a) : Tries j below refused (some (k, a))
  | refuses {j below refused k : Nat} {r : Option (Nat × Nat)} (h : highest sz below refused named none = some k)
      (hw : (walk H sz (view j) k (sz k) n).found = none) (rest : Tries (j + 1) k (sz k) r) :
      Tries j below refused r

variable {H sz n named view}

theorem highest_none_spec {below refused : Nat} (h : highest sz below refused named none = none) :
    ∀ m ∈ named, ¬ Can sz below refused m :=
  ((highest_spec sz below refused named none (by intro b h; cases h)).2 h).2

theorem highest_some_spec {below refused k : Nat} (h : highest sz below refused named none = some k) :
    Can sz below refused k ∧ k ∈ named ∧ ∀ m ∈ named, Can sz below refused m → m ≤ k := by
  obtain ⟨h1, h2, _, h4⟩ := (highest_spec sz below refused named none (by intro b h; cases h)).1 k h
  exact ⟨h1, h2.resolve_right (by intro h; cases h), h4⟩

/-- A step from walk `j` that moves nothing: no cell it could try has a free run of that walk that holds it. -/
theorem none_from (hz : ∀ k, 0 < sz k) (hbusy : ∀ j, ∀ k ∈ named, view j k = false) (hin : ∀ k ∈ named, k < n)
    (hg : Grows view) {j below refused : Nat} {r : Option (Nat × Nat)}
    (t : Tries H sz n named view j below refused r) (hr : r = none) :
    ∀ m ∈ named, m < below → sz m < refused → ¬ Fits H sz (view j) m (sz m) := by
  induction t with
  | over h => intro m hm h1 h2; exact absurd ⟨h1, h2⟩ (highest_none_spec h m hm)
  | moves _ _ => cases hr
  | @refuses j below refused k r h hw _ ih =>
    intro m hm h1 h2 hfit
    obtain ⟨_, hk, hmax⟩ := highest_some_spec h
    have hmk := hmax m hm ⟨h1, h2⟩
    have hno := walk_none H sz hz (view j) k (sz k) n (hbusy j k hk) (hin k hk) hw
    by_cases hsize : sz k ≤ sz m
    · exact hno (fits_less H sz hmk hsize hfit)
    · have hne : m ≠ k := by intro e; subst e; exact hsize (Nat.le_refl _)
      exact ih hr m hm (by omega) (by omega) (fits_more H sz (hg j) hfit)

/-- A step that moves nothing leaves no named cell that a free run of its first walk holds. -/
theorem none_left (hz : ∀ k, 0 < sz k) (hbusy : ∀ j, ∀ k ∈ named, view j k = false) (hin : ∀ k ∈ named, k < n)
    (hg : Grows view) {refused : Nat} (hsize : ∀ k ∈ named, sz k < refused)
    (t : Tries H sz n named view 0 n refused none) : ∀ m ∈ named, ¬ Fits H sz (view 0) m (sz m) :=
  fun m hm => none_from hz hbusy hin hg t rfl m hm (hin m hm) (hsize m hm)

/-- A move takes a named cell to a lower offset, over a run that is free and holds it. -/
theorem moves_down (hz : ∀ k, 0 < sz k) (hbusy : ∀ j, ∀ k ∈ named, view j k = false)
    {j below refused k a : Nat} {r : Option (Nat × Nat)} (t : Tries H sz n named view j below refused r)
    (hr : r = some (k, a)) :
    k ∈ named ∧ pos H sz a < pos H sz k ∧ ∃ i, Fits H sz (view i) k (sz k) := by
  induction t with
  | over _ => cases hr
  | @moves j below refused k' a' h hw =>
    cases hr
    obtain ⟨_, hk, _⟩ := highest_some_spec h
    obtain ⟨b, h1, h2, h3, h4⟩ := walk_found H sz hz (view j) k (sz k) n a (hbusy j k hk) hw
    exact ⟨hk, pos_lt H sz hz (by omega), j, a, b, h1, h2, h3, h4⟩
  | refuses _ _ _ ih => exact ih hr

/-- Each step ends: from any bounds, the loop reaches a move or the last cell it can try. -/
theorem step_ends (j below refused : Nat) : ∃ r, Tries H sz n named view j below refused r := by
  induction below using Nat.strongRecOn generalizing j refused with
  | ind below ih =>
    cases h : highest sz below refused named none with
    | none => exact ⟨none, .over h⟩
    | some k =>
      cases hw : (walk H sz (view j) k (sz k) n).found with
      | some a => exact ⟨_, .moves h hw⟩
      | none =>
        obtain ⟨r, hr⟩ := ih k (highest_some_spec h).1.1 (j + 1) (sz k)
        exact ⟨r, .refuses h hw hr⟩

end

/-! ## The run of moves -/

/-- The sum of the offsets that the entries of a table hold. -/
def total : List Nat → Nat
  | [] => 0
  | p :: rest => p + total rest

/-- One move: one entry takes a lower offset, and the others hold what they held. -/
inductive Lowered : List Nat → List Nat → Prop where
  | here {p q : Nat} {rest : List Nat} (h : q < p) : Lowered (p :: rest) (q :: rest)
  | there {p : Nat} {rest rest' : List Nat} (h : Lowered rest rest') : Lowered (p :: rest) (p :: rest')

/-- One give: one entry holds no offset after it, which reads 0. -/
inductive Dropped : List Nat → List Nat → Prop where
  | here {p : Nat} {rest : List Nat} : Dropped (p :: rest) (0 :: rest)
  | there {p : Nat} {rest rest' : List Nat} (h : Dropped rest rest') : Dropped (p :: rest) (p :: rest')

theorem lowered_total {t t' : List Nat} (h : Lowered t t') : total t' < total t := by
  induction h with
  | here h => simp only [total]; omega
  | there _ ih => simp only [total]; omega

theorem dropped_total {t t' : List Nat} (h : Dropped t t') : total t' ≤ total t := by
  induction h with
  | here => simp only [total]; omega
  | there _ ih => simp only [total]; omega

/-- A run of moves, with any gives of movable cells between them: the count of its moves. -/
inductive Sorts : List Nat → Nat → List Nat → Prop where
  | rest {t : List Nat} : Sorts t 0 t
  | move {t u v : List Nat} {m : Nat} (h : Lowered t u) (r : Sorts u m v) : Sorts t (m + 1) v
  | give {t u v : List Nat} {m : Nat} (h : Dropped t u) (r : Sorts u m v) : Sorts t m v

/-- A run of moves with no take between them ends: its count is at max the sum of the offsets at its start. -/
theorem sort_ends {t v : List Nat} {m : Nat} (h : Sorts t m v) : m ≤ total t := by
  induction h with
  | rest => exact Nat.zero_le _
  | move h _ ih => have := lowered_total h; omega
  | give h _ ih => have := dropped_total h; omega

end LocusCarcerum.Search
