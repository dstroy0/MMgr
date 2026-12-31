import Linea.Arith.Near32

/-!
# Linea, the text to float of cellul

`cellul.to_float` first takes the double nearest the text. Where that double is not halfway between two floats, the C
narrows it. Where it is, the C compares the text with it by every digit, and steps the double by one toward the text.
Then it narrows. This file proves that the float is the one nearest the text itself, with a tie to even.

The text is a rational `q` above 0, and `d` is the double nearest it. `Format.lean` gives the rounding of IEEE 754, and
`roundMagnitude` of `binary32` is the significand and the power of the float nearest a rational.

- `Halfway`. A point halfway between two floats next to each other.
- `same`. Two rationals with no halfway point from one to the other have one nearest float.
- `halfway_double`. Each halfway point is a double.
- `halfway_iff`. The test of the C on the low bits of the significand finds each halfway point, and no other double.
- `above_next`, `below_next`, `below_next_edge`. One added to the pattern of a double, or one taken, gives the next
  double.
- `odd_not_halfway`. That next double is not halfway.
- `off_point`, `on_point`, `above_point`, `below_point`. The float of the C is the float nearest the text, in each case
  of the C.
- `tiny`. A rational below half of the least float gives the float 0, which the C gives where `d` is 0.
-/

namespace Linea.Narrow

open Linea.Arith Linea.Arith.Near32

/-- The value of the float nearest a rational above 0. -/
def nearest (a : Rat) : Rat := ((binary32.roundMagnitude a).1 : Rat) * pow2 (binary32.roundMagnitude a).2

/-- A point halfway between two floats: an odd multiple of half the last bit of the lower one. -/
def Halfway (t : Rat) : Prop :=
  ∃ (k : Nat) (f : Int), t = ((2 * k + 1 : Nat) : Rat) * pow2 (f - 1) ∧ k < 2 ^ 24 ∧ -149 ≤ f ∧
    (2 ^ 23 ≤ k ∨ f = -149)

/-- A double: a significand below `2 ^ 53` at a power of -1074 or more. -/
def Double (v : Rat) : Prop := ∃ (m : Nat) (e : Int), v = (m : Rat) * pow2 e ∧ m < 2 ^ 53 ∧ -1074 ≤ e

/-- `d` is a double nearest `q`: no double lies between the two. -/
def NearestDouble (q d : Rat) : Prop :=
  Double d ∧ (∀ v, Double v → q ≤ v → d ≤ v) ∧ (∀ v, Double v → v ≤ q → v ≤ d)

theorem cast_le {a b : Nat} (h : a ≤ b) : (a : Rat) ≤ (b : Rat) := Rat.natCast_le_natCast.mpr h

theorem cast_lt {a b : Nat} (h : a < b) : (a : Rat) < (b : Rat) := Rat.natCast_lt_natCast.mpr h

theorem scale_le {a b x : Rat} (h : a ≤ b) (hx : 0 < x) : a * x ≤ b * x :=
  Rat.mul_le_mul_of_nonneg_right h (Rat.le_of_lt hx)

theorem scale_lt {a b x : Rat} (h : a < b) (hx : 0 < x) : a * x < b * x := Rat.mul_lt_mul_of_pos_right h hx

theorem pow2_half (q : Int) : pow2 q = pow2 (q - 1) * 2 := by
  have h := pow2_succ (q - 1)
  rwa [show q - 1 + 1 = q by omega] at h

theorem half_low (m x y : Rat) (h : x = y * 2) : (m - 1 / 2) * x = (m * 2 - 1) * y := by
  rw [h]
  grind

theorem half_high (m x y : Rat) (h : x = y * 2) : (m + 1 / 2) * x = (m * 2 + 1) * y := by
  rw [h]
  grind

