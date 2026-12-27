import LocusCarcerum.ConcurrentVector

/-!
# MemoriaAnularis, the orders that the steps of the ring rest on

`Stream.lean`, `Segments.lean` and `Loculi.lean` interleave whole steps. In C11 the steps are atomic operations with
orders. The tests here decide, under RC11, the patterns that carry those proofs over. `LocusCarcerum.Litmus` computes
the value of each update, and the kernel decides each test over each candidate execution.

The operations are those of the C11 arm of embedded_types: a load with acquire, a store with release, and a fetch-or
and a fetch-and with acquire and release. The bytes and the keepout are plain, and relaxed here.

* `shown_forbidden`: the consumer that reads the new head, or the new claim counter, reads the byte that the producer
  wrote before it. `shown_relaxed_allowed`: with relaxed orders, it can read the old byte.

* `given_forbidden`: the consumer reads a byte and then stores the tail, or the release counter. The producer that
  reads that value writes the byte again, and the consumer does not read the new byte.

* `hold_once`: two holds of one free loculus do not both take it.

* `hold_after_drop`: a hold that takes a loculus after a drop reads what the last holder wrote.
  `hold_after_drop_relaxed`: with relaxed orders, it can read what was there before.

* `words_apart`: a hold in one lock word and a hold in the other both take their loculus. Neither word orders the
  other, and no proof of `Loculi.lean` needs that order: each step reads or writes one word.
-/

namespace MemoriaAnularis.Order

open EmbeddedTypes.RC11 LocusCarcerum LocusCarcerum.Litmus

/-- The byte is location 0 and the index is location 1. Thread 1 writes the byte and stores the index. Thread 2 loads
the index and reads the byte. -/
def shown (store load : Mode) : List Act :=
  [.init 0 0, .init 1 0, .store 1 0 1 .rlx, .store 1 1 1 store, .load 2 1 load, .load 2 0 .rlx]

/-- The index is new, and the byte is old. -/
def shownBad (r : Nat → Nat) : Bool := r 4 == 1 && r 5 == 0

theorem shown_forbidden :
    forbiddenBy (shown .rel .acq) shownBad = true ∧ runsBy (shown .rel .acq) = true ∧
      exact (shown .rel .acq) = true := by
  decide +kernel

theorem shown_relaxed_allowed : allowedBy (shown .rlx .rlx) shownBad = true ∧ exact (shown .rlx .rlx) = true := by
  decide +kernel

/-- Thread 1 reads the byte and stores the index that gives the room back. Thread 2 loads that index and writes the
byte again. -/
def given (store load : Mode) : List Act :=
  [.init 0 0, .init 1 0, .load 1 0 .rlx, .store 1 1 1 store, .load 2 1 load, .store 2 0 1 .rlx]

/-- Thread 2 has the room, and thread 1 read the byte that thread 2 wrote after that. -/
def givenBad (r : Nat → Nat) : Bool := r 2 == 1 && r 4 == 1

theorem given_forbidden :
    forbiddenBy (given .rel .acq) givenBad = true ∧ runsBy (given .rel .acq) = true ∧
      exact (given .rel .acq) = true := by
  decide +kernel

/-- `loculus_hold` is the claim of a bit with one fetch-or, the test of `ConcurrentVector.claimTwice`. -/
theorem hold_once :
    forbiddenBy (ConcurrentVector.claimTwice .acqRel) ConcurrentVector.claimTwiceBad = true ∧
      exact (ConcurrentVector.claimTwice .acqRel) = true :=
  ⟨ConcurrentVector.claim_once.1, ConcurrentVector.claim_once.2.2.1⟩

/-- A drop and the next hold are the hand-off of `ConcurrentVector.handoff`: the write of the holder, the fetch-and of
the drop, the fetch-or of the hold, and the read of the new holder. -/
theorem hold_after_drop :
    forbiddenBy (ConcurrentVector.handoff .acqRel) ConcurrentVector.handoffBad = true ∧
      exact (ConcurrentVector.handoff .acqRel) = true :=
  ⟨ConcurrentVector.handoff_forbidden.1, ConcurrentVector.handoff_forbidden.2.2⟩

theorem hold_after_drop_relaxed :
    allowedBy (ConcurrentVector.handoff .rlx) ConcurrentVector.handoffBad = true :=
  ConcurrentVector.handoff_relaxed_allowed.1

/-- Two holds of one bit place, each in its own lock word. -/
def twoWords : List Act :=
  [.init 0 0, .init 1 0, .rmw 1 0 .acqRel (.orWith 1), .rmw 2 1 .acqRel (.orWith 1)]

/-- One of the two holds finds its bit on. -/
def twoWordsBad (r : Nat → Nat) : Bool := r 2 &&& 1 == 1 || r 3 &&& 1 == 1

theorem words_apart :
    (candidates (events twoWords)).all (fun X => !twoWordsBad (readsOf twoWords X (written twoWords X)) ||
      !consistent (events twoWords) X) = true ∧ runsBy twoWords = true ∧ exact twoWords = true := by
  decide +kernel

end MemoriaAnularis.Order
