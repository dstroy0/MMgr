import Std.Tactic.BVDecide

/-!
# MemoriaAnularis, the lock words of the loculi

`memoria_anularis.c` gives loculus `i` one bit of one lock word. This file writes the functions of the C on words of
`W` bits and proves what each one names. `N` is `MMGR_RING_LOCULI`, and the build holds `N` to two words.

* `wordOf` is `ring_loculus_word`, `bitOf` is `ring_loculus_bit`, and `allOf` is `ring_loculus_all`.

* `bitOf_bit` and `allOf_bit` give each bit of the two masks. `same_loculus`: two loculi with one word and one place in
  it are one loculus.

* `trail` is `ring_trail`, the count of the zero bits below the lowest bit. `trail_16`, `trail_32` and `trail_64`
  prove that it gives the place of the lowest bit, for each word width of the library.
-/

namespace MemoriaAnularis

/-- `ring_loculus_word`: the lock word of loculus `i`. An index that names no loculus gives word 0. -/
def wordOf (W N i : Nat) : Nat := if W ≤ i ∧ i < N then 1 else 0

/-- `ring_loculus_bit`: the bit of loculus `i` in its lock word, or no bit where `i` names no loculus. -/
def bitOf (W N i : Nat) : BitVec W := if i < N then BitVec.twoPow W (i % W) else 0

