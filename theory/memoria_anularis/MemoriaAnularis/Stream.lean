import MemoriaAnularis.Index

/-!
# MemoriaAnularis, the byte stream of a ring with one producer and one consumer

The state holds the buffer, and the head and the tail as the C stores them, below the capacity. The producer and the
consumer interleave in any order, one step at a time. A move of bytes is one step for each byte, at the place that
`ring_run` gives it (`address`).

* `put` loads the tail and tests the room. Then it writes each byte, and one store of the head shows them all.

* `read` loads the head and takes the bytes that are there, at most the count that the caller asks for. Then it copies
  each byte, and one store of the tail gives the room back. `read_byte` is `read` of one byte.

* `peek` copies bytes ahead of the tail and stores nothing, and `consume` moves the tail and copies nothing. The caller
  reads `available` first, as the header says, so the bytes that each one names are there.

`sent` lists each byte that a store of the head showed, and `taken` lists each byte that the tail passed. The theorems
hold in each state that the two sides can reach:

* `fifo`: the bytes that the consumer took are the first bytes that the producer sent, in order. So no byte is lost,
  and none comes twice.

* `peek_exact` and `read_exact`: the bytes that a copy collects are the bytes that the producer sent there, although
  the producer writes at the same time.

* `put_exact`: a put is refused exactly where its bytes do not fit in the capacity less one.

* `never_over`: the bytes in the ring are less than the capacity.
-/

namespace MemoriaAnularis.Stream

/-- The sizes: a capacity of `2 ^ c` bytes, and a `embed_word` of `B` bits that holds it. -/
structure Size where
  B : Nat
  c : Nat
  fits : c < B

def Size.cap (z : Size) : Nat := 2 ^ z.c

variable {α : Type}

/-- The producer: at rest, or in a put of `src` with `k` bytes written. -/
inductive Producer (α : Type) where
  | idle
  | fills (src : List α) (k : Nat)

/-- The consumer: at rest, or in a copy of `n` bytes from `o` ahead of the tail, with `dst` copied. `takes` tells a
read, which moves the tail at its end, from a peek. -/
inductive Consumer (α : Type) where
  | idle
  | copies (o n : Nat) (dst : List α) (takes : Bool)

structure State (α : Type) where
  buf : Nat → α
  head : Nat
  tail : Nat
  sent : List α
  taken : List α
  producer : Producer α
  consumer : Consumer α

/-- `ring_free`: the room for a put. -/
def room (z : Size) (hd tl : Nat) : Nat := z.cap - 1 - used z.B z.c hd tl

/-- The buffer with one byte written. -/
def store (f : Nat → α) (k : Nat) (v : α) : Nat → α := fun j => if j = k then v else f j

inductive Step (z : Size) : State α → State α → Prop where
  /-- The load of the tail in `put`, and the test of the room. -/
  | putTest {s} (src : List α) (h : s.producer = .idle) :
      Step z s { s with producer := if src.length > room z s.head s.tail then .idle else .fills src 0 }
  /-- The write of one byte of a put. -/
  | putByte {s} (src : List α) (k : Nat) (v : α) (h : s.producer = .fills src k) (hv : src[k]? = some v) :
      Step z s { s with buf := store s.buf (address z.cap s.head src.length k) v, producer := .fills src (k + 1) }
  /-- The store of the head at the end of a put. -/
  | putShow {s} (src : List α) (h : s.producer = .fills src src.length) :
      Step z s { s with head := wrap z.B z.c s.head src.length, sent := s.sent ++ src, producer := .idle }
  /-- The load of the head in `read`. -/
  | readTest {s} (wanted : Nat) (h : s.consumer = .idle) :
      Step z s { s with consumer := .copies 0 (min (used z.B z.c s.head s.tail) wanted) [] true }
  /-- The start of a peek at `o` bytes ahead of the tail. The caller found `o + n` bytes there. -/
  | peekStart {s} (o n : Nat) (h : s.consumer = .idle) (hn : o + n ≤ used z.B z.c s.head s.tail) :
      Step z s { s with consumer := .copies o n [] false }
  /-- The copy of one byte. -/
  | copyByte {s} (o n : Nat) (dst : List α) (t : Bool) (h : s.consumer = .copies o n dst t) (hlt : dst.length < n) :
      Step z s { s with
        consumer := .copies o n (dst ++ [s.buf (address z.cap (wrap z.B z.c s.tail o) n dst.length)]) t }
  /-- The store of the tail at the end of a read. -/
  | readShow {s} (o n : Nat) (dst : List α) (h : s.consumer = .copies o n dst true) (hn : dst.length = n) :
      Step z s { s with tail := wrap z.B z.c s.tail n, taken := s.taken ++ dst, consumer := .idle }
  /-- The end of a peek. -/
  | peekEnd {s} (o n : Nat) (dst : List α) (h : s.consumer = .copies o n dst false) :
      Step z s { s with consumer := .idle }
  /-- `consume` of `n` bytes that the caller found there. -/
  | consume {s} (n : Nat) (h : s.consumer = .idle) (hn : n ≤ used z.B z.c s.head s.tail) :
      Step z s { s with tail := wrap z.B z.c s.tail n,
                        taken := s.taken ++ (s.sent.drop s.taken.length).take n }