/-- What `roundMagnitude_near` gives, with each bound on the rational itself. -/
theorem facts (a : Rat) (ha : 0 < a) :
    ∃ m : Nat, nearest a = (m : Rat) * pow2 (quantum a) ∧ m ≤ 2 ^ 24 ∧
      ((m : Rat) * 2 - 1) * pow2 (quantum a - 1) ≤ a ∧ a ≤ ((m : Rat) * 2 + 1) * pow2 (quantum a - 1) ∧
      -149 ≤ quantum a ∧ (2 ^ 23 ≤ m ∨ quantum a = -149) ∧ a < ((2 ^ 24 : Nat) : Rat) * pow2 (quantum a) ∧
      (quantum a = -149 ∨ ((2 ^ 23 : Nat) : Rat) * pow2 (quantum a) ≤ a) := by
  obtain ⟨m, val, m_le, lo, hi, _, _, norm, power⟩ := roundMagnitude_near a ha
  have back : a * pow2 (-quantum a) * pow2 (quantum a) = a := by
    have h := pow2_mul_neg (quantum a)
    grind
  have pos := pow2_pos (quantum a)
  have hp := pow2_half (quantum a)
  have lo' := scale_le lo pos
  have hi' := scale_le hi pos
  rw [back] at lo' hi'
  obtain ⟨fl, fh⟩ := floorLog2_bounds a ha
  have p24 : ((2 ^ 24 : Nat) : Rat) * pow2 (quantum a) = pow2 (24 + quantum a) := by
    rw [pow2_add, show (24 : Int) = ((24 : Nat) : Int) from rfl, pow2_natCast]
  have p23 : ((2 ^ 23 : Nat) : Rat) * pow2 (quantum a) = pow2 (23 + quantum a) := by
    rw [pow2_add, show (23 : Int) = ((23 : Nat) : Int) from rfl, pow2_natCast]
  refine ⟨m, val, m_le, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · rwa [half_low _ _ _ hp] at lo'
  · rwa [half_high _ _ _ hp] at hi'
  · unfold quantum; omega
  · rcases power with h | ⟨_, h⟩
    · rcases norm with n | n
      · left
        rw [h] at val
        have same_m : ((binary32.roundMagnitude a).1 : Rat) = (m : Rat) := by
          have ne := pow2_ne_zero (quantum a)
          grind
        have := Rat.natCast_inj.mp same_m
        omega
      · right; omega
    · left; omega
  · rw [p24]
    exact rat_lt_of_lt_of_le fh (pow2_le_pow2 (by unfold quantum; omega))
  · by_cases h : quantum a = -149
    · exact Or.inl h
    · right
      rw [p23]
      exact Rat.le_trans (pow2_le_pow2 (by unfold quantum at h ⊢; omega)) fl

