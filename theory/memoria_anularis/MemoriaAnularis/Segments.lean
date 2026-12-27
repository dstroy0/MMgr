import MemoriaAnularis.Index

/-!
# MemoriaAnularis, the segments of a ring with one producer and one consumer

The segment view passes whole segments by index. The state holds the content of each segment, and the two counters as
the C stores them, in a `embed_word` of `B` bits that wraps. The count of the segments is a power of two, `2 ^ c`, and the
`embed_word` holds it. The producer and the consumer interleave in any order, one step at a time.

* `seg_next` loads the release counter, and gives the producer a segment where fewer than `2 ^ c` are in flight. The
  producer fills it, and `seg_publish` stores the claim counter.

* `seg_front` loads the claim counter, and gives the consumer the oldest segment where one is in flight. The consumer
  reads it, and `seg_release` stores the release counter.

`sent` lists the content of each segment that was published, and `taken` lists what the consumer read from each one that
it released. A publish follows a `seg_next` that gave a segment, and a release follows a `seg_front` that gave one, as
the header asks. The theorems hold in each state that the two sides can reach, and past each wrap of the counters:

* `fifo`: the consumer reads the segments as the producer filled them, in order.

* `apart_segments`: the segment that the producer fills is not one in flight, and so not the one that the consumer
  reads.

* `inflight`: `seg_inflight` gives the count of the segments in flight, at most `2 ^ c`.

* `next_exact` and `front_exact`: `seg_next` refuses exactly where each segment is in flight, and `seg_front` refuses
  exactly where none is.
-/

namespace MemoriaAnularis.Segments

/-- The sizes: `2 ^ c` segments, and a `embed_word` of `B` bits that holds the count. -/
structure Size where
  B : Nat
  c : Nat
  fits : c < B

def Size.count (z : Size) : Nat := 2 ^ z.c

variable {α : Type}

/-- The producer: at rest, with segment `i` to fill, or with segment `i` filled with `v`. -/
inductive Producer (α : Type) where
  | idle
  | fills (i : Nat)
  | filled (i : Nat) (v : α)

/-- The consumer: at rest, with segment `i` to read, or with `v` read from it. -/
inductive Consumer (α : Type) where
  | idle
  | has (i : Nat)
  | read (i : Nat) (v : α)

structure State (α : Type) where
  content : Nat → α
  claimed : Nat
  released : Nat
  sent : List α
  taken : List α
  producer : Producer α
  consumer : Consumer α

def store (f : Nat → α) (k : Nat) (v : α) : Nat → α := fun j => if j = k then v else f j

/-- `ring_bump`: the counter plus one, in a `embed_word`. -/
def bump (B counter : Nat) : Nat := (counter + 1) % 2 ^ B

inductive Step (z : Size) : State α → State α → Prop where
  /-- `seg_next`: the load of the release counter, the test, and `claimed & (count - 1)`. -/
  | next {s} (h : s.producer = .idle) :
      Step z s { s with producer := (if minus z.B s.claimed s.released < z.count then .fills (s.claimed % z.count)
                                     else .idle) }
  /-- The producer fills the segment, once or again. -/
  | fill {s} (i : Nat) (v : α) (h : s.producer = .fills i ∨ ∃ w, s.producer = .filled i w) :
      Step z s { s with content := store s.content i v, producer := .filled i v }
  /-- `seg_publish`. -/
  | publish {s} (i : Nat) (v : α) (h : s.producer = .filled i v) :
      Step z s { s with claimed := bump z.B s.claimed, sent := s.sent ++ [v], producer := .idle }
  /-- `seg_front`: the load of the claim counter, the test, and `released & (count - 1)`. -/
  | front {s} (h : s.consumer = .idle) :
      Step z s { s with consumer := (if s.claimed ≠ s.released then .has (s.released % z.count) else .idle) }
  /-- The consumer reads the segment. -/
  | load {s} (i : Nat) (h : s.consumer = .has i) :
      Step z s { s with consumer := .read i (s.content i) }
  /-- `seg_release`. -/
  | release {s} (i : Nat) (v : α) (h : s.consumer = .read i v) :
      Step z s { s with released := bump z.B s.released, taken := s.taken ++ [v], consumer := .idle }

/-- `mmgr_anular_init`: the two counters at 0. -/
def start (content : Nat → α) : State α := ⟨content, 0, 0, [], [], .idle, .idle⟩

