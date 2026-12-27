/-!
# LocusCarcerum, the table that the mover reads

A movable take claims an entry outside any pass (`carcer_entry_claimed`). It searches the words of `claimed` from the
word `lowest`, past the last word back to the first. It sets a bit, stores the offset of the cell in the entry, and
raises `named` past the entry. A release clears the entry and its bit in a pass. The mover reads the entries below
`named` alone.

* `search_covers`: the search reads each word of `claimed` once, from any start. So a free bit in any word is found.
* `named_covers`: each entry that holds an offset lies below `named`, or its take has yet to raise `named`.
* `read_all`: with no take under way, the mover reads each entry that holds an offset.
* `row_inside`: a lane counts its touch in a row of the table, for each lane and each count of rows but 0.
-/

namespace LocusCarcerum.Named

/-! ## The search of the claim words -/

/-- The word that the search reads at a try, from the word it starts at. -/
def place (words start tried : Nat) : Nat := if words ≤ start + tried then start + tried - words else start + tried

theorem place_inside (words start tried : Nat) (hs : start < words) (ht : tried < words) :
    place words start tried < words := by
  unfold place; split <;> omega

/-- Each word is read at one try. -/
theorem search_covers (words start p : Nat) (hs : start < words) (hp : p < words) :
    ∃ tried, tried < words ∧ place words start tried = p ∧
      ∀ other, other < words → place words start other = p → other = tried := by
  by_cases h : start ≤ p
  · refine ⟨p - start, by omega, ?_, ?_⟩
    · unfold place; split <;> omega
    · intro other ho he; unfold place at he; split at he <;> omega
  · refine ⟨p + words - start, by omega, ?_, ?_⟩
    · unfold place; split <;> omega
    · intro other ho he; unfold place at he; split at he <;> omega

/-! ## The entries and the bound of the read -/

/-- A context: at rest, with a bit set and no offset stored, with the offset stored and `named` not yet raised, or with
an entry named. -/
inductive At where
  | idle
  | claimed (entry : Nat)
  | stored (entry : Nat)
  | names (entry : Nat)
  deriving DecidableEq, Repr

/-- The bits of `claimed`, the offset of each entry with 0 for none, the bound of the read, and each context. -/
structure State where
  bit : Nat → Bool
  word : Nat → Nat
  named : Nat
  ctx : Nat → At

def setCtx (f : Nat → At) (i : Nat) (a : At) : Nat → At := fun j => if j = i then a else f j
def setBit (f : Nat → Bool) (k : Nat) (b : Bool) : Nat → Bool := fun j => if j = k then b else f j
def setWord (f : Nat → Nat) (k p : Nat) : Nat → Nat := fun j => if j = k then p else f j

/-- The steps, each one store or one read-modify-write. -/
inductive Step : State → State → Prop where
  /-- The fetch-or of a take: the entry is its own where the bit was clear. -/
  | claim {s : State} (i k : Nat) (h : s.ctx i = .idle) :
      Step s { s with bit := setBit s.bit k true, ctx := setCtx s.ctx i (if s.bit k then .idle else .claimed k) }
  /-- The take stores the offset of its cell. -/
  | store {s : State} (i k p : Nat) (h : s.ctx i = .claimed k) (hp : 0 < p) :
      Step s { s with word := setWord s.word k p, ctx := setCtx s.ctx i (.stored k) }
  /-- The take raises `named` past its entry. -/
  | raise {s : State} (i k : Nat) (h : s.ctx i = .stored k) :
      Step s { s with named := max s.named (k + 1), ctx := setCtx s.ctx i (.names k) }
  /-- The mover stores a lower offset in an entry that holds one. -/
  | move {s : State} (k p : Nat) (h : s.word k ≠ 0) (hp : 0 < p) : Step s { s with word := setWord s.word k p }
  /-- A release clears the entry. -/
  | clear {s : State} (i k : Nat) (h : s.ctx i = .names k) :
      Step s { s with word := setWord s.word k 0, ctx := setCtx s.ctx i (.claimed k) }
  /-- The release clears the bit of the entry that holds no offset. -/
  | free {s : State} (i k : Nat) (h : s.ctx i = .claimed k) :
      Step s { s with bit := setBit s.bit k false, ctx := setCtx s.ctx i .idle }