theorem quantum_mono (a b : Rat) (ha : 0 < a) (hab : a ≤ b) : quantum a ≤ quantum b := by
  have hb : 0 < b := rat_lt_of_lt_of_le ha hab
  have la := (floorLog2_bounds a ha).1
  have hb' := (floorLog2_bounds b hb).2
  have := pow2_lt_iff.mp (rat_lt_of_le_of_lt la (rat_lt_of_le_of_lt hab hb'))
  unfold quantum
  omega

theorem halfway_of (k : Nat) (f : Int) (hk : k < 2 ^ 24) (hf : -149 ≤ f) (n : 2 ^ 23 ≤ k ∨ f = -149) :
    Halfway (((k : Rat) * 2 + 1) * pow2 (f - 1)) := by
  refine ⟨k, f, ?_, hk, hf, n⟩
  rw [Rat.natCast_add, Rat.natCast_mul]
  have : ((2 : Nat) : Rat) = 2 := rfl
  have : ((1 : Nat) : Rat) = 1 := rfl
  grind

/-- Two rationals with no halfway point from one to the other have one nearest value. -/
theorem same_value (a b : Rat) (ha : 0 < a) (hab : a ≤ b) (none : ∀ t, Halfway t → a ≤ t → ¬ t ≤ b) :
    nearest a = nearest b := by
  have hb : 0 < b := rat_lt_of_lt_of_le ha hab
  obtain ⟨m, va, m_le, _, a_hi, qa_low, m_norm, a_top, _⟩ := facts a ha
  obtain ⟨n, vb, n_le, b_lo, _, qb_low, n_norm, _, b_low⟩ := facts b hb
  have mono := quantum_mono a b ha hab
  by_cases eq : a = b
  · rw [eq]
  have strict : a < b := Rat.lt_of_le_of_ne hab eq
  rcases Int.lt_or_eq_of_le mono with less | level
  · -- a power of two lies from `a` to `b`
    have b_big : ((2 ^ 23 : Nat) : Rat) * pow2 (quantum b) ≤ b := by
      rcases b_low with h | h
      · omega
      · exact h
    have n_big : 2 ^ 23 ≤ n := by omega
    have step : pow2 (quantum a) * 2 ≤ pow2 (quantum b) := by
      rw [← pow2_succ]; exact pow2_le_pow2 (by omega)
    have pa := pow2_pos (quantum a)
    have pb := pow2_pos (quantum b)
    have ha2 := pow2_half (quantum a)
    have hb2 := pow2_half (quantum b)
    have c23 : ((2 ^ 23 : Nat) : Rat) = 8388608 := rfl
    have c24 : ((2 ^ 24 : Nat) : Rat) = 16777216 := rfl
    rw [c23] at b_big
    rw [c24] at a_top
    by_cases full : m = 2 ^ 24
    · by_cases bare : n = 2 ^ 23
      · by_cases next : quantum b = quantum a + 1
        · rw [va, vb, full, bare, next, pow2_succ, c23, c24]; grind
        · exfalso
          have far : pow2 (quantum a) * 2 * 2 ≤ pow2 (quantum b) := by
            rw [← pow2_succ, ← pow2_succ]; exact pow2_le_pow2 (by omega)
          have t := halfway_of (2 ^ 23) (quantum a + 1) (by decide) (by omega) (Or.inl (Nat.le_refl _))
          rw [show quantum a + 1 - 1 = quantum a by omega, c23] at t
          exact none _ t (by grind) (by grind)
      · exfalso
        have t := halfway_of (n - 1) (quantum b) (by omega) qb_low (Or.inl (by omega))
        have cast : ((n - 1 : Nat) : Rat) = (n : Rat) - 1 := by
          have : n = (n - 1) + 1 := by omega
          have h : (n : Rat) = ((n - 1 + 1 : Nat) : Rat) := by rw [← this]
          rw [Rat.natCast_add] at h
          have : ((1 : Nat) : Rat) = 1 := rfl
          grind
        rw [cast] at t
        have n_cast : (8388609 : Rat) ≤ (n : Rat) := cast_le (show 8388609 ≤ n by omega)
        have grow := scale_le n_cast (pow2_pos (quantum b - 1))
        exact none _ t (by grind) (by grind)
    · exfalso
      have t := halfway_of m (quantum a) (by omega) qa_low m_norm
      have m_cast : (m : Rat) ≤ (16777215 : Rat) := cast_le (show m ≤ 16777215 by omega)
      have grow := scale_le m_cast (pow2_pos (quantum a - 1))
      exact none _ t a_hi (by grind)
  · -- one power for the two
    rw [← level] at vb b_lo n_norm
    have pos := pow2_pos (quantum a - 1)
    have m_n : m ≤ n := by
      apply Classical.byContradiction
      intro h
      have c : (n : Rat) + 1 ≤ (m : Rat) := by
        have := cast_le (show n + 1 ≤ m by omega)
        rw [Rat.natCast_add] at this
        exact this
      obtain ⟨m', va', _, a_lo, _⟩ := facts a ha
      obtain ⟨n', vb', _, _, b_hi, _⟩ := facts b hb
      have ne := pow2_ne_zero (quantum a)
      rw [← level] at vb' b_hi
      have e1 : (m' : Rat) = m := by grind
      have e2 : (n' : Rat) = n := by grind
      rw [e1] at a_lo
      rw [e2] at b_hi
      have grow := scale_le c pos
      grind
    rcases Nat.lt_or_eq_of_le m_n with h | h
    · exfalso
      have t := halfway_of m (quantum a) (by omega) qa_low m_norm
      have c : (m : Rat) + 1 ≤ (n : Rat) := by
        have := cast_le (show m + 1 ≤ n by omega)
        rw [Rat.natCast_add] at this
        exact this
      have grow := scale_le c pos
      exact none _ t a_hi (by grind)
    · rw [va, vb, h]

/-- One value has one significand and one power, where each is in the range of a float. -/
theorem parts_unique (m n : Nat) (e f : Int) (hm : m < 2 ^ 24) (hn : n < 2 ^ 24) (he : -149 ≤ e) (hf : -149 ≤ f)
    (nm : 2 ^ 23 ≤ m ∨ e = -149) (nn : 2 ^ 23 ≤ n ∨ f = -149) (h : (m : Rat) * pow2 e = (n : Rat) * pow2 f) :
    m = n ∧ e = f := by
  have less (m n : Nat) (e f : Int) (hm : m < 2 ^ 24) (he : -149 ≤ e) (nn : 2 ^ 23 ≤ n ∨ f = -149)
      (h : (m : Rat) * pow2 e = (n : Rat) * pow2 f) : ¬ e < f := by
    intro lt
    have n_big : 2 ^ 23 ≤ n := by omega
    have step : pow2 e * 2 ≤ pow2 f := by rw [← pow2_succ]; exact pow2_le_pow2 (by omega)
    have c1 : (m : Rat) < 16777216 := cast_lt (show m < 16777216 by omega)
    have c2 : (8388608 : Rat) ≤ (n : Rat) := cast_le (show 8388608 ≤ n by omega)
    have g1 := scale_lt c1 (pow2_pos e)
    have g2 := scale_le c2 (pow2_pos f)
    grind
  have level : e = f := by
    have := less m n e f hm he nn h
    have := less n m f e hn hf nm h.symm
    omega
  subst level
  refine ⟨?_, rfl⟩
  have ne := pow2_ne_zero e
  have : (m : Rat) = (n : Rat) := by grind
  exact Rat.natCast_inj.mp this

/-- Two rationals with no halfway point from one to the other have one nearest float: one significand, one power. -/
theorem same (a b : Rat) (ha : 0 < a) (hab : a ≤ b) (none : ∀ t, Halfway t → a ≤ t → ¬ t ≤ b) :
    binary32.roundMagnitude a = binary32.roundMagnitude b := by
  have hb : 0 < b := rat_lt_of_lt_of_le ha hab
  obtain ⟨_, _, _, _, _, a1, a2, a3, _⟩ := roundMagnitude_near a ha
  obtain ⟨_, _, _, _, _, b1, b2, b3, _⟩ := roundMagnitude_near b hb
  have h := parts_unique _ _ _ _ a1 b1 a2 b2 a3 b3 (same_value a b ha hab none)
  exact Prod.ext h.1 h.2

/-- Each halfway point is a double. -/
theorem halfway_double (t : Rat) (h : Halfway t) : Double t := by
  obtain ⟨k, f, rfl, hk, hf, _⟩ := h
  exact ⟨2 * k + 1, f - 1, rfl, by omega, by omega⟩

/-- The bits of the significand of a double below the last bit of a float of its size: `below` of the C. -/
def below (two : Int) : Int := if two + 29 < -149 then -149 - two else 29

/-- A significand and a power of two, shifted by whole bits. -/
theorem shift_value (n j : Nat) (e : Int) : ((n * 2 ^ j : Nat) : Rat) * pow2 e = (n : Rat) * pow2 (e + j) := by
  rw [pow2_add, pow2_natCast, Rat.natCast_mul]
  grind

/-- Two significands at two powers with one value differ by whole bits. -/
theorem value_shift (m n j : Nat) (e : Int) (h : (m : Rat) * pow2 e = (n : Rat) * pow2 (e + j)) : m = n * 2 ^ j := by
  rw [← shift_value] at h
  have ne := pow2_ne_zero e
  have : (m : Rat) = ((n * 2 ^ j : Nat) : Rat) := by grind
  exact Rat.natCast_inj.mp this

/-- The test of the C. The low `below` bits of the significand are a one and then zeros exactly where the double is
halfway between two floats. -/
theorem halfway_iff (m : Nat) (two : Int) (hm : m < 2 ^ 53) (low : -1074 ≤ two) (norm : 2 ^ 52 ≤ m ∨ two = -1074) :
    Halfway ((m : Rat) * pow2 two) ↔
      (below two ≤ 53 ∧ m % 2 ^ (below two).toNat = 2 ^ ((below two).toNat - 1)) := by
  have b_low : 29 ≤ below two := by unfold below; split <;> omega
  obtain ⟨b, hb⟩ : ∃ b : Nat, (b : Int) = below two := ⟨(below two).toNat, by omega⟩
  rw [← hb, Int.toNat_natCast]
  constructor
  · rintro ⟨k, f, val, hk, hf, kn⟩
    -- the power of the halfway point is not below that of the double
    have up : two ≤ f - 1 := by
      apply Classical.byContradiction
      intro h
      obtain ⟨j, hj⟩ : ∃ j : Nat, (j : Int) = two - (f - 1) := ⟨(two - (f - 1)).toNat, by omega⟩
      have e : two = f - 1 + j := by omega
      rw [e] at val
      have h2 := value_shift _ _ _ _ val.symm
      have : 0 < 2 ^ j := Nat.two_pow_pos j
      have : m * 1 ≤ m * 2 ^ j := Nat.mul_le_mul_left m (by omega)
      omega
    obtain ⟨j, hj⟩ : ∃ j : Nat, (j : Int) = f - 1 - two := ⟨(f - 1 - two).toNat, by omega⟩
    have e : f - 1 = two + j := by omega
    rw [e] at val
    have hmk := value_shift _ _ _ _ val
    have j_fits : j + 1 = b := by
      have j_low : 28 ≤ j := by
        apply Classical.byContradiction
        intro h
        have : 2 ^ j ≤ 2 ^ 27 := Nat.pow_le_pow_right (by decide) (by omega)
        have : (2 * k + 1) * 2 ^ j ≤ (2 * k + 1) * 2 ^ 27 := Nat.mul_le_mul_left _ this
        omega
      rcases kn with kn | kn
      · have j_high : j ≤ 28 := by
          apply Classical.byContradiction
          intro h
          have : 2 ^ 29 ≤ 2 ^ j := Nat.pow_le_pow_right (by decide) (by omega)
          have : (2 * k + 1) * 2 ^ 29 ≤ (2 * k + 1) * 2 ^ j := Nat.mul_le_mul_left _ this
          omega
        unfold below at hb
        split at hb <;> omega
      · unfold below at hb
        split at hb <;> omega
    subst j_fits
    have pos : 0 < 2 ^ j := Nat.two_pow_pos j
    refine ⟨?_, ?_⟩
    · have : 2 ^ j < 2 ^ 53 := by
        have : 1 * 2 ^ j ≤ (2 * k + 1) * 2 ^ j := Nat.mul_le_mul_right _ (by omega)
        omega
      have := (Nat.pow_lt_pow_iff_right (show 1 < 2 by decide)).mp this
      omega
    · have split_up : m = 2 ^ (j + 1) * k + 2 ^ j := by rw [hmk, Nat.pow_succ]; grind
      rw [split_up, Nat.mul_add_mod, Nat.add_sub_cancel]
      exact Nat.mod_eq_of_lt (by rw [Nat.pow_succ]; omega)
  · rintro ⟨b_high, test⟩
    obtain ⟨j, hj⟩ : ∃ j : Nat, b = j + 1 := ⟨b - 1, by omega⟩
    subst hj
    rw [Nat.add_sub_cancel] at test
    have whole := Nat.div_add_mod m (2 ^ (j + 1))
    rw [test] at whole
    generalize hk : m / 2 ^ (j + 1) = k at whole
    have odd : m = (2 * k + 1) * 2 ^ j := by rw [← whole, Nat.pow_succ]; grind
    have k_high : 2 * k + 1 < 2 ^ 25 := by
      apply Classical.byContradiction
      intro h
      have : 2 ^ 28 ≤ 2 ^ j := Nat.pow_le_pow_right (by decide) (by omega)
      have : 2 ^ 25 * 2 ^ 28 ≤ (2 * k + 1) * 2 ^ j := Nat.mul_le_mul (by omega) this
      omega
    refine ⟨k, two + (j + 1), ?_, by omega, ?_, ?_⟩
    · rw [odd, shift_value, show two + ((j : Int) + 1) - 1 = two + j by omega]
    · unfold below at hb
      split at hb <;> omega
    · by_cases deep : two + 29 < -149
      · right
        unfold below at hb
        rw [ite_eq_left deep] at hb
        omega
      · left
        unfold below at hb
        rw [ite_eq_right deep] at hb
        have hj28 : j = 28 := by omega
        subst hj28
        omega

/-- An odd significand at a normal double's size, or at the least power, is not halfway. -/
theorem odd_not_halfway (n : Nat) (u : Int) (odd : n % 2 = 1) (norm : 2 ^ 52 ≤ n ∨ u = -1074) :
    ¬ Halfway ((n : Rat) * pow2 u) := by
  rintro ⟨k, f, val, hk, hf, _⟩
  rcases Int.lt_trichotomy u (f - 1) with h | h | h
  · obtain ⟨j, hj⟩ : ∃ j : Nat, ((j + 1 : Nat) : Int) = f - 1 - u := ⟨(f - 1 - u).toNat - 1, by omega⟩
    rw [show f - 1 = u + ((j + 1 : Nat) : Int) by omega] at val
    have := value_shift _ _ _ _ val
    rw [Nat.pow_succ, ← Nat.mul_assoc] at this
    omega
  · rw [h] at val
    have := value_shift n (2 * k + 1) 0 (f - 1) (by simpa using val)
    omega
  · obtain ⟨j, hj⟩ : ∃ j : Nat, ((j + 1 : Nat) : Int) = u - (f - 1) := ⟨(u - (f - 1)).toNat - 1, by omega⟩
    rw [show u = f - 1 + ((j + 1 : Nat) : Int) by omega] at val
    have := value_shift _ _ _ _ val.symm
    rw [Nat.pow_succ, ← Nat.mul_assoc] at this
    omega

/-- A double at a power at or above `e` is a whole multiple of `2 ^ e`. A double at a lower power lies below
`2 ^ 52 * 2 ^ e`. -/
theorem double_grid (v : Rat) (hv : Double v) (e : Int) :
    (∃ n : Nat, v = (n : Rat) * pow2 e) ∨ (v < ((2 ^ 52 : Nat) : Rat) * pow2 e ∧ -1074 < e) := by
  obtain ⟨m, f, rfl, hm, hf⟩ := hv
  by_cases h : e ≤ f
  · left
    obtain ⟨j, hj⟩ : ∃ j : Nat, (j : Int) = f - e := ⟨(f - e).toNat, by omega⟩
    exact ⟨m * 2 ^ j, by rw [shift_value, show e + (j : Int) = f by omega]⟩
  · right
    refine ⟨?_, by omega⟩
    have step : pow2 f * 2 ≤ pow2 e := by rw [← pow2_succ]; exact pow2_le_pow2 (by omega)
    have c : (m : Rat) < 9007199254740992 := cast_lt (show m < 9007199254740992 by omega)
    have g := scale_lt c (pow2_pos f)
    have c52 : ((2 ^ 52 : Nat) : Rat) = 4503599627370496 := rfl
    rw [c52]
    grind

theorem multiple_lt {a b : Nat} {e : Int} (h : (a : Rat) * pow2 e < (b : Rat) * pow2 e) : a < b := by
  apply Classical.byContradiction
  intro n
  exact Rat.not_lt.mpr (scale_le (cast_le (show b ≤ a by omega)) (pow2_pos e)) h

/-- One added to the significand is the next double up. -/
theorem above_next (m : Nat) (two : Int) (norm : 2 ^ 52 ≤ m ∨ two = -1074) (v : Rat) (hv : Double v)
    (h : (m : Rat) * pow2 two < v) : ((m + 1 : Nat) : Rat) * pow2 two ≤ v := by
  rcases double_grid v hv two with ⟨n, rfl⟩ | ⟨small, deep⟩
  · exact scale_le (cast_le (multiple_lt h)) (pow2_pos two)
  · exfalso
    have := scale_le (cast_le (show 2 ^ 52 ≤ m by omega)) (pow2_pos two)
    exact Rat.not_lt.mpr this (rat_lt_of_lt_of_le h (Rat.le_of_lt small))

/-- One taken from the significand is the next double down, where the significand stays normal or the power is the
least. -/
theorem below_next (m : Nat) (two : Int) (norm : 2 ^ 52 < m ∨ (two = -1074 ∧ 0 < m)) (v : Rat) (hv : Double v)
    (h : v < (m : Rat) * pow2 two) : v ≤ ((m - 1 : Nat) : Rat) * pow2 two := by
  rcases double_grid v hv two with ⟨n, rfl⟩ | ⟨small, deep⟩
  · exact scale_le (cast_le (by have := multiple_lt h; omega)) (pow2_pos two)
  · have := scale_le (cast_le (show 2 ^ 52 ≤ m - 1 by omega)) (pow2_pos two)
    exact Rat.le_trans (Rat.le_of_lt small) this

/-- One taken from the pattern of the least significand of a power gives the greatest one of the power below. It is the
next double down. -/
theorem below_next_edge (two : Int) (v : Rat) (hv : Double v)
    (h : v < ((2 ^ 52 : Nat) : Rat) * pow2 two) : v ≤ ((2 ^ 53 - 1 : Nat) : Rat) * pow2 (two - 1) := by
  have whole : ((2 ^ 52 : Nat) : Rat) * pow2 two = ((2 ^ 53 : Nat) : Rat) * pow2 (two - 1) := by
    have c52 : ((2 ^ 52 : Nat) : Rat) = 4503599627370496 := rfl
    have c53 : ((2 ^ 53 : Nat) : Rat) = 9007199254740992 := rfl
    rw [pow2_half two, c52, c53]
    grind
  rw [whole] at h
  rcases double_grid v hv (two - 1) with ⟨n, rfl⟩ | ⟨small, _⟩
  · exact scale_le (cast_le (by have := multiple_lt h; omega)) (pow2_pos _)
  · exact Rat.le_trans (Rat.le_of_lt small) (scale_le (cast_le (by decide)) (pow2_pos _))

/-- Off each halfway point, the C narrows the double, and the float is the one nearest the text. -/
theorem off_point (q d : Rat) (hq : 0 < q) (hd : 0 < d) (near : NearestDouble q d) (off : ¬ Halfway d) :
    binary32.roundMagnitude d = binary32.roundMagnitude q := by
  obtain ⟨_, up, down⟩ := near
  rcases (Rat.le_total : q ≤ d ∨ d ≤ q) with h | h
  · refine (same q d hq h (fun t ht ht1 ht2 => off ?_)).symm
    rwa [Rat.le_antisymm (up t (halfway_double t ht) ht1) ht2]
  · refine same d q hd h (fun t ht ht1 ht2 => off ?_)
    rwa [Rat.le_antisymm ht1 (down t (halfway_double t ht) ht2)]

/-- On a halfway point that the text equals, the narrow takes the tie to even of the text. -/
theorem on_point (q d : Rat) (h : q = d) : binary32.roundMagnitude d = binary32.roundMagnitude q := by rw [h]

/-- On a halfway point with the text above it, the C narrows the next double up, and the float is the one nearest the
text. -/
theorem above_point (q d s : Rat) (hd : 0 < d) (near : NearestDouble q d) (side : d < q) (ds : d < s)
    (hs : Double s) (next : ∀ v, Double v → d < v → s ≤ v) (off : ¬ Halfway s) :
    binary32.roundMagnitude s = binary32.roundMagnitude q := by
  obtain ⟨_, _, down⟩ := near
  have qs : q ≤ s := by
    rcases (Rat.le_total : q ≤ s ∨ s ≤ q) with h | h
    · exact h
    · exact absurd (down s hs h) (Rat.not_le.mpr ds)
  refine (same q s (rat_lt_of_lt_of_le hd (Rat.le_of_lt side)) qs (fun t ht ht1 ht2 => off ?_)).symm
  rwa [Rat.le_antisymm (next t (halfway_double t ht) (rat_lt_of_lt_of_le side ht1)) ht2]

/-- On a halfway point with the text below it, the C narrows the next double down, and the float is the one nearest the
text. -/
theorem below_point (q d s : Rat) (hq0 : 0 < s) (near : NearestDouble q d) (side : q < d) (sd : s < d)
    (hs : Double s) (next : ∀ v, Double v → v < d → v ≤ s) (off : ¬ Halfway s) :
    binary32.roundMagnitude s = binary32.roundMagnitude q := by
  obtain ⟨_, up, _⟩ := near
  have sq : s ≤ q := by
    rcases (Rat.le_total : s ≤ q ∨ q ≤ s) with h | h
    · exact h
    · exact absurd (up s hs h) (Rat.not_le.mpr sd)
  refine same s q hq0 sq (fun t ht ht1 ht2 => off ?_)
  rwa [Rat.le_antisymm ht1 (next t (halfway_double t ht) (rat_lt_of_le_of_lt ht2 side))]

/-- The C, whole. `d` is the double `m * 2 ^ two` nearest the text `q`. Where the low bits of `m` name no halfway point,
the C narrows `d`. Else it narrows `d` where the text equals it, the next double up where the text lies above, and the
next one down where the text lies below. The float is the one nearest `q` in each case. -/
theorem to_float (q : Rat) (m : Nat) (two : Int) (hq : 0 < q) (m0 : 0 < m) (hm : m < 2 ^ 53) (low : -1074 ≤ two)
    (norm : 2 ^ 52 ≤ m ∨ two = -1074) (near : NearestDouble q ((m : Rat) * pow2 two)) :
    let halfway := below two ≤ 53 ∧ m % 2 ^ (below two).toNat = 2 ^ ((below two).toNat - 1)
    let d := (m : Rat) * pow2 two
    let up := ((m + 1 : Nat) : Rat) * pow2 two
    let down := if m = 2 ^ 52 ∧ -1074 < two then ((2 ^ 53 - 1 : Nat) : Rat) * pow2 (two - 1)
      else ((m - 1 : Nat) : Rat) * pow2 two
    (¬ halfway → binary32.roundMagnitude d = binary32.roundMagnitude q) ∧
      (halfway → q = d → binary32.roundMagnitude d = binary32.roundMagnitude q) ∧
      (halfway → d < q → binary32.roundMagnitude up = binary32.roundMagnitude q) ∧
      (halfway → q < d → binary32.roundMagnitude down = binary32.roundMagnitude q) := by
  intro halfway d up down
  have test := halfway_iff m two hm low norm
  have pos := pow2_pos two
  have d_pos : 0 < d := Rat.mul_pos (Rat.natCast_pos.mpr m0) pos
  have even (h : halfway) : m % 2 = 0 ∧ 2 ≤ m := by
    have b_low : 29 ≤ below two := by unfold below; split <;> omega
    obtain ⟨j, hj⟩ : ∃ j : Nat, (below two).toNat = j + 1 + 1 := ⟨(below two).toNat - 2, by omega⟩
    have h2 := h.2
    rw [hj, Nat.add_sub_cancel] at h2
    have whole := Nat.div_add_mod m (2 ^ (j + 1 + 1))
    rw [h2, Nat.pow_succ, Nat.pow_succ] at whole
    have : 0 < 2 ^ j := Nat.two_pow_pos j
    have e : m = 2 * (2 ^ j * 2 * (m / (2 ^ j * 2 * 2)) + 2 ^ j) := by
      calc m = 2 ^ j * 2 * 2 * (m / (2 ^ j * 2 * 2)) + 2 ^ j * 2 := whole.symm
        _ = _ := by grind
    omega
  refine ⟨fun h => off_point q d hq d_pos near (fun t => h (test.mp t)), fun _ h => on_point q d h, ?_, ?_⟩
  · intro h side
    have ev := even h
    refine above_point q d up d_pos near side ?_ ?_ (fun v hv lt => above_next m two norm v hv lt)
      (odd_not_halfway (m + 1) two (by omega) (by omega))
    · exact scale_lt (cast_lt (by omega)) pos
    · exact ⟨m + 1, two, rfl, by omega, low⟩
  · intro h side
    have ev := even h
    by_cases edge : m = 2 ^ 52 ∧ -1074 < two
    · have e : down = ((2 ^ 53 - 1 : Nat) : Rat) * pow2 (two - 1) := ite_eq_left edge
      rw [e]
      have p1 := pow2_pos (two - 1)
      refine below_point q d _ (Rat.mul_pos (Rat.natCast_pos.mpr (by decide)) p1) near side ?_
        ⟨_, _, rfl, by decide, by omega⟩ ?_ (odd_not_halfway _ _ (by decide) (Or.inl (by decide)))
      · show _ < (m : Rat) * pow2 two
        have c52 : ((2 ^ 52 : Nat) : Rat) = 4503599627370496 := rfl
        have c53 : ((2 ^ 53 - 1 : Nat) : Rat) = 9007199254740991 := rfl
        rw [edge.1, pow2_half two, c52, c53]
        grind
      · intro v hv lt
        refine below_next_edge two v hv ?_
        rw [← edge.1]
        exact lt
    · have e : down = ((m - 1 : Nat) : Rat) * pow2 two := ite_eq_right edge
      rw [e]
      refine below_point q d _ (Rat.mul_pos (Rat.natCast_pos.mpr (by omega)) pos) near side ?_
        ⟨_, _, rfl, by omega, low⟩ (fun v hv lt => below_next m two (by omega) v hv lt)
        (odd_not_halfway (m - 1) two (by omega) (by omega))
      exact scale_lt (cast_lt (by omega)) pos

/-- A rational below half of the least float gives the float 0. -/
theorem tiny (q : Rat) (hq : 0 < q) (small : q < pow2 (-150)) : nearest q = 0 := by
  obtain ⟨m, val, _, lo, _, ql, norm, _, big⟩ := facts q hq
  have level : quantum q = -149 := by
    have := pow2_lt_iff.mp (rat_lt_of_le_of_lt (floorLog2_bounds q hq).1 small)
    unfold quantum
    omega
  rw [level] at lo val
  rw [show (-149 : Int) - 1 = -150 by decide] at lo
  have m0 : m = 0 := by
    apply Classical.byContradiction
    intro h
    have c : (1 : Rat) ≤ (m : Rat) := cast_le (show 1 ≤ m by omega)
    have g := scale_le c (pow2_pos (-150))
    grind
  rw [val, m0]
  exact Rat.zero_mul _

end Linea.Narrow
