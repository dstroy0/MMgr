import MemoriaAnularis.Loculi
import MemoriaAnularis.Order
import MemoriaAnularis.Segments
import MemoriaAnularis.Stream

/-!
# MemoriaAnularis, the whole ring

`RingState` holds the indexes of the bytes and of the segments beside the lock words and the keepouts of the loculi. A
program uses the bytes of a ring as a stream or as segments, and it uses the loculi with each of the two. The producer,
the consumer and the threads of the loculi interleave in any order.

A step of the stream or of the segments touches no lock word and no keepout, and a step of the loculi touches no index
and no byte of the ring. So each state of the ring is a state of each part, and the theorems of each part hold in it:

* `stream_ring` for a ring with a byte stream.

* `segment_ring` for a ring with segments, as a ring that has its segment size is.

* `drained`: a consumer holds the segment that it read on a loculus, releases the segment later, and the loculus still
  names the region that the consumer gave to the hold.
-/

namespace MemoriaAnularis.Ring

/-- A ring: the state of its bytes, and the state of its loculi. -/
structure State (σ : Type) (W : Nat) where
  bytes : σ
  loculi : Loculi.State W

variable {σ : Type}

/-- One step of the ring is one step of one part. -/
inductive Step (bytesStep : σ → σ → Prop) (B : Loculi.Build) : State σ B.W → State σ B.W → Prop where
  | bytes {s} {b : σ} (h : bytesStep s.bytes b) : Step bytesStep B s { s with bytes := b }
  | loculi {s} {l : Loculi.State B.W} (h : Loculi.Step B s.loculi l) : Step bytesStep B s { s with loculi := l }

inductive Reach (first : σ → Prop) (bytesStep : σ → σ → Prop) (B : Loculi.Build) : State σ B.W → Prop where
  | start {b : σ} (h : first b) : Reach first bytesStep B ⟨b, Loculi.start B⟩
  | step {s s'} : Reach first bytesStep B s → Step bytesStep B s s' → Reach first bytesStep B s'

/-- Each part of a ring that the threads reach is a state that the part reaches alone. -/
theorem parts {first : σ → Prop} {bytesStep : σ → σ → Prop} {B : Loculi.Build} {reach : σ → Prop}
    (h0 : ∀ b, first b → reach b) (h1 : ∀ a b, reach a → bytesStep a b → reach b) {s : State σ B.W}
    (h : Reach first bytesStep B s) : reach s.bytes ∧ Loculi.Reach B s.loculi := by
  induction h with
  | start hb => exact ⟨h0 _ hb, .start⟩
  | step _ st ih =>
    cases st with
    | bytes hb => exact ⟨h1 _ _ ih.1 hb, ih.2⟩
    | loculi hl => exact ⟨ih.1, .step ih.2 hl⟩

variable {α : Type}

/-- The states of a ring with a byte stream. -/
def StreamReach (z : Stream.Size) (B : Loculi.Build) : State (Stream.State α) B.W → Prop :=
  Reach (fun b => ∃ buf, b = Stream.start buf) (Stream.Step z) B

/-- The states of a ring with segments. -/
def SegmentReach (z : Segments.Size) (B : Loculi.Build) : State (Segments.State α) B.W → Prop :=
  Reach (fun b => ∃ content, b = Segments.start content) (Segments.Step z) B

theorem stream_parts {z : Stream.Size} {B : Loculi.Build} {s : State (Stream.State α) B.W} (h : StreamReach z B s) :
    Stream.Reach z s.bytes ∧ Loculi.Reach B s.loculi :=
  parts (fun _ ⟨buf, e⟩ => e ▸ .start buf) (fun _ _ ha hb => .step ha hb) h

theorem segment_parts {z : Segments.Size} {B : Loculi.Build} {s : State (Segments.State α) B.W}
    (h : SegmentReach z B s) : Segments.Reach z s.bytes ∧ Loculi.Reach B s.loculi :=
  parts (fun _ ⟨content, e⟩ => e ▸ .start content) (fun _ _ ha hb => .step ha hb) h

/-- A ring with a byte stream: the bytes come out in order, the ring never passes its capacity, and no two threads hold
one loculus. -/
theorem stream_ring {z : Stream.Size} {B : Loculi.Build} {s : State (Stream.State α) B.W} (h : StreamReach z B s) :
    s.bytes.taken = s.bytes.sent.take s.bytes.taken.length ∧
      s.bytes.sent.length - s.bytes.taken.length < z.cap ∧
      ∀ u v i, (s.loculi.threads u).held = some i → (s.loculi.threads v).held = some i → u = v :=
  ⟨Stream.fifo (stream_parts h).1, (Stream.never_over (stream_parts h).1).1,
    Loculi.one_holder B (stream_parts h).2⟩

/-- A ring with segments: the segments come out in order, the two sides never have one segment, and no two threads hold
one loculus. -/
theorem segment_ring {z : Segments.Size} {B : Loculi.Build} {s : State (Segments.State α) B.W}
    (h : SegmentReach z B s) :
    s.bytes.taken = s.bytes.sent.take s.bytes.taken.length ∧
      (∀ i, s.bytes.producer.segment = some i → s.bytes.consumer.segment ≠ some i) ∧
      ∀ u v i, (s.loculi.threads u).held = some i → (s.loculi.threads v).held = some i → u = v :=
  ⟨Segments.fifo (segment_parts h).1, fun i hi => (Segments.apart_segments (segment_parts h).1 i hi).2,
    Loculi.one_holder B (segment_parts h).2⟩

/-- Any count of steps of the ring in which thread `u` takes no step of the loculi. -/
inductive Others (bytesStep : σ → σ → Prop) (B : Loculi.Build) (u : Nat) : State σ B.W → State σ B.W → Prop where
  | refl (s) : Others bytesStep B u s s
  | step {s t t'} : Others bytesStep B u s t → Step bytesStep B t t' →
      t'.loculi.threads u = t.loculi.threads u → Others bytesStep B u s t'

/-- A hold outlasts each step of the bytes, of the segments and of the other threads: the loculus stays with its
thread, and its keepout stays the region that the thread gave. So a consumer can release a segment and hold a frame
past it, and it can drop its loculi in any order. -/
theorem drained {z : Segments.Size} {B : Loculi.Build} {s t : State (Segments.State α) B.W} (h : SegmentReach z B s)
    (u i : Nat) (sp : Loculi.Span) (hu : s.loculi.threads u = .holds i sp) (st : Others (Segments.Step z) B u s t) :
    t.loculi.threads u = .holds i sp ∧ t.loculi.keepout i = sp ∧
      ∀ v, (t.loculi.threads v).held = some i → v = u := by
  have both : SegmentReach z B t ∧ t.loculi.threads u = .holds i sp := by
    induction st with
    | refl => exact ⟨h, hu⟩
    | step _ st' keep ih => exact ⟨.step ih.1 st', by rw [keep]; exact ih.2⟩
  obtain ⟨ht, hold⟩ := both
  have hl := (segment_parts ht).2
  refine ⟨hold, Loculi.keepout_kept B hl u i sp hold, ?_⟩
  intro v hv
  exact Loculi.one_holder B hl v u i hv (by rw [hold]; rfl)

end MemoriaAnularis.Ring
