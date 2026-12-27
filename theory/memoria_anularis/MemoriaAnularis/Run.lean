import MemoriaAnularis.Ring

/-!
# MemoriaAnularis, a run of the loculi through the two lock words

The theorems of `Loculi.lean` hold in each state that the threads can reach. This file runs the model on a build with
lock words of 16 bits and 32 loculi, and so it shows that the threads reach the states that those theorems speak of.

* `first_full`: after threads 0 to 15 hold loculi 0 to 15, `loculus_ready` goes to the second word, and
  `loculus_next` gives loculus 16.

* `each_held`: after 32 holds, `loculus_next` gives -1.

* `first_again`: after a drop of loculus 3 from that state, `loculus_next` gives loculus 3, from the first word.
-/

namespace MemoriaAnularis.Loculi

/-- The build of the run. -/
def runBuild : Build := build16 32 (by decide)

/-- The whole hold of loculus `i` by thread `i`: the fetch-or, and the three fields of the keepout. -/
def heldBy (s : State runBuild.W) (i : Nat) : State runBuild.W :=
  let sp : Span := ⟨i, i + 1, 0⟩
  let a := holdStep runBuild s i i sp
  { a with keepout := put a.keepout i sp, threads := put a.threads i (.holds i sp) }

/-- Threads 0 to `n - 1` hold loculi 0 to `n - 1`. -/
def filled : Nat → State runBuild.W
  | 0 => start runBuild
  | n + 1 => heldBy (filled n) n

/-- The threads reach the state after `n` holds. The threads from `n` up are at rest, and each thread below `n` holds the
loculus of its own number. -/
theorem filled_ok (n : Nat) (hn : n ≤ 32) :
    Reach runBuild (filled n) ∧ (∀ u, n ≤ u → (filled n).threads u = .idle) ∧
      ∀ u i, ((filled n).threads u).held = some i → u = i ∧ i < n := by
  induction n with
  | zero => exact ⟨.start, fun _ _ => rfl, fun _ _ h => by cases h⟩
  | succ n ih =>
    obtain ⟨hr, hidle, hheld⟩ := ih (by omega)
    let sp : Span := ⟨n, n + 1, 0⟩
    have hfree : ((filled n).threads n).held = none := by rw [hidle n (Nat.le_refl _)]; rfl
    have h1 : Reach runBuild (holdStep runBuild (filled n) n n sp) := .step hr (.hold n n sp hfree)
    have htook := (hold_exact runBuild hr n n sp).mpr ⟨by show n < 32; omega, fun v hv => by
      have := (hheld v n hv).2; omega⟩
    have hph : (holdStep runBuild (filled n) n n sp).threads n = .writes n sp 0 := by
      have hn : n < runBuild.N := by show n < 32; omega
      unfold holdStep at htook ⊢
      rw [ite_eq_left hn] at htook ⊢
      show (put _ n _) n = _
      have htook' : ((put (filled n).threads n _) n).held = some n := htook
      rw [put_same] at htook' ⊢
      split
      · rename_i ht; rw [ite_eq_left ht] at htook'; cases htook'
      · rfl
    have h2 := Reach.step h1 (.writeField n n sp 0 hph)
    have h3 := Reach.step h2 (.writeField n n sp 1 (put_same _ _ _))
    have h4 := Reach.step h3 (.writeField n n sp 2 (put_same _ _ _))
    refine ⟨?_, ?_, ?_⟩
    · have same : ∀ (f : Nat → Phase runBuild.W) (a b c : Phase runBuild.W), put (put (put f n a) n b) n c = put f n c := by
        intro f a b c; funext j; unfold put; split <;> rfl
      have keep : ∀ (f : Nat → Span),
          put (put (put f n (field (f n) sp 0)) n (field (put f n (field (f n) sp 0) n) sp 1)) n
            (field (put (put f n (field (f n) sp 0)) n (field (put f n (field (f n) sp 0) n) sp 1) n) sp 2) =
            put f n sp := by
        intro f; funext j
        unfold put
        by_cases h : j = n
        · simp [h, field, sp]
        · simp [h]
      have := h4
      simp only [show (0 : Nat) < 2 by decide, show (0 + 1 : Nat) < 2 by decide, show ¬ (2 : Nat) < 2 by decide,
        ite_true, ite_false, same, keep] at this
      exact this
    · intro u hu
      show (put (holdStep runBuild (filled n) n n sp).threads n _) u = _
      rw [put_other _ _ _ _ (by omega)]
      unfold holdStep
      split <;> show (put _ n _) u = _ <;> rw [put_other _ _ _ _ (by omega)] <;> exact hidle u (by omega)
    · intro u i h
      have h' : ((put (holdStep runBuild (filled n) n n sp).threads n (.holds n sp : Phase runBuild.W)) u).held = some i := h
      by_cases hu : u = n
      · subst hu; rw [put_same] at h'; cases h'; exact ⟨rfl, by omega⟩
      · rw [put_other _ _ _ _ hu] at h'
        unfold holdStep at h'
        have : ((filled n).threads u).held = some i := by
          split at h' <;> (have h2 : ((put _ n _) u : Phase runBuild.W).held = some i := h'; rwa [put_other _ _ _ _ hu] at h2)
        have := hheld u i this
        exact ⟨this.1, by omega⟩

/-- The two lock words after `n` holds. -/
def wordsOf (s : State runBuild.W) : BitVec 16 × BitVec 16 := (s.pinned 0, s.pinned 1)

/-- The first word is full, the second word is empty, and the second word gives loculus 16. -/
theorem first_full : Reach runBuild (filled 16) ∧ wordsOf (filled 16) = (0xFFFF, 0) ∧
    pick runBuild (filled 16) = .picked 16 :=
  ⟨(filled_ok 16 (by decide)).1, by decide +kernel, by rfl⟩

/-- Each loculus is held, and `loculus_next` gives -1. -/
theorem each_held : Reach runBuild (filled 32) ∧ wordsOf (filled 32) = (0xFFFF, 0xFFFF) ∧
    pick runBuild (filled 32) = .full :=
  ⟨(filled_ok 32 (by decide)).1, by decide +kernel, by rfl⟩

/-- The state after thread 3 drops loculus 3. -/
def dropped3 : State runBuild.W :=
  { filled 32 with pinned := dropWord runBuild (filled 32).pinned 3, threads := put (filled 32).threads 3 .idle }

theorem first_again : Reach runBuild dropped3 ∧ pick runBuild dropped3 = .picked 3 :=
  ⟨.step (filled_ok 32 (by decide)).1 (.drop 3 3 ⟨3, 4, 0⟩ (by rfl)), by rfl⟩

end MemoriaAnularis.Loculi
