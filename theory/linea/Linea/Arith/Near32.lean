import Linea.Arith.Pow2

/-!
# arith, the rounding of a value that a float does not hold

`round` of `binary32` gives the float nearest a rational. The last bit of a float lies 23 below its top bit, and at the
power -149 at least. `Narrow.lean` takes the theorem here for the text that `cellul.to_float` reads.

- `quantum`. The power of the last bit of a float at the size of a rational.
- `roundMagnitude_near`. `roundMagnitude` of `binary32` gives a whole multiple of `2 ^ quantum`, at most half a step
  from the rational.
-/

namespace Linea.Arith.Near32

open Linea.Arith

/-- The constants of `binary32`. -/
theorem fractionBits : binary32.fractionBits = 23 := rfl
theorem minScale : binary32.minScale = -149 := by decide

/-- 2 to the power -1 is 1/2. -/
theorem half_eq : pow2 (-1) = 1 / 2 := by
  have h := pow2_mul_neg 1
  rw [pow2_one] at h
  grind

/-- The power of the last bit of a float at the size of `a`: 23 below the top bit of `a`, and -149 at least. -/
def quantum (a : Rat) : Int := max (floorLog2 a - 23) (-149)

/-- `roundMagnitude` of a rational `a` above 0 gives a whole multiple `m` of `2 ^ quantum a`, with `m` at most
`2 ^ 24`. The multiple lies at most half a step from `a`. The significand lies below `2 ^ 24` and is normal, or it is
at the power -149. The power is the quantum, or one above it where the multiple carries to `2 ^ 24`. -/
theorem roundMagnitude_near (a : Rat) (ha : 0 < a) :
    ∃ m : Nat,
      (((binary32.roundMagnitude a).1 : Nat) : Rat) * pow2 (binary32.roundMagnitude a).2 =
        (m : Rat) * pow2 (quantum a) ∧
      m ≤ 2 ^ 24 ∧ (m : Rat) - 1 / 2 ≤ a * pow2 (-quantum a) ∧ a * pow2 (-quantum a) ≤ (m : Rat) + 1 / 2 ∧
      (binary32.roundMagnitude a).1 < 2 ^ 24 ∧ -149 ≤ (binary32.roundMagnitude a).2 ∧
      (2 ^ 23 ≤ (binary32.roundMagnitude a).1 ∨ (binary32.roundMagnitude a).2 = -149) ∧
      ((binary32.roundMagnitude a).2 = quantum a ∨
        ((binary32.roundMagnitude a).2 = quantum a + 1 ∧ m = 2 ^ 24)) := by
  obtain ⟨lo, hi⟩ := floorLog2_bounds a ha
  have e_ge : floorLog2 a - 23 ≤ quantum a := by unfold quantum; omega
  have e_low : -149 ≤ quantum a := by unfold quantum; omega
  have e_cases : quantum a = floorLog2 a - 23 ∨ quantum a = -149 := by unfold quantum; omega
  have s_pos : 0 < a * pow2 (-quantum a) := Rat.mul_pos ha (pow2_pos _)
  have s_lt : a * pow2 (-quantum a) < pow2 24 := by
    have step : a * pow2 (-quantum a) < pow2 (floorLog2 a + 1) * pow2 (-quantum a) :=
      Rat.mul_lt_mul_of_pos_right hi (pow2_pos _)
    rw [← pow2_add] at step
    exact rat_lt_of_lt_of_le step (pow2_le_pow2 (by omega))
  have s_ge : quantum a = floorLog2 a - 23 → pow2 23 ≤ a * pow2 (-quantum a) := by
    intro h
    have step : pow2 (floorLog2 a) * pow2 (-quantum a) ≤ a * pow2 (-quantum a) :=
      Rat.mul_le_mul_of_nonneg_right lo (Rat.le_of_lt (pow2_pos _))
    rw [← pow2_add, show floorLog2 a + -quantum a = 23 by omega] at step
    exact step
  have p24 : pow2 24 = (((2 ^ 24 : Nat) : Int) : Rat) := by
    rw [show (24 : Int) = ((24 : Nat) : Int) from rfl, pow2_natCast, Rat.intCast_natCast]
  have p23 : pow2 23 = (((2 ^ 23 : Nat) : Int) : Rat) := by
    rw [show (23 : Int) = ((23 : Nat) : Int) from rfl, pow2_natCast, Rat.intCast_natCast]
  unfold Format.roundMagnitude
  simp only [fractionBits, minScale, Nat.reduceAdd]
  rw [show max (floorLog2 a - ((23 : Nat) : Int)) (-149) = quantum a from rfl]
  generalize a * pow2 (-quantum a) = s at s_pos s_lt s_ge ⊢
  have f_nonneg : 0 ≤ s.floor := Rat.le_floor_iff.mpr (by rw [Rat.intCast_ofNat]; exact Rat.le_of_lt s_pos)
  have f1 := Rat.floor_le s
  have f2 := Rat.lt_floor_add_one s
  rw [Rat.intCast_add, Rat.intCast_one] at f2
  have n_cast : ((s.floor.toNat : Nat) : Rat) = (s.floor : Rat) := by
    rw [← Rat.intCast_natCast, Int.toNat_of_nonneg f_nonneg]
  have n_lt : s.floor.toNat < 2 ^ 24 := by
    have : s.floor < ((2 ^ 24 : Nat) : Int) := Rat.intCast_lt_intCast.mp (rat_lt_of_le_of_lt f1 (p24 ▸ s_lt))
    omega
  have n_ge : quantum a = floorLog2 a - 23 → 2 ^ 23 ≤ s.floor.toNat := by
    intro h
    have : ((2 ^ 23 : Nat) : Int) ≤ s.floor := Rat.le_floor_iff.mpr (p23 ▸ s_ge h)
    omega
  rw [← n_cast] at f1 f2
  generalize s.floor.toNat = n at f1 f2 n_lt n_ge
  have two : (1 / 2 : Rat) + 1 / 2 = 1 := by grind
  have half := pow2_pos (-1)
  rw [half_eq] at half
  have one_cast : ((n + 1 : Nat) : Rat) = (n : Rat) + 1 := by rw [Rat.natCast_add]; rfl
  have carry_value : ((2 ^ 23 : Nat) : Rat) * pow2 (quantum a + 1) = ((2 ^ 24 : Nat) : Rat) * pow2 (quantum a) := by
    rw [pow2_succ, show ((2 ^ 24 : Nat) : Rat) = ((2 ^ 23 : Nat) : Rat) * 2 by
      rw [show (2 ^ 24 : Nat) = 2 ^ 23 * 2 from rfl, Rat.natCast_mul]; rfl]
    grind
  by_cases up : 1 / 2 < s - (n : Rat) ∨ (s - (n : Rat) = 1 / 2 ∧ n % 2 = 1)
  · rw [ite_eq_left up]
    have rest_ge : 1 / 2 ≤ s - (n : Rat) := by
      rcases up with h | h
      · exact Rat.le_of_lt h
      · rw [h.1]
        exact Rat.le_refl
    have m_le : n + 1 ≤ 2 ^ 24 := by omega
    by_cases carry : n + 1 = 2 ^ 24
    · rw [ite_eq_left carry]
      dsimp only
      refine ⟨n + 1, ?_, m_le, ?_, ?_, show 2 ^ 23 < 2 ^ 24 by decide, by omega, Or.inl (Nat.le_refl _),
        Or.inr ⟨rfl, carry⟩⟩
      · rw [carry]
        exact carry_value
      · rw [one_cast]
        generalize (1 / 2 : Rat) = h at two half rest_ge ⊢
        grind
      · rw [one_cast]
        generalize (1 / 2 : Rat) = h at two half f2 ⊢
        grind
    · rw [ite_eq_right carry]
      dsimp only
      refine ⟨n + 1, rfl, m_le, ?_, ?_, by omega, e_low, ?_, Or.inl rfl⟩
      · rw [one_cast]
        generalize (1 / 2 : Rat) = h at two half rest_ge ⊢
        grind
      · rw [one_cast]
        generalize (1 / 2 : Rat) = h at two half f2 ⊢
        grind
      · rcases e_cases with h | h
        · exact Or.inl (by have := n_ge h; omega)
        · exact Or.inr h
  · rw [ite_eq_right up]
    have rest_le : s - (n : Rat) ≤ 1 / 2 := by
      by_cases h : 1 / 2 < s - (n : Rat)
      · exact absurd (Or.inl h) up
      · exact Rat.not_lt.mp h
    have no_carry : n ≠ 2 ^ 24 := by omega
    rw [ite_eq_right no_carry]
    dsimp only
    refine ⟨n, rfl, by omega, ?_, ?_, n_lt, e_low, ?_, Or.inl rfl⟩
    · generalize (1 / 2 : Rat) = h at two half f1 ⊢
      grind
    · generalize (1 / 2 : Rat) = h at two half rest_le ⊢
      grind
    · rcases e_cases with h | h
      · exact Or.inl (n_ge h)
      · exact Or.inr h

end Linea.Arith.Near32