/-- `RING_LOW_MASK`: the lowest `c` bits. A shift by the width has no meaning in C, so a full word is its own case. -/
def lowMask (W c : Nat) : BitVec W := if W ≤ c then BitVec.allOnes W else (1#W <<< c) - 1#W

/-- `ring_loculus_all`: the loculi that lock word `w` has. -/
def allOf (W N w : Nat) : BitVec W := lowMask W (N - w * W)

/-- The mask `index & (EMBED_WORD_BITS - 1)` of the C is the remainder, because the width is a power of two. -/
theorem place_is_mod (i k : Nat) : i &&& (2 ^ k - 1) = i % 2 ^ k := Nat.and_two_pow_sub_one_eq_mod i k

theorem lowMask_bit (W c k : Nat) : (lowMask W c).getLsbD k = decide (k < c ∧ k < W) := by
  unfold lowMask
  split
  · rename_i h
    rw [BitVec.getLsbD_allOnes]
    by_cases hk : k < W <;> simp [hk] <;> omega
  · rename_i h
    have hc : c < W := by omega
    have e : (1#W <<< c) - 1#W = BitVec.ofNat W (2 ^ c - 1) := by
      have hp : 2 ^ c < 2 ^ W := Nat.pow_lt_pow_right (by decide) hc
      have hq : 0 < 2 ^ c := Nat.two_pow_pos c
      have h1 : 1 < 2 ^ W := Nat.one_lt_two_pow (by omega)
      apply BitVec.eq_of_toNat_eq
      rw [BitVec.toNat_sub, BitVec.toNat_shiftLeft, BitVec.toNat_ofNat, BitVec.toNat_ofNat, Nat.mod_eq_of_lt h1,
        Nat.shiftLeft_eq, Nat.one_mul, Nat.mod_eq_of_lt hp, Nat.mod_eq_of_lt (by omega : 2 ^ c - 1 < 2 ^ W)]
      have : 2 ^ W - 1 + 2 ^ c = (2 ^ c - 1) + 2 ^ W := by omega
      rw [this, Nat.add_mod_right, Nat.mod_eq_of_lt (by omega)]
    rw [e, BitVec.getLsbD_ofNat, Nat.testBit_two_pow_sub_one]
    by_cases h1 : k < W <;> by_cases h2 : k < c <;> simp [h1, h2]

theorem allOf_bit (W N w k : Nat) (hk : k < W) : (allOf W N w).getLsbD k = decide (w * W + k < N) := by
  rw [allOf, lowMask_bit]
  by_cases h : w * W + k < N
  · simp [h, hk]; omega
  · simp [h]; omega

theorem bitOf_bit (W N i k : Nat) (hW : 0 < W) (hi : i < N) : (bitOf W N i).getLsbD k = decide (k = i % W) := by
  have hm : i % W < W := Nat.mod_lt _ hW
  simp only [bitOf, hi, ite_true, BitVec.getLsbD_twoPow]
  by_cases h : k = i % W
  · subst h; simp [hm]
  · have h' : ¬ i % W = k := fun e => h e.symm
    simp [h, h']

/-- A loculus of a build with at most two words has its bit in word `i / W`. -/
theorem wordOf_div (W N i : Nat) (hW : 0 < W) (hN : N ≤ 2 * W) (hi : i < N) : wordOf W N i = i / W := by
  unfold wordOf
  split
  · rename_i h
    have : i / W = 1 := by
      rw [Nat.div_eq_iff hW]; omega
    omega
  · rename_i h
    have : i < W := by omega
    rw [Nat.div_eq_of_lt this]

/-- The lock word and the place inside it name one loculus. -/
theorem same_loculus (W i j : Nat) (hw : i / W = j / W) (hp : i % W = j % W) : i = j := by
  rw [← Nat.div_add_mod i W, ← Nat.div_add_mod j W, hw, hp]

/-- `k` is the place of the lowest bit of `m`. -/
structure Lowest {W : Nat} (m : BitVec W) (k : Nat) : Prop where
  inside : k < W
  on : m.getLsbD k = true
  least : ∀ j, j < k → m.getLsbD j = false

/-- `ring_trail` on 16 bits: the isolated bit less one, and the population count of it. -/
def trail16 (m : BitVec 16) : BitVec 16 :=
  let a := (m &&& (0 - m)) - 1
  let b := a - ((a >>> 1) &&& 0x5555)
  let c := (b &&& 0x3333) + ((b >>> 2) &&& 0x3333)
  let d := (c + (c >>> 4)) &&& 0x0F0F
  (d * 0x0101) >>> 8

/-- `ring_trail` on 32 bits. -/
def trail32 (m : BitVec 32) : BitVec 32 :=
  let a := (m &&& (0 - m)) - 1
  let b := a - ((a >>> 1) &&& 0x55555555)
  let c := (b &&& 0x33333333) + ((b >>> 2) &&& 0x33333333)
  let d := (c + (c >>> 4)) &&& 0x0F0F0F0F
  (d * 0x01010101) >>> 24

/-- `ring_trail` on 64 bits. -/
def trail64 (m : BitVec 64) : BitVec 64 :=
  let a := (m &&& (0 - m)) - 1
  let b := a - ((a >>> 1) &&& 0x5555555555555555)
  let c := (b &&& 0x3333333333333333) + ((b >>> 2) &&& 0x3333333333333333)
  let d := (c + (c >>> 4)) &&& 0x0F0F0F0F0F0F0F0F
  (d * 0x0101010101010101) >>> 56

/-- The constants of the C, a full word divided by 255, 3, 5 and 17, are the constants above. -/
theorem constants :
    (0xFFFF / 0xFF = 0x0101 ∧ 0xFFFF / 3 = 0x5555 ∧ 0xFFFF / 5 = 0x3333 ∧ 0xFFFF / 17 = 0x0F0F) ∧
    (0xFFFFFFFF / 0xFF = 0x01010101 ∧ 0xFFFFFFFF / 3 = 0x55555555 ∧ 0xFFFFFFFF / 5 = 0x33333333 ∧
      0xFFFFFFFF / 17 = 0x0F0F0F0F) ∧
    (0xFFFFFFFFFFFFFFFF / 0xFF = 0x0101010101010101 ∧ 0xFFFFFFFFFFFFFFFF / 3 = 0x5555555555555555 ∧
      0xFFFFFFFFFFFFFFFF / 5 = 0x3333333333333333 ∧ 0xFFFFFFFFFFFFFFFF / 17 = 0x0F0F0F0F0F0F0F0F) := by
  decide

/-- A word whose isolated lowest bit is the bit at `t`, with that bit on and none below it, has its lowest bit at
`t`. -/
theorem lowest_of_word {W : Nat} (m t : BitVec W) (hW : 0 < W) (hlt : t.toNat < W)
    (hon : (m >>> t) &&& 1#W = 1#W) (hleast : m &&& ((1#W <<< t) - 1#W) = 0) : Lowest m t.toNat := by
  constructor
  · exact hlt
  · have h := congrArg (fun b => b.getLsbD 0) hon
    simpa [BitVec.getLsbD_and, BitVec.ushiftRight_eq', BitVec.getLsbD_ushiftRight, hW] using h
  · intro j hj
    have h : (m &&& ((1#W <<< t) - 1#W)).getLsbD j = false := by rw [hleast]; simp
    have hmask : ((1#W <<< t) - 1#W).getLsbD j = true := by
      have e : (1#W <<< t) - 1#W = lowMask W t.toNat := by
        unfold lowMask
        rw [ite_eq_right (by omega), BitVec.shiftLeft_eq']
      rw [e, lowMask_bit]
      simp [hj]; omega
    rw [BitVec.getLsbD_and, hmask, Bool.and_true] at h
    exact h

theorem trail_16 (m : BitVec 16) (h : m ≠ 0) : Lowest m (trail16 m).toNat := by
  have hlt : trail16 m < 16 := by simp only [trail16]; bv_decide
  refine lowest_of_word m (trail16 m) (by decide) (by simpa [BitVec.lt_def] using hlt) ?_ ?_
  · simp only [trail16]; bv_decide
  · simp only [trail16]; bv_decide

theorem trail_32 (m : BitVec 32) (h : m ≠ 0) : Lowest m (trail32 m).toNat := by
  have hlt : trail32 m < 32 := by simp only [trail32]; bv_decide
  refine lowest_of_word m (trail32 m) (by decide) (by simpa [BitVec.lt_def] using hlt) ?_ ?_
  · simp only [trail32]; bv_decide
  · simp only [trail32]; bv_decide

theorem trail_64 (m : BitVec 64) (h : m ≠ 0) : Lowest m (trail64 m).toNat := by
  have hlt : trail64 m < 64 := by simp only [trail64]; bv_decide
  refine lowest_of_word m (trail64 m) (by decide) (by simpa [BitVec.lt_def] using hlt) ?_ ?_
  · simp only [trail64]; bv_decide
  · simp only [trail64]; bv_decide

end MemoriaAnularis