/-- `mmgr_anular_init`: the head and the tail at 0, over any bytes. -/
def start (buf : Nat → α) : State α := ⟨buf, 0, 0, [], [], .idle, .idle⟩

inductive Reach (z : Size) : State α → Prop where
  | start (buf : Nat → α) : Reach z (start buf)
  | step {s s'} : Reach z s → Step z s s' → Reach z s'

/-- What the producer knows: its bytes fit, and the ones written are in the buffer after the last byte sent. -/
def fillsOk (z : Size) (s : State α) : Prop :=
  match s.producer with
  | .idle => True
  | .fills src k => k ≤ src.length ∧ s.sent.length + src.length - s.taken.length < z.cap ∧
      ∀ j, j < k → some (s.buf ((s.sent.length + j) % z.cap)) = src[j]?

/-- What the consumer knows: its bytes are there, and the ones copied are the bytes sent. -/
def copiesOk (s : State α) : Prop :=
  match s.consumer with
  | .idle => True
  | .copies o n dst t => dst.length ≤ n ∧ s.taken.length + o + n ≤ s.sent.length ∧
      dst = (s.sent.drop (s.taken.length + o)).take dst.length ∧ (t = true → o = 0)

structure Inv (z : Size) (s : State α) : Prop where
  headIs : s.head = s.sent.length % z.cap
  tailIs : s.tail = s.taken.length % z.cap
  order : s.taken.length ≤ s.sent.length
  below : s.sent.length - s.taken.length < z.cap
  prefix_ : s.taken = s.sent.take s.taken.length
  live : ∀ i, s.taken.length ≤ i → i < s.sent.length → some (s.buf (i % z.cap)) = s.sent[i]?
  fills : fillsOk z s
  copies : copiesOk s

theorem cap_pos (z : Size) : 0 < z.cap := Nat.two_pow_pos _

theorem used_is {z : Size} {s : State α} (hs : Inv z s) :
    used z.B z.c s.head s.tail = s.sent.length - s.taken.length := by
  rw [hs.headIs, hs.tailIs]
  exact used_exact z.B z.c _ _ (Nat.le_of_lt z.fits) hs.order hs.below

theorem wrap_is (z : Size) (p n : Nat) : wrap z.B z.c (p % z.cap) n = (p + n) % z.cap :=
  wrap_exact z.B z.c p n (Nat.le_of_lt z.fits)

/-- The next bytes sent after a copy of `dst`, one byte longer. -/
theorem take_snoc (l : List α) (a k : Nat) (v : α) (h : l[a + k]? = some v) :
    (l.drop a).take (k + 1) = (l.drop a).take k ++ [v] := by
  rw [List.take_add_one, List.getElem?_drop, h]
  rfl

theorem inv_start (z : Size) (buf : Nat → α) : Inv z (start buf) := by
  constructor
  · simp [start]
  · simp [start]
  · exact Nat.le_refl _
  · exact cap_pos z
  · rfl
  · intro i _ h; cases h
  · trivial
  · trivial

/-- The tail moves past `n` bytes that are there. -/
theorem inv_tail {z : Size} {s : State α} (hs : Inv z s) (n : Nat) (hn : s.taken.length + n ≤ s.sent.length) :
    Inv z { s with tail := wrap z.B z.c s.tail n,
                   taken := s.taken ++ (s.sent.drop s.taken.length).take n, consumer := .idle } := by
  have hlen : (s.taken ++ (s.sent.drop s.taken.length).take n).length = s.taken.length + n := by
    rw [List.length_append, List.length_take, List.length_drop]; omega
  have hb := hs.below
  constructor
  · exact hs.headIs
  · show wrap z.B z.c s.tail n = _ % _
    rw [hlen, hs.tailIs, wrap_is]
  · show (s.taken ++ _).length ≤ _; rw [hlen]; exact hn
  · show s.sent.length - (s.taken ++ _).length < _; rw [hlen]; omega
  · show s.taken ++ _ = s.sent.take (s.taken ++ _).length
    rw [hlen, List.take_add, ← hs.prefix_]
  · intro i hi hlt
    exact hs.live i (by have : (s.taken ++ (s.sent.drop s.taken.length).take n).length ≤ i := hi; omega) hlt
  · have hf := hs.fills
    unfold fillsOk at hf ⊢
    show match s.producer with | .idle => True | .fills src k => _
    split
    · trivial
    · rename_i src k hp
      rw [hp] at hf
      refine ⟨hf.1, ?_, hf.2.2⟩
      show s.sent.length + src.length - (s.taken ++ _).length < _
      rw [hlen]; have := hf.2.1; omega
  · trivial

theorem inv_step {z : Size} {s s' : State α} (hs : Inv z s) (st : Step z s s') : Inv z s' := by
  have hcap := cap_pos z
  have hu := used_is hs
  have ho := hs.order
  have hb := hs.below
  cases st with
  | putTest src h =>
    refine ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, hs.live, ?_, hs.copies⟩
    unfold fillsOk
    show match (if src.length > room z s.head s.tail then Producer.idle else .fills src 0) with
      | .idle => True | .fills src k => _
    by_cases hr : src.length > room z s.head s.tail
    · rw [ite_eq_left hr]; trivial
    · rw [ite_eq_right hr]
      unfold room at hr
      rw [hu] at hr
      refine ⟨Nat.zero_le _, ?_, ?_⟩
      · show s.sent.length + src.length - s.taken.length < z.cap; omega
      · intro j hj; cases hj
  | putByte src k v h hv =>
    have hf := hs.fills
    unfold fillsOk at hf
    rw [h] at hf
    obtain ⟨hk, hfit, hdone⟩ := hf
    have hklt : k < src.length := (List.getElem?_eq_some_iff.mp hv).1
    have haddr : address z.cap s.head src.length k = (s.sent.length + k) % z.cap := by
      rw [address_exact _ _ _ _ (by rw [hs.headIs]; exact Nat.mod_lt _ hcap) (by omega) hklt, hs.headIs,
        Nat.mod_add_mod]
    refine ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, ?_, ?_, hs.copies⟩
    · intro i hi hlt
      have hlt' : i < s.sent.length := hlt
      show some (store s.buf _ v (i % z.cap)) = _
      have : i % z.cap ≠ (s.sent.length + k) % z.cap :=
        (apart z.cap (s.sent.length + k) i (by omega) (by have : s.taken.length ≤ i := hi; omega)).symm
      rw [haddr]
      unfold store
      rw [ite_eq_right this]
      exact hs.live i hi hlt
    · refine ⟨hklt, hfit, ?_⟩
      intro j hj
      show some (store s.buf _ v ((s.sent.length + j) % z.cap)) = _
      rw [haddr]
      unfold store
      by_cases e : j = k
      · subst e; rw [ite_eq_left rfl, hv]
      · have : (s.sent.length + j) % z.cap ≠ (s.sent.length + k) % z.cap :=
          (apart z.cap (s.sent.length + k) (s.sent.length + j) (by omega) (by omega)).symm
        rw [ite_eq_right this]
        exact hdone j (by omega)
  | putShow src h =>
    have hf := hs.fills
    unfold fillsOk at hf
    rw [h] at hf
    obtain ⟨_, hfit, hdone⟩ := hf
    have hlen : (s.sent ++ src).length = s.sent.length + src.length := List.length_append
    refine ⟨?_, hs.tailIs, ?_, ?_, ?_, ?_, trivial, ?_⟩
    · show wrap z.B z.c s.head src.length = _ % _
      rw [hlen, hs.headIs, wrap_is]
    · show s.taken.length ≤ (s.sent ++ src).length; omega
    · show (s.sent ++ src).length - s.taken.length < _; omega
    · show s.taken = (s.sent ++ src).take s.taken.length
      rw [List.take_append_of_le_length ho]; exact hs.prefix_
    · intro i hi hlt
      show some (s.buf (i % z.cap)) = (s.sent ++ src)[i]?
      by_cases hsi : i < s.sent.length
      · rw [List.getElem?_append_left hsi]; exact hs.live i hi hsi
      · have hlt' : i < (s.sent ++ src).length := hlt
        rw [List.getElem?_append_right (by omega)]
        have := hdone (i - s.sent.length) (by omega)
        rwa [show s.sent.length + (i - s.sent.length) = i by omega] at this
    · have hc := hs.copies
      unfold copiesOk at hc ⊢
      show match s.consumer with | .idle => True | .copies o n dst t => _
      split
      · trivial
      · rename_i o n dst t hcs
        rw [hcs] at hc
        obtain ⟨h1, h2, h3, h4⟩ := hc
        refine ⟨h1, ?_, ?_, h4⟩
        · show s.taken.length + o + n ≤ (s.sent ++ src).length; omega
        · show dst = ((s.sent ++ src).drop (s.taken.length + o)).take dst.length
          rw [List.drop_append_of_le_length (by omega), List.take_append_of_le_length
            (by rw [List.length_drop]; omega)]
          exact h3
  | readTest wanted h =>
    refine ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, hs.live, hs.fills, ?_⟩
    refine ⟨Nat.zero_le _, ?_, rfl, fun _ => rfl⟩
    show s.taken.length + 0 + min (used z.B z.c s.head s.tail) wanted ≤ s.sent.length
    rw [hu]; omega
  | peekStart o n h hn =>
    refine ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, hs.live, hs.fills, ?_⟩
    refine ⟨Nat.zero_le _, ?_, rfl, fun e => by cases e⟩
    show s.taken.length + o + n ≤ s.sent.length
    rw [hu] at hn; omega
  | copyByte o n dst t h hlt =>
    refine ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, hs.live, hs.fills, ?_⟩
    have hc := hs.copies
    unfold copiesOk at hc
    rw [h] at hc
    obtain ⟨h1, h2, h3, h4⟩ := hc
    have haddr : address z.cap (wrap z.B z.c s.tail o) n dst.length = (s.taken.length + o + dst.length) % z.cap := by
      rw [hs.tailIs, wrap_is, address_exact _ _ _ _ (Nat.mod_lt _ hcap) (by omega) hlt, Nat.mod_add_mod]
    have hbyte := hs.live (s.taken.length + o + dst.length) (by omega) (by omega)
    refine ⟨?_, h2, ?_, h4⟩
    · rw [List.length_append]; show dst.length + 1 ≤ n; omega
    · show dst ++ [_] = (s.sent.drop _).take (dst ++ [_]).length
      rw [List.length_append]
      show _ = List.take (dst.length + 1) _
      rw [haddr, take_snoc s.sent _ _ _ hbyte.symm, ← h3]
  | readShow o n dst h hn =>
    have hc := hs.copies
    unfold copiesOk at hc
    rw [h] at hc
    obtain ⟨_, h2, h3, h4⟩ := hc
    have ho0 := h4 rfl
    subst ho0
    rw [Nat.add_zero, hn] at h3
    rw [h3]
    exact inv_tail hs n (by omega)
  | peekEnd o n dst h =>
    exact ⟨hs.headIs, hs.tailIs, hs.order, hs.below, hs.prefix_, hs.live, hs.fills, trivial⟩
  | consume n h hn =>
    rw [hu] at hn
    have := inv_tail hs n (by omega)
    rw [← h] at this
    exact this

theorem inv_reach {z : Size} {s : State α} (h : Reach z s) : Inv z s := by
  induction h with
  | start buf => exact inv_start z buf
  | step _ st ih => exact inv_step ih st

/-- The bytes taken are the first bytes sent, in order. -/
theorem fifo {z : Size} {s : State α} (h : Reach z s) : s.taken = s.sent.take s.taken.length := (inv_reach h).prefix_

/-- The bytes in the ring are less than the capacity, and `available` gives their count. -/
theorem never_over {z : Size} {s : State α} (h : Reach z s) :
    s.sent.length - s.taken.length < z.cap ∧ used z.B z.c s.head s.tail = s.sent.length - s.taken.length :=
  ⟨(inv_reach h).below, used_is (inv_reach h)⟩

/-- A whole copy of a peek is the bytes sent at its place. -/
theorem peek_exact {z : Size} {s : State α} (h : Reach z s) (o n : Nat) (dst : List α) (t : Bool)
    (hc : s.consumer = .copies o n dst t) (hn : dst.length = n) :
    dst = (s.sent.drop (s.taken.length + o)).take n := by
  have := (inv_reach h).copies
  unfold copiesOk at this
  rw [hc] at this
  have h3 := this.2.2.1
  rwa [hn] at h3

/-- A whole copy of a read is the next bytes sent. -/
theorem read_exact {z : Size} {s : State α} (h : Reach z s) (o n : Nat) (dst : List α)
    (hc : s.consumer = .copies o n dst true) (hn : dst.length = n) :
    dst = (s.sent.drop s.taken.length).take n := by
  have hk := (inv_reach h).copies
  unfold copiesOk at hk
  rw [hc] at hk
  have ho := hk.2.2.2 rfl
  have := peek_exact h o n dst true hc hn
  rwa [ho, Nat.add_zero] at this

/-- A put is taken exactly where its bytes and the bytes in the ring are less than the capacity. -/
theorem put_exact {z : Size} {s : State α} (h : Reach z s) (src : List α) :
    ¬ src.length > room z s.head s.tail ↔ s.sent.length - s.taken.length + src.length < z.cap := by
  have hu := used_is (inv_reach h)
  have hb := (inv_reach h).below
  unfold room
  rw [hu]
  omega

end MemoriaAnularis.Stream
