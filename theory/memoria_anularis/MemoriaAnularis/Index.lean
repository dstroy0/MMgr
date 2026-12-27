/-!
# MemoriaAnularis, the index arithmetic of the ring

The C keeps an index of the ring in a `embed_word`, which has `B` bits. The head and the tail stay below the capacity, a
power of two, and the counters of the segments wrap at `2 ^ B`. This file proves that the arithmetic of the C on the
stored values is the arithmetic on the counts that never wrap.

* `used_exact`: `ring_used` gives the count of the bytes between the tail and the head.

* `inflight_exact`: the difference of the two segment counters gives the count of the segments in flight.

* `wrap_exact`: `MMGR_RING_WRAP` on an index and a count gives the stored value of the new count.

* `address_exact`: the two runs of a move reach the bytes at the wrapped index, one after the other.

* `apart`: two counts less than one lap apart have two places in the ring.
-/

namespace MemoriaAnularis

/-- The subtraction of two `embed_word` values of `B` bits. -/
def minus (B a b : Nat) : Nat := (a + 2 ^ B - b) % 2 ^ B

/-- `ring_used`: the bytes between the stored tail and the stored head, for a capacity of `2 ^ c`. -/
def used (B c hd tl : Nat) : Nat := minus B hd tl % 2 ^ c

/-- `MMGR_RING_WRAP(index + bytes, capacity)`, with the sum in a `embed_word`. -/
def wrap (B c at_ bytes : Nat) : Nat := (at_ + bytes) % 2 ^ B % 2 ^ c

theorem mod_mod_pow (x B c : Nat) (h : c ≤ B) : x % 2 ^ B % 2 ^ c = x % 2 ^ c :=
  Nat.mod_mod_of_dvd x (Nat.pow_dvd_pow 2 h)

/-- The difference of two values stored modulo `m`, taken modulo a multiple of `m`, is the difference of the counts. -/
theorem sub_stored (m k p q : Nat) (hm : 0 < m) (hk : 0 < k) (hle : q ≤ p) (hlt : p - q < m) :
    (p % m + k * m - q % m) % m = p - q := by
  have hq : q % m < m := Nat.mod_lt _ hm
  have hkm : m ≤ k * m := Nat.le_mul_of_pos_left m hk
  have h : ((p % m + k * m - q % m : Nat) : Int) % (m : Int) = ((p - q : Nat) : Int) % (m : Int) := by
    rw [Int.ofNat_sub (by omega), Int.ofNat_sub hle]
    push_cast
    rw [show ((p : Int) % m + k * m - q % m) = ((p : Int) % m - q % m) + k * m by omega, Int.add_mul_emod_self_right,
      ← Int.sub_emod]
  have h2 : (p % m + k * m - q % m) % m = (p - q) % m := by exact_mod_cast h
  rw [h2, Nat.mod_eq_of_lt hlt]

theorem used_exact (B c p q : Nat) (hc : c ≤ B) (hle : q ≤ p) (hlt : p - q < 2 ^ c) :
    used B c (p % 2 ^ c) (q % 2 ^ c) = p - q := by
  unfold used minus
  rw [mod_mod_pow _ B c hc]
  have e : 2 ^ B = 2 ^ (B - c) * 2 ^ c := by rw [← Nat.pow_add]; congr 1; omega
  rw [e]
  exact sub_stored (2 ^ c) (2 ^ (B - c)) p q (Nat.two_pow_pos c) (Nat.two_pow_pos _) hle hlt

theorem inflight_exact (B p q : Nat) (hle : q ≤ p) (hlt : p - q < 2 ^ B) :
    minus B (p % 2 ^ B) (q % 2 ^ B) = p - q := by
  unfold minus
  have := sub_stored (2 ^ B) 1 p q (Nat.two_pow_pos B) (by decide) hle hlt
  rwa [Nat.one_mul] at this

theorem wrap_exact (B c p n : Nat) (hc : c ≤ B) : wrap B c (p % 2 ^ c) n = (p + n) % 2 ^ c := by
  unfold wrap
  rw [mod_mod_pow _ B c hc, Nat.mod_add_mod]

/-- The place that byte `j` of a move reaches. `ring_run` gives the first run the bytes before the end of the buffer,
and the second run starts at the first byte of the buffer. -/
def address (cap offset bytes j : Nat) : Nat :=
  let before := if cap - offset < bytes then cap - offset else bytes
  if j < before then offset + j else j - before

theorem address_exact (cap offset bytes j : Nat) (ho : offset < cap) (hb : bytes ≤ cap) (hj : j < bytes) :
    address cap offset bytes j = (offset + j) % cap := by
  unfold address
  by_cases h : cap - offset < bytes
  · simp only [h, ite_true]
    by_cases h2 : j < cap - offset
    · rw [ite_eq_left h2, Nat.mod_eq_of_lt (by omega)]
    · rw [ite_eq_right h2, Nat.mod_eq_sub_mod (by omega), Nat.mod_eq_of_lt (by omega)]
      omega
  · simp only [h, ite_false, hj, ite_true]
    rw [Nat.mod_eq_of_lt (by omega)]

/-- Two counts that are less than one lap apart have two places. -/
theorem apart (m p q : Nat) (hlt : q < p) (hd : p - q < m) : p % m ≠ q % m := by
  intro e
  have hm : 0 < m := by omega
  have := sub_stored m 1 p q hm (by decide) (by omega) hd
  rw [e, Nat.one_mul, show q % m + m - q % m = m by omega, Nat.mod_self] at this
  omega

end MemoriaAnularis