def start : State := ⟨fun _ => false, fun _ => 0, 0, fun _ => .idle⟩

/-- The states the steps reach from the start. -/
inductive Reach : State → Prop where
  | start : Reach start
  | step {s s' : State} : Reach s → Step s s' → Reach s'

/-- Each entry that holds an offset lies below `named`, or its take has yet to raise `named`. -/
def Covered (s : State) : Prop := ∀ k, s.word k ≠ 0 → k < s.named ∨ ∃ i, s.ctx i = .stored k

/-- A context at a stored entry stays there through a step of another. -/
theorem stays {ctx : Nat → At} {i j k : Nat} {a : At} (h : ctx j = .stored k) (hi : ctx i ≠ .stored k) :
    setCtx ctx i a j = .stored k := by
  have : j ≠ i := by intro e; subst e; exact hi h
  simp [setCtx, this, h]

theorem covered_step {s s' : State} (hs : Covered s) (st : Step s s') : Covered s' := by
  cases st with
  | claim i k h =>
    intro m hm
    exact (hs m hm).imp_right fun ⟨j, hj⟩ => ⟨j, stays hj (by rw [h]; intro e; cases e)⟩
  | store i k p h hp =>
    intro m hm
    by_cases hmk : m = k
    · subst hmk; exact Or.inr ⟨i, by simp [setCtx]⟩
    · have hm' : s.word m ≠ 0 := by simpa [setWord, hmk] using hm
      exact (hs m hm').imp_right fun ⟨j, hj⟩ => ⟨j, stays hj (by rw [h]; intro e; cases e)⟩
  | raise i k h =>
    intro m hm
    by_cases hmk : m = k
    · subst hmk; exact Or.inl (by show m < max s.named (m + 1); omega)
    · rcases hs m hm with h1 | ⟨j, hj⟩
      · exact Or.inl (by show m < max s.named (k + 1); omega)
      · refine Or.inr ⟨j, stays hj ?_⟩
        rw [h]; intro e; cases e; exact hmk rfl
  | move k p h hp =>
    intro m hm
    by_cases hmk : m = k
    · subst hmk; exact hs m h
    · exact hs m (by simpa [setWord, hmk] using hm)
  | clear i k h =>
    intro m hm
    by_cases hmk : m = k
    · subst hmk; simp [setWord] at hm
    · have hm' : s.word m ≠ 0 := by simpa [setWord, hmk] using hm
      exact (hs m hm').imp_right fun ⟨j, hj⟩ => ⟨j, stays hj (by rw [h]; intro e; cases e)⟩
  | free i k h =>
    intro m hm
    exact (hs m hm).imp_right fun ⟨j, hj⟩ => ⟨j, stays hj (by rw [h]; intro e; cases e)⟩

theorem named_covers {s : State} (h : Reach s) : Covered s := by
  induction h with
  | start => intro k hk; exact absurd rfl hk
  | step _ st ih => exact covered_step ih st

/-- With no take between its store and its raise, the mover reads each entry that holds an offset. -/
theorem read_all {s : State} (h : Reach s) (hno : ∀ i k, s.ctx i ≠ .stored k) (k : Nat) (hk : s.word k ≠ 0) :
    k < s.named := (named_covers h k hk).resolve_right fun ⟨i, hi⟩ => hno i k hi

/-! ## The rows of the touches -/

/-- The row that a lane counts in: its own, or the last for a lane past the rows. -/
def row (rows lane : Nat) : Nat := if rows - 1 ≤ lane then rows - 1 else lane

theorem row_inside (rows lane : Nat) (h : 0 < rows) : row rows lane < rows := by
  unfold row; split <;> omega

end LocusCarcerum.Named