inductive Reach (z : Size) : State α → Prop where
  | start (content : Nat → α) : Reach z (start content)
  | step {s s'} : Reach z s → Step z s s' → Reach z s'

/-- What the producer knows: its segment is the next one, and it is not in flight. -/
def producerOk (z : Size) (s : State α) : Prop :=
  match s.producer with
  | .idle => True
  | .fills i => i = s.sent.length % z.count ∧ s.sent.length - s.taken.length < z.count
  | .filled i v => i = s.sent.length % z.count ∧ s.sent.length - s.taken.length < z.count ∧ s.content i = v

/-- What the consumer knows: its segment is the oldest one in flight, and what it read is what the producer sent. -/
def consumerOk (z : Size) (s : State α) : Prop :=
  match s.consumer with
  | .idle => True
  | .has i => i = s.taken.length % z.count ∧ s.taken.length < s.sent.length
  | .read i v => i = s.taken.length % z.count ∧ s.sent[s.taken.length]? = some v

structure Inv (z : Size) (s : State α) : Prop where
  claimedIs : s.claimed = s.sent.length % 2 ^ z.B
  releasedIs : s.released = s.taken.length % 2 ^ z.B
  order : s.taken.length ≤ s.sent.length
  below : s.sent.length - s.taken.length ≤ z.count
  prefix_ : s.taken = s.sent.take s.taken.length
  live : ∀ i, s.taken.length ≤ i → i < s.sent.length → s.sent[i]? = some (s.content (i % z.count))
  producer : producerOk z s
  consumer : consumerOk z s

theorem count_pos (z : Size) : 0 < z.count := Nat.two_pow_pos _

theorem count_lt (z : Size) : z.count < 2 ^ z.B := Nat.pow_lt_pow_right (by decide) z.fits

theorem inflight_is {z : Size} {s : State α} (hs : Inv z s) :
    minus z.B s.claimed s.released = s.sent.length - s.taken.length := by
  rw [hs.claimedIs, hs.releasedIs]
  exact inflight_exact z.B _ _ hs.order (Nat.lt_of_le_of_lt hs.below (count_lt z))

/-- The wrap of a counter does not change the segment that it names, because the count divides the wrap. -/
theorem segment_is (z : Size) (p : Nat) : p % 2 ^ z.B % z.count = p % z.count :=
  mod_mod_pow p z.B z.c (Nat.le_of_lt z.fits)

theorem bump_is (B p : Nat) : bump B (p % 2 ^ B) = (p + 1) % 2 ^ B := by unfold bump; rw [Nat.mod_add_mod]

/-- The two counters are equal exactly where no segment is in flight. -/
theorem empty_iff {z : Size} {s : State α} (hs : Inv z s) :
    s.claimed = s.released ↔ s.sent.length = s.taken.length := by
  have ho := hs.order
  have hb := hs.below
  have hc := count_lt z
  constructor
  · intro e
    apply Classical.byContradiction
    intro hne
    rw [hs.claimedIs, hs.releasedIs] at e
    exact apart (2 ^ z.B) s.sent.length s.taken.length (by omega) (by omega) e
  · intro e; rw [hs.claimedIs, hs.releasedIs, e]

theorem inv_start (z : Size) (content : Nat → α) : Inv z (start content) := by
  constructor
  · simp [start]
  · simp [start]
  · exact Nat.le_refl _
  · exact Nat.zero_le _
  · rfl
  · intro i _ h; cases h
  · trivial
  · trivial

theorem inv_step {z : Size} {s s' : State α} (hs : Inv z s) (st : Step z s s') : Inv z s' := by
  have hpos := count_pos z
  have ho := hs.order
  have hb := hs.below
  cases st with
  | next h =>
    refine ⟨hs.claimedIs, hs.releasedIs, hs.order, hs.below, hs.prefix_, hs.live, ?_, hs.consumer⟩
    show producerOk z { s with producer := (if minus z.B s.claimed s.released < z.count then
      .fills (s.claimed % z.count) else .idle) }
    by_cases ht : minus z.B s.claimed s.released < z.count
    · rw [ite_eq_left ht]
      rw [inflight_is hs] at ht
      refine ⟨?_, ht⟩
      show s.claimed % z.count = _
      rw [hs.claimedIs, segment_is]
    · rw [ite_eq_right ht]; trivial
  | fill i v h =>
    have hk : i = s.sent.length % z.count ∧ s.sent.length - s.taken.length < z.count := by
      have := hs.producer
      unfold producerOk at this
      rcases h with h | ⟨w, h⟩ <;> rw [h] at this
      · exact this
      · exact ⟨this.1, this.2.1⟩
    obtain ⟨hi, hroom⟩ := hk
    refine ⟨hs.claimedIs, hs.releasedIs, hs.order, hs.below, hs.prefix_, ?_, ?_, hs.consumer⟩
    · intro j hj hlt
      have hj' : s.taken.length ≤ j := hj
      have hlt' : j < s.sent.length := hlt
      show s.sent[j]? = some (store s.content i v (j % z.count))
      have : j % z.count ≠ i := by
        rw [hi]; exact (apart z.count s.sent.length j hlt' (by omega)).symm
      unfold store
      rw [ite_eq_right this]
      exact hs.live j hj hlt
    · refine ⟨hi, hroom, ?_⟩
      show store s.content i v i = v
      unfold store; rw [ite_eq_left rfl]
  | publish i v h =>
    have hp := hs.producer
    unfold producerOk at hp
    rw [h] at hp
    obtain ⟨hi, hroom, hv⟩ := hp
    have hlen : (s.sent ++ [v]).length = s.sent.length + 1 := by simp
    refine ⟨?_, hs.releasedIs, ?_, ?_, ?_, ?_, trivial, ?_⟩
    · show bump z.B s.claimed = (s.sent ++ [v]).length % _
      rw [hlen, hs.claimedIs, bump_is]
    · show s.taken.length ≤ (s.sent ++ [v]).length; omega
    · show (s.sent ++ [v]).length - s.taken.length ≤ z.count; omega
    · show s.taken = (s.sent ++ [v]).take s.taken.length
      rw [List.take_append_of_le_length ho]; exact hs.prefix_
    · intro j hj hlt
      have hlt' : j < (s.sent ++ [v]).length := hlt
      show (s.sent ++ [v])[j]? = some (s.content (j % z.count))
      by_cases hsj : j < s.sent.length
      · rw [List.getElem?_append_left hsj]; exact hs.live j hj hsj
      · have e : j = s.sent.length := by omega
        subst e
        rw [← hi, hv]; simp
    · have hc := hs.consumer
      unfold consumerOk at hc ⊢
      show match s.consumer with | .idle => True | .has i => _ | .read i v => _
      split
      · trivial
      · rename_i k hk
        rw [hk] at hc
        refine ⟨hc.1, ?_⟩
        show s.taken.length < (s.sent ++ [v]).length
        have := hc.2; omega
      · rename_i k w hk
        rw [hk] at hc
        refine ⟨hc.1, ?_⟩
        show (s.sent ++ [v])[s.taken.length]? = some w
        have hlt : s.taken.length < s.sent.length := (List.getElem?_eq_some_iff.mp hc.2).1
        rw [List.getElem?_append_left hlt]; exact hc.2
  | front h =>
    refine ⟨hs.claimedIs, hs.releasedIs, hs.order, hs.below, hs.prefix_, hs.live, hs.producer, ?_⟩
    show consumerOk z { s with consumer := (if s.claimed ≠ s.released then .has (s.released % z.count) else .idle) }
    by_cases ht : s.claimed ≠ s.released
    · rw [ite_eq_left ht]
      refine ⟨?_, ?_⟩
      · show s.released % z.count = _
        rw [hs.releasedIs, segment_is]
      · show s.taken.length < s.sent.length
        have : s.sent.length ≠ s.taken.length := fun e => ht ((empty_iff hs).mpr e)
        omega
    · rw [ite_eq_right ht]; trivial
  | load i h =>
    refine ⟨hs.claimedIs, hs.releasedIs, hs.order, hs.below, hs.prefix_, hs.live, hs.producer, ?_⟩
    have hc := hs.consumer
    unfold consumerOk at hc
    rw [h] at hc
    refine ⟨hc.1, ?_⟩
    show s.sent[s.taken.length]? = some (s.content i)
    rw [hc.1]
    exact hs.live s.taken.length (Nat.le_refl _) hc.2
  | release i v h =>
    have hc := hs.consumer
    unfold consumerOk at hc
    rw [h] at hc
    obtain ⟨_, hv⟩ := hc
    have hlt : s.taken.length < s.sent.length := (List.getElem?_eq_some_iff.mp hv).1
    have hlen : (s.taken ++ [v]).length = s.taken.length + 1 := by simp
    refine ⟨hs.claimedIs, ?_, ?_, ?_, ?_, ?_, ?_, trivial⟩
    · show bump z.B s.released = (s.taken ++ [v]).length % _
      rw [hlen, hs.releasedIs, bump_is]
    · show (s.taken ++ [v]).length ≤ s.sent.length; omega
    · show s.sent.length - (s.taken ++ [v]).length ≤ z.count; omega
    · show s.taken ++ [v] = s.sent.take (s.taken ++ [v]).length
      rw [hlen, List.take_add_one, hv, ← hs.prefix_]; rfl
    · intro j hj hj2
      have hj' : (s.taken ++ [v]).length ≤ j := hj
      exact hs.live j (by omega) hj2
    · have hp := hs.producer
      unfold producerOk at hp ⊢
      show match s.producer with | .idle => True | .fills i => _ | .filled i v => _
      split
      · trivial
      · rename_i k hk
        rw [hk] at hp
        refine ⟨hp.1, ?_⟩
        show s.sent.length - (s.taken ++ [v]).length < z.count
        have := hp.2; omega
      · rename_i k w hk
        rw [hk] at hp
        refine ⟨hp.1, ?_, hp.2.2⟩
        show s.sent.length - (s.taken ++ [v]).length < z.count
        have := hp.2.1; omega

theorem inv_reach {z : Size} {s : State α} (h : Reach z s) : Inv z s := by
  induction h with
  | start content => exact inv_start z content
  | step _ st ih => exact inv_step ih st

/-- The consumer reads the segments as the producer filled them, in order. -/
theorem fifo {z : Size} {s : State α} (h : Reach z s) : s.taken = s.sent.take s.taken.length := (inv_reach h).prefix_

/-- `seg_inflight` gives the count of the segments in flight, which is at most the count of the ring. -/
theorem inflight {z : Size} {s : State α} (h : Reach z s) :
    minus z.B s.claimed s.released = s.sent.length - s.taken.length ∧ s.sent.length - s.taken.length ≤ z.count :=
  ⟨inflight_is (inv_reach h), (inv_reach h).below⟩

/-- The segment that the producer has. -/
def Producer.segment : Producer α → Option Nat
  | .idle => none
  | .fills i => some i
  | .filled i _ => some i

/-- The segment that the consumer has. -/
def Consumer.segment : Consumer α → Option Nat
  | .idle => none
  | .has i => some i
  | .read i _ => some i

/-- The producer never has a segment in flight, and so the two sides never have one segment. -/
theorem apart_segments {z : Size} {s : State α} (h : Reach z s) (i : Nat) (hp : s.producer.segment = some i) :
    (∀ j, s.taken.length ≤ j → j < s.sent.length → j % z.count ≠ i) ∧ s.consumer.segment ≠ some i := by
  have hs := inv_reach h
  have hk : i = s.sent.length % z.count ∧ s.sent.length - s.taken.length < z.count := by
    have := hs.producer
    unfold producerOk at this
    cases hq : s.producer <;> rw [hq] at this hp
    · cases hp
    · cases hp; exact this
    · cases hp; exact ⟨this.1, this.2.1⟩
  have hfly : ∀ j, s.taken.length ≤ j → j < s.sent.length → j % z.count ≠ i := by
    intro j hj hlt
    rw [hk.1]
    exact (apart z.count s.sent.length j hlt (by have := hk.2; omega)).symm
  refine ⟨hfly, ?_⟩
  intro hc
  have hcon := hs.consumer
  unfold consumerOk at hcon
  cases hq : s.consumer <;> rw [hq] at hcon hc
  · cases hc
  · cases hc; exact hfly s.taken.length (Nat.le_refl _) hcon.2 hcon.1.symm
  · cases hc
    exact hfly s.taken.length (Nat.le_refl _) (List.getElem?_eq_some_iff.mp hcon.2).1 hcon.1.symm

/-- `seg_next` gives a segment exactly where one is not in flight. -/
theorem next_exact {z : Size} {s : State α} (h : Reach z s) :
    minus z.B s.claimed s.released < z.count ↔ s.sent.length - s.taken.length < z.count := by
  rw [inflight_is (inv_reach h)]

/-- `seg_front` gives a segment exactly where one is in flight. -/
theorem front_exact {z : Size} {s : State α} (h : Reach z s) :
    s.claimed ≠ s.released ↔ s.taken.length < s.sent.length := by
  have hs := inv_reach h
  have := empty_iff hs
  have := hs.order
  omega

end MemoriaAnularis.Segments
