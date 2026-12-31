/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file locus_carcerum.c
 * @brief LocusCarcerum's two tiers over the caller's bytes. A take is one pass through the cellblock's turnstiles
 *        and one fetch-add on its tier's boundary. A give is one fetch-or on the cell's owner word and one store on
 *        its header. Everything that moves a boundary any other way closes the cellblock, drains the turnstiles
 *        and works alone.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-05
 *
 * @note A cellblock is a run of bytes with a word ahead of each cell and one behind it. The header is the cell's
 *       payload size in the busy or the free state. The owner word is the owner's place with the nanosecond of
 *       the take. The persistent tier allocates upward from base and the temporary tier downward from size.
 *       The gap between the two boundaries is what either can still take.
 * @note The two tiers are one algorithm with the base at opposite ends. A take bumps the boundary, and a give
 *       frees the header. A take the gap cannot meet merges the tier's free runs and takes the run that fits
 *       farthest from the gap. It then returns the free run at the boundary to the gap.
 * @note Every choice on a hot path is a mask, a select, or a row of a two-row table of entries. A take that the
 *       gap cannot meet positions its words on the cellblock's sink word and adds its bump to the tier's overrun. It
 *       answers EMBED_NULL through the same stores a take that lands makes. No path branches on what another context
 *       did.
 * @note A row of nothing takes the type of its table. Where the other row writes through a pointer, the row of
 *       nothing takes that pointer too, and not a pointer to const. A NOSONAR mark on the line of that pointer says
 *       so.
 * @note A pass is an entry at the cellblock's turnstiles: a lane taken with one fetch-or, the work, and the lane
 *       let go with one fetch-add. The turnstiles' host hooks, embed_word_wait, embed_word_wake and
 *       embed_clock_ns, are the program's to define, as embed_turnstile.h says. A build with none fails at the
 *       link, and the link names them. A writer sets the cellblock's closed bit with one fetch-or, drains the
 *       lanes, and works with no pass under way. The writers are the compaction that merges a tier's free runs
 *       and trims its boundary, the growth and the move.
 * @note A pass that finds the closed bit backs off one step on it and tries once more.
 * @note Every take, give and growth names an owner of the table MMGR_OWNERS positions. A cell counts to the owner its
 *       owner word names. A give or a growth that names another owner fails, and the port hears of it. One
 *       fetch-or sets the completion bit of the owner word once. The cell's bytes come off its owner in the
 *       context whose fetch-or found it clear.
 * @note Where MMGR_CARCER_REGIONS is above 0, the temporary tier is that many regions of MMGR_CARCER_REGION_BYTES
 *       at the top of the cellblock. A temporary take goes to the region the thread's place selects, and bumps
 *       that region's depth in place of the tier's top. A bump the region cannot hold goes back at once, and the
 *       take sweeps the region alone on the writer's path. A give trims the region that holds the cell. The
 *       host defines embed_thread_place beside embed_clock_ns. Regions.lean proves no region passes its size.
 */
#include "locus_carcerum/locus_carcerum.h"

#include "memoria_operor/memoria_operor.h"

/** @brief The state of a cell no context holds. */
#define CARCER_FREE ((embed_atomic_word_value)0u)

/** @brief The state of a cell a context holds. */
#define CARCER_BUSY ((embed_atomic_word_value)1u)

/**
 * @brief The bit of a busy cell's header that names the temporary tier. A give reads its cell's tier here, and so it
 *        reads no frame.
 */
#define CARCER_DOWNWARD ((embed_atomic_word_value)2u)

/** @brief The bits of a cell's header that carry its state. */
#define CARCER_STATE ((embed_atomic_word_value)3u)

/** @brief The bit of the closed word a writer holds while it works alone. */
#define CARCER_CLOSED ((embed_atomic_word_value)1u)

/** @brief The bit of the closed word a context sets while it sleeps on the word. */
#define CARCER_CLOSED_SLEEPERS ((embed_atomic_word_value)2u)

/** @brief The bit of the closed word a give sets where a trim of the persistent tier is due. */
#define CARCER_TRIM_PERSISTENT ((embed_atomic_word_value)4u)

/** @brief The bit of the closed word a give sets where a trim of the temporary tier is due. */
#define CARCER_TRIM_TEMPORARY ((embed_atomic_word_value)8u)

/** @brief Both trim bits. */
#define CARCER_TRIM_PENDING (CARCER_TRIM_PERSISTENT | CARCER_TRIM_TEMPORARY)

/** @brief The two frame fields of the closed word. */
#define CARCER_FRAMES                                                                                                  \
    ((MMGR_CARCER_BANK_FIELD_MASK << MMGR_CARCER_BANK_END_AT) |                                                        \
     (MMGR_CARCER_BANK_FIELD_MASK << MMGR_CARCER_BANK_TOP_AT))

/**
 * @brief Bytes one of a cell's two words occupies, rounded up so the payload between them stays aligned.
 *
 * @note The round is a mask, and a mask rounds only because MMGR_CARCER_ALIGN is a power of two, which
 *       locus_carcerum.h asserts.
 */
#define CARCER_WORD ((EMBED_SIZEOF(embed_atomic_word) + (MMGR_CARCER_ALIGN - 1u)) & ~(MMGR_CARCER_ALIGN - 1u))

/**
 * @brief Bytes a cell costs beyond its payload: the header ahead of it and the owner word behind it.
 *
 * @note Charged on top of the payload every time a cell goes out.
 */
#define CARCER_HDR (2u * CARCER_WORD)

/**
 * @brief The temporary tier's rows: the bump and the spill a temporary take runs, whether its payload fits, and a
 *        mask that is every bit where the tier is one stack and none where it is regions.
 */
#if MMGR_CARCER_REGIONS > 0u
#define CARCER_DOWN_BUMP carcer_region_bumped
#define CARCER_DOWN_SPILL carcer_region_spilled
#define CARCER_DOWN_WANT_MAX                                                                                           \
    (((MMGR_CARCER_LARGE_REGION_BYTES > 0u) ? (embed_word)MMGR_CARCER_LARGE_REGION_BYTES                               \
                                            : (embed_word)MMGR_CARCER_REGION_BYTES) -                                  \
     CARCER_HDR)
#define CARCER_DOWN_FITS(want_) carcer_all((want_) <= CARCER_DOWN_WANT_MAX)
#define CARCER_TIER_DOWN ((embed_word)0u)
#else
#define CARCER_DOWN_BUMP carcer_bumped
#define CARCER_DOWN_SPILL carcer_spilled
#define CARCER_DOWN_FITS(want_) carcer_all(1)
#define CARCER_TIER_DOWN ((embed_word) ~(embed_word)0u)
#endif

// The bumps in flight are at max the turnstiles' lanes, each pass on a lane of its own. What they move a boundary by
// stays below half the word past the cellblock's max bytes. A bump up never carries into the top's half. A top
// that bumps down wrap below zero reads past the cellblock's size, which fails the bump.
// The bound is in docs/concepts/locus-carcerum-algorithm.md §3, and theory/locus_carcerum/LocusCarcerum/Word.lean
// proves it
EMBED_STATIC_ASSERT(((embed_u64)MMGR_CARCER_BYTES_MAX +
                     ((embed_u64)EMBED_TURNSTILE_LANES * ((embed_u64)CARCER_HDR + MMGR_CARCER_WANT_MAX))) <
                        ((embed_u64)1u << MMGR_CARCER_HALF_BITS),
                    "the bumps the turnstiles' lanes put in flight can move a boundary past its half");

// A writer's frame leaves each position below two banks, which MMGR_CARCER_BYTES_MAX must reach. Banks.lean proves
// the frames
EMBED_STATIC_ASSERT(MMGR_CARCER_BANK_SHIFT <= (MMGR_CARCER_HALF_BITS - 2u),
                    "MMGR_CARCER_BANK_SHIFT gives a bank past half a position's reach");
EMBED_STATIC_ASSERT(MMGR_CARCER_BANK_FIELD_BITS >= 1u, "the closed word has no bits for the bank fields");

/**
 * @brief The two boundaries as their shared word carries them: the persistent end in the low half, the temporary top in
 *        the high.
 *
 * @param[in] end The persistent end.
 * @param[in] top The temporary top.
 * @return        The word.
 * @note Explicit casts carry each offset into its half. The bits of a top past its half leave the word: the
 *       wrap of a bump down, which the bumps' tests refuse.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_bounds(embed_word end, embed_word top)
{
    return ((embed_atomic_word_value)top << MMGR_CARCER_HALF_BITS) |
           ((embed_atomic_word_value)end & MMGR_CARCER_HALF_MASK);
}

/**
 * @brief The persistent end a bounds word carries.
 *
 * @param[in] word The word.
 * @return         Its low half.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_bounds_end(embed_atomic_word_value word)
{
    // Explicit cast reads the half as the offset it holds
    return (embed_word)(word & MMGR_CARCER_HALF_MASK);
}

/**
 * @brief The temporary top a bounds word carries.
 *
 * @param[in] word The word.
 * @return         Its high half.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_bounds_top(embed_atomic_word_value word)
{
    // Explicit cast reads the half as the offset it holds
    return (embed_word)(word >> MMGR_CARCER_HALF_BITS);
}

/**
 * @brief Every bit set where a test holds, none where it does not.
 *
 * @param[in] set The test's result.
 * @return        The mask.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_all(int set)
{
    // Explicit cast carries the test's 0 or 1 into the width of the mask
    return (embed_word)(0u - (embed_word)(set != 0));
}

/**
 * @brief One of two counts, by a mask.
 *
 * @param[in] mask       Every bit set for the first, none for the second.
 * @param[in] when_set   The count answered where the mask holds.
 * @param[in] when_clear The count answered where it is clear.
 * @return               The count picked.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_pick(embed_word mask, embed_word when_set, embed_word when_clear)
{
    return (when_set & mask) | (when_clear & ~mask);
}

/**
 * @brief A mask at the width of an address.
 *
 * @param[in] mask Every bit set, or none.
 * @return         Every bit of an address set, or none.
 * @note A build can set the word narrower than a pointer, and a mask of the word then clears the top of an address.
 *       The sign of the mask fills the wider type. Where the two widths agree, this is the mask itself.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address carcer_address_mask(embed_word mask)
{
    // Explicit casts read the mask signed, widen it by its sign, and carry it into the width of an address
    return (embed_address)(embed_i64)(embed_iword)mask;
}

/**
 * @brief A mask at the width of an atomic word, which is 32 bits at the fewest.
 *
 * @param[in] mask Every bit set, or none.
 * @return         Every bit of an atomic word set, or none.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_atomic_mask(embed_word mask)
{
    // Explicit casts read the mask signed, widen it by its sign, and carry it into the width of an atomic word
    return (embed_atomic_word_value)(embed_i64)(embed_iword)mask;
}

/**
 * @brief One of two addresses, by a mask.
 *
 * @param[in] mask       Every bit set for the first, none for the second.
 * @param[in] when_set   The address answered where the mask holds [BORROWS].
 * @param[in] when_clear The address answered where it is clear [BORROWS].
 * @return               The address picked [BORROWS].
 * @note Explicit casts take both addresses to the integer the mask works on, and the pick back.
 * @note A caller that keeps the address in a typed pointer casts it. C++ gives a pointer to void to no other pointer
 *       type, and nvcc compiles this file as C++.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *carcer_pick_at(embed_word mask, void *when_set, void *when_clear)
{
    const embed_address wide = carcer_address_mask(mask);

    return (void *)(((embed_address)when_set & wide) | ((embed_address)when_clear & ~wide));
}

/**
 * @brief The base of the persistent tier's frame: the bank the closed word names for it, as an offset.
 *
 * @param[in] closed The closed word as read.
 * @return           The offset the persistent position counts from.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_end_base(embed_atomic_word_value closed)
{
    // Explicit cast reads the field as the bank it holds
    return (embed_word)((embed_word)((closed >> MMGR_CARCER_BANK_END_AT) & MMGR_CARCER_BANK_FIELD_MASK)
                        << MMGR_CARCER_BANK_SHIFT);
}

/**
 * @brief The base of the temporary tier's frame: the bank the closed word names for it, as an offset.
 *
 * @param[in] closed The closed word as read.
 * @return           The offset the temporary position counts from.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_top_base(embed_atomic_word_value closed)
{
    // Explicit cast reads the field as the bank it holds
    return (embed_word)((embed_word)((closed >> MMGR_CARCER_BANK_TOP_AT) & MMGR_CARCER_BANK_FIELD_MASK)
                        << MMGR_CARCER_BANK_SHIFT);
}

/** @brief Both boundaries as offsets in the pool. */
typedef struct
{
    embed_word end; /**< The persistent end. */
    embed_word top; /**< The temporary top. */
} CarcerBounds;

/**
 * @brief Both boundaries a bounds word carries, as offsets: each frame's base and its position.
 *
 * @param[in] frames The closed word as its holder read it: a pass's one read, or a writer's fetch-or of the bit.
 * @param[in] word   The bounds word.
 * @return           The two boundaries.
 * @note The translation reads no word of the cellblock. A pass and a writer each hold the frames that the closed
 *       word holds (Banks.pass_reads_current, Banks.writer_reads_current).
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerBounds carcer_bounds_at(embed_atomic_word_value frames,
                                                             embed_atomic_word_value word)
{
    const CarcerBounds bounds = {carcer_end_base(frames) + carcer_bounds_end(word),
                                 carcer_top_base(frames) + carcer_bounds_top(word)};

    return bounds;
}

/**
 * @brief Every bit set where an offset and a position agree modulo a bank. There the offset can be the boundary that
 *        the position names, whatever its frame.
 *
 * @param[in] off      The offset.
 * @param[in] position The position.
 * @return             The mask.
 * @note A give reads no frame. An offset at the boundary always agrees (Banks.at_boundary_mod). One that agrees away
 *       from the boundary sends the give to the writer's trim, which finds the boundary as it is (Boundary.readAny).
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_bank_met(embed_word off, embed_word position)
{
    return carcer_all(((off - position) & (MMGR_CARCER_BANK_BYTES - 1u)) == 0u);
}

/**
 * @brief The boundary word alone stored, the row of a store whose frames stay as they are.
 *
 * @param[in,out] series Cellblock to store, its closed bit this context's [BORROWS].
 * @param[in]     moved  The change of the frame fields, 0 on this row.
 * @param[in]     word   The boundary word.
 */
EMBED_HOST_DEVICE static void carcer_bounds_kept(SeriesCellularum *series, embed_atomic_word_value moved,
                                                 embed_atomic_word_value word)
{
    (void)moved;
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->bounds, .value = word);
}

/**
 * @brief The frames moved and the boundary word stored, between two moves of the epoch.
 *
 * @param[in,out] series Cellblock to store, its closed bit this context's [BORROWS].
 * @param[in]     moved  The change of the frame fields, modulo the word.
 * @param[in]     word   The boundary word.
 * @note The epoch is odd from the first add to the last. A reader outside a pass that reads it odd, or reads two
 *       values, reads again. One fetch-add moves the frames and leaves the flags, so a give's fetch-or of a trim bit
 *       keeps its bit (Banks.fields_add, Banks.reader_pair).
 */
EMBED_HOST_DEVICE static void carcer_bounds_reframed(SeriesCellularum *series, embed_atomic_word_value moved,
                                                     embed_atomic_word_value word)
{
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &series->epoch,
                     .value = 1u);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &series->closed,
                     .value = moved);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->bounds, .value = word);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &series->epoch,
                     .value = 1u);
}

/**
 * @brief Both boundaries stored on the writer's path, each as a position in the frame that leaves it a bank of room.
 *
 * @param[in,out] series Cellblock to store, its closed bit this context's [BORROWS].
 * @param[in]     held   The closed word as the writer holds it.
 * @param[in]     end    The persistent end, an offset.
 * @param[in]     top    The temporary top, an offset.
 * @return               The closed word as the writer holds it after the store, with the frames it picked.
 * @note The persistent end takes its own bank, and the temporary top the bank below its own. Each frame stops at
 *       MMGR_CARCER_FRAME_CAP, and so a cellblock of two banks or less never changes a frame. Each position is then
 *       at most two banks, and a bump has a bank of room before its position refuses it. Where both frames stay as
 *       they are, the store is the boundary word alone. Banks.lean proves the frames (endFrameIn_room,
 *       topFrameIn_room, frames_still, inv_reframeIn).
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_bounds_stored(SeriesCellularum *series,
                                                                            embed_atomic_word_value held,
                                                                            embed_word end, embed_word top)
{
    static void (*const stores[2])(SeriesCellularum *, embed_atomic_word_value,
                                   embed_atomic_word_value) = {carcer_bounds_kept, carcer_bounds_reframed};
    const embed_word end_bank = MMGR_CARCER_END_FRAME(end, series->size);
    const embed_word top_bank = MMGR_CARCER_TOP_FRAME(top, series->size);
    const embed_atomic_word_value was = held & CARCER_FRAMES;
    // Explicit casts carry each bank into its field of the closed word
    const embed_atomic_word_value frames = ((embed_atomic_word_value)end_bank << MMGR_CARCER_BANK_END_AT) |
                                           ((embed_atomic_word_value)top_bank << MMGR_CARCER_BANK_TOP_AT);

    stores[(unsigned int)(frames != was)](series, frames - was,
                                          carcer_bounds((embed_word)(end - (end_bank << MMGR_CARCER_BANK_SHIFT)),
                                                        (embed_word)(top - (top_bank << MMGR_CARCER_BANK_SHIFT))));
    return (held & ~CARCER_FRAMES) | frames;
}

/**
 * @brief Rounds want up to a whole machine word.
 *
 * @param[in] want Count to round.
 * @return         want rounded up to a multiple of MMGR_CARCER_ALIGN, and want itself when it already is one.
 * @warning The round adds MMGR_CARCER_ALIGN - 1 before the mask, and a want within a word of MMGR_WORD_MAX wraps to 0.
 *          Every take and growth refuses a request over the cellblock's size before it reaches here. That size
 *          is at max MMGR_CARCER_POOL_BYTES_MAX, and no request they pass wraps.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_round(embed_word want)
{
    return (want + (MMGR_CARCER_ALIGN - 1u)) & ~(MMGR_CARCER_ALIGN - 1u);
}

/**
 * @brief Rounds a request up to a whole word, one word for a request of nothing.
 *
 * @param[in] want Bytes the caller asked for.
 * @return         The payload a cell carries for this request.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_want(embed_word want)
{
    return carcer_round(carcer_pick(carcer_all(want != 0u), want, MMGR_CARCER_ALIGN));
}

/**
 * @brief Zeroes want bytes at *walk, advances the pointer and takes them off *left.
 *
 * @param[in,out] walk Walk pointer, left one past the last byte cleared [BORROWS].
 * @param[in,out] left Bytes still to clear, reduced by want [BORROWS].
 * @param[in]     want Bytes to clear now.
 * @note The stores are volatile. Nothing drops a clear of bytes nothing reads afterwards as dead work.
 * @warning want comes off *left with no test. Both call sites hold want at or below what *left holds.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_zero_bytes(volatile embed_u8 **walk, embed_word *left, embed_word want)
{
    embed_word index = 0u;

    while (index < want)
    {
        // Store, pointer advance and count advance are separate statements. A fold into
        // *(*walk)++ = 0u would put an increment inside the volatile store
        **walk = 0u;
        (*walk)++;
        index++;
    }
    *left -= want;
}

/**
 * @brief The atomic word at offset off in the cellblock.
 *
 * @param[in] series Cellblock to look in [BORROWS].
 * @param[in] off    Offset of the word, a multiple of MMGR_CARCER_ALIGN.
 * @return           The word [BORROWS].
 * @note The cast goes through void *. The site macro puts base on a boundary and every offset here is a whole
 *       number of words. So the word is always at its alignment.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word *carcer_word_at(const SeriesCellularum *series, embed_word off)
{
    return (embed_atomic_word *)(void *)(series->base + off);
}

/**
 * @brief The word at off where a mask holds, and the cellblock's sink word where it is clear.
 *
 * @param[in] series Cellblock to look in [BORROWS].
 * @param[in] mask   Every bit set for the word at off.
 * @param[in] off    Offset of the word.
 * @return           The word a store lands on [BORROWS].
 * @note A store that must not land writes the sink: the store is on every path and no path branches on it.
 * @note The mask applies to the offset first. Where the mask is clear, the word read is the cellblock's first,
 *       never one past its bytes, which a refused bump's offset is.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word *carcer_word_picked(SeriesCellularum *series, embed_word mask,
                                                                     embed_word off)
{
    return (embed_atomic_word *)carcer_pick_at(mask, carcer_word_at(series, off & mask), &series->sink);
}

/**
 * @brief A cell's header built from a size and a state.
 *
 * @param[in] size  The payload size, a multiple of MMGR_CARCER_ALIGN.
 * @param[in] state CARCER_FREE, or CARCER_BUSY with CARCER_DOWNWARD for a temporary cell.
 * @return          The header.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_word(embed_word size, embed_atomic_word_value state)
{
    // Explicit cast carries the size into the word, which is embed_word's width, ahead of the shift
    return ((embed_atomic_word_value)size << 2u) | state;
}

/**
 * @brief The size a cell's header carries.
 *
 * @param[in] word The header.
 * @return         Its size.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_word_size(embed_atomic_word_value word)
{
    // Explicit cast reads the word's upper bits, embed_word's width less two, as the size they hold
    return (embed_word)(word >> 2u);
}

/**
 * @brief The state a cell's header carries.
 *
 * @param[in] word The header.
 * @return         CARCER_FREE, or CARCER_BUSY with CARCER_DOWNWARD for a temporary cell.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_word_state(embed_atomic_word_value word)
{
    return word & CARCER_STATE;
}

/**
 * @brief Offset of the owner word behind a cell's payload.
 *
 * @param[in] off  The cell's offset.
 * @param[in] size Its payload size.
 * @return         The offset of the owner word.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_foot_of(embed_word off, embed_word size)
{
    return (embed_word)(off + CARCER_WORD + size);
}

/**
 * @brief Offset just past a cell: past its header, its payload and its owner word.
 *
 * @param[in] off  The cell's offset.
 * @param[in] size Its payload size.
 * @return         The offset the next cell up begins at.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_end_of(embed_word off, embed_word size)
{
    return (embed_word)(off + CARCER_HDR + size);
}

/**
 * @brief The offset of a cell's header from its payload's address.
 *
 * @param[in] series Cellblock the cell came from [BORROWS].
 * @param[in] at     First byte of the payload [BORROWS].
 * @return           Offset of the header in the cellblock.
 * @warning at must be a cell of this cellblock. Every caller bounds it with mmgr_buf_inside first. An
 *          address inside the cellblock but off a cell boundary still yields an offset whose bytes are not a
 *          cell's header.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_off_of(const SeriesCellularum *series, const void *at)
{
    // Explicit casts take at to a byte pointer so the difference is in bytes, then that difference to the embed_word
    // that carries the offset
    return (embed_word)((embed_word)((const embed_u8 *)at - series->base) - CARCER_WORD);
}

/**
 * @brief The payload size of the cell at off, read off its header.
 *
 * @param[in] series Cellblock the cell sits in [BORROWS].
 * @param[in] off    The cell's offset.
 * @return           The size.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_size_at(const SeriesCellularum *series, embed_word off)
{
    return carcer_word_size(
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = carcer_word_at(series, off)));
}

#if MMGR_CARCER_REGIONS > 0u
/**
 * @brief The region a take goes to: the place the host gives the thread, modulo the regions, or the large region
 *        where the take does not fit a region's room and the build declares a large region.
 *
 * @param[in] want Payload wanted, rounded.
 * @return         The region, below MMGR_CARCER_REGION_COUNT.
 * @note A take over a region's room with no large region goes to the thread's region, which refuses it.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_of_place(embed_word want)
{
    const embed_word own = (embed_word)embed_thread_place() % (embed_word)MMGR_CARCER_REGIONS;
    const embed_word large = carcer_all((want + CARCER_HDR) > (embed_word)MMGR_CARCER_REGION_BYTES) &
                             carcer_all(MMGR_CARCER_LARGE_REGIONS != 0u);

    return carcer_pick(large, (embed_word)MMGR_CARCER_REGIONS, own);
}

/**
 * @brief The bytes of a region: MMGR_CARCER_REGION_BYTES for a thread's region, MMGR_CARCER_LARGE_REGION_BYTES for
 *        the large one.
 *
 * @param[in] region The region.
 * @return           Its bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_bytes(embed_word region)
{
    return carcer_pick(carcer_all(region < (embed_word)MMGR_CARCER_REGIONS), (embed_word)MMGR_CARCER_REGION_BYTES,
                       (embed_word)MMGR_CARCER_LARGE_REGION_BYTES);
}

/**
 * @brief The region that holds an offset of the temporary tier.
 *
 * @param[in] series Cellblock the offset is in [BORROWS].
 * @param[in] off    The offset.
 * @param[in] down   Every bit set where the offset is in the temporary tier, none where it is in the persistent one.
 * @return           The region, below MMGR_CARCER_REGION_COUNT. A persistent offset answers region 0, which a caller
 *                   then reads and does not use, so no read leaves the regions.
 * @note The large region lies at the top of the cellblock, and the threads' regions below it in order.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_of_off(const SeriesCellularum *series, embed_word off,
                                                               embed_word down)
{
    const embed_word below = series->size - 1u - off;
    const embed_word large = carcer_all(below < (embed_word)MMGR_CARCER_LARGE_REGION_BYTES);
    const embed_word own =
        (below - ((embed_word)MMGR_CARCER_LARGE_REGION_BYTES & ~large)) / (embed_word)MMGR_CARCER_REGION_BYTES;

    return carcer_pick(large, (embed_word)MMGR_CARCER_REGIONS, own) & down;
}

/**
 * @brief Offset just past a region's last byte, the end its stack grows down from.
 *
 * @param[in] series Cellblock the region is in [BORROWS].
 * @param[in] region The region.
 * @return           The offset: the cellblock's size for the large region, below it for the threads' regions.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_end(const SeriesCellularum *series, embed_word region)
{
    const embed_word own = carcer_all(region < (embed_word)MMGR_CARCER_REGIONS);

    return series->size -
           (((embed_word)MMGR_CARCER_LARGE_REGION_BYTES + (region * (embed_word)MMGR_CARCER_REGION_BYTES)) & own);
}

/**
 * @brief The bytes a region's stack holds from its end down.
 *
 * @param[in] series Cellblock the region is in [BORROWS].
 * @param[in] region The region.
 * @return           The depth.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_depth(const SeriesCellularum *series, embed_word region)
{
    // Explicit cast reads the word as the bytes it counts
    return (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                  .word = &series->regions[region].depth);
}

/**
 * @brief The top of the region that holds a cell: its lowest cell.
 *
 * @param[in] series Cellblock the cell is in [BORROWS].
 * @param[in] off    The cell's offset.
 * @param[in] down   Every bit set where the cell is in the temporary tier.
 * @return           The top.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_top(const SeriesCellularum *series, embed_word off,
                                                            embed_word down)
{
    const embed_word region = carcer_region_of_off(series, off, down);

    return carcer_region_end(series, region) - carcer_region_depth(series, region);
}

/**
 * @brief The top of the temporary tier at a cell: the lowest cell of the region that holds it.
 *
 * @param[in] series Cellblock the cell is in [BORROWS].
 * @param[in] off    The cell's offset.
 * @param[in] bounds The boundaries as the writer holds them, which the regions do not need.
 * @param[in] down   Every bit set where the cell is in the temporary tier.
 * @return           The top.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_top(const SeriesCellularum *series, embed_word off,
                                                          CarcerBounds bounds, embed_word down)
{
    (void)bounds;
    return carcer_region_top(series, off, down);
}

/**
 * @brief Every bit set where a given cell is at the top of the region that holds it.
 *
 * @note A region's depth counts from the region's end, which no frame moves, and so the test is exact.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_met(const SeriesCellularum *series, embed_word off,
                                                          embed_atomic_word_value bounds, embed_word down)
{
    (void)bounds;
    return carcer_all(off == carcer_region_top(series, off, down));
}

/**
 * @brief A growth of the temporary tier at a cell, with the cellblock closed: the region's depth down by the bytes
 *        the growth adds.
 *
 * @param[in,out] series Cellblock the cell is in [BORROWS].
 * @param[in]     off    The cell's offset.
 * @param[in]     bounds The boundaries as the writer holds them, which the regions do not need.
 * @param[in]     extra  The bytes the growth adds, 0 for no growth.
 * @param[in]     down   Every bit set where the cell is in the temporary tier.
 * @return               The top for the high-water mark: the cellblock's size less the region's depth after.
 * @note The writer's path. A growth of 0 bytes, a persistent cell's or one refused, adds 0 to region 0's depth.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_grown(SeriesCellularum *series, embed_word off,
                                                            CarcerBounds bounds, embed_word extra, embed_word down)
{
    const embed_word region = carcer_region_of_off(series, off, down);
    // Explicit cast reads the depth before the add, embed_word's width, as the bytes it holds
    const embed_word depth = (embed_word)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg,
                                                    .word = &series->regions[region].depth, .value = extra);

    (void)bounds;
    return series->size - (depth + extra);
}

/**
 * @brief Whether the temporary tier holds a growth of a cell at its top: the region's depth plus the bytes within
 *        the region's size.
 *
 * @param[in] series Cellblock the cell is in [BORROWS].
 * @param[in] off    The cell's offset.
 * @param[in] bounds The boundaries as the writer holds them, which the regions do not need.
 * @param[in] extra  The bytes the growth adds.
 * @param[in] down   Every bit set where the cell is in the temporary tier.
 * @return           Every bit set where the region holds the growth.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_room(const SeriesCellularum *series, embed_word off,
                                                           CarcerBounds bounds, embed_word extra, embed_word down)
{
    const embed_word region = carcer_region_of_off(series, off, down);

    (void)bounds;
    return carcer_all((carcer_region_depth(series, region) + extra) <= carcer_region_bytes(region));
}
#else
/** @brief The region of every take where the temporary tier is one stack: there is none, and the row reads 0. */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_region_of_place(embed_word want)
{
    (void)want;
    return 0u;
}

/** @brief The top of the temporary tier at a cell where the tier is one stack: the tier's top, on the writer's path. */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_top(const SeriesCellularum *series, embed_word off,
                                                          CarcerBounds bounds, embed_word down)
{
    (void)series;
    (void)off;
    (void)down;
    return bounds.top;
}

/**
 * @brief Every bit set where a given cell can be at the top of the one temporary stack. Its offset and the top's
 *        position agree modulo a bank.
 *
 * @note A give reads no frame, and the test holds for each cell at the top (carcer_bank_met).
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_met(const SeriesCellularum *series, embed_word off,
                                                          embed_atomic_word_value bounds, embed_word down)
{
    (void)series;
    (void)down;
    return carcer_bank_met(off, carcer_bounds_top(bounds));
}

/**
 * @brief A growth of the one temporary stack: the top less the bytes added, which the caller stores.
 *
 * @note This arm writes nothing, and so its cellblock is const. The regions' arm writes the region's depth.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_grown(const SeriesCellularum *series, embed_word off,
                                                            CarcerBounds bounds, embed_word extra, embed_word down)
{
    (void)series;
    (void)off;
    (void)down;
    return bounds.top - extra;
}

/** @brief Whether the gap holds a growth where the temporary tier is one stack, on the writer's path. */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_down_room(const SeriesCellularum *series, embed_word off,
                                                           CarcerBounds bounds, embed_word extra, embed_word down)
{
    (void)series;
    (void)off;
    (void)down;
    return carcer_all(bounds.top >= bounds.end) & carcer_all((bounds.top - bounds.end) >= extra);
}
#endif

/** @brief The owner a count lands on where nothing names an owner: a record outside the table, counted and read by
 * none.
 * @note EMBED_PASS_MEMORY gives each pass of nvcc its own copy of this record and of the two objects below it. */
static EMBED_PASS_MEMORY CellOwner carcer_owner_none = {"", 0u, EMBED_ATOMIC_INIT(0u), EMBED_ATOMIC_INIT(0u)};

/** @brief Bytes of the cellblock a call passed none reads: one cell's words and a word of payload, zero. */
static EMBED_PASS_MEMORY EMBED_ALIGN(64) embed_u8 carcer_bytes_none[4u * EMBED_SIZEOF(embed_atomic_word)];

/** @brief The cellblock a give or a growth passed none reads in its place: over carcer_bytes_none, with nothing to
 * take. */
static EMBED_PASS_MEMORY SeriesCellularum carcer_block_none =
    MMGR_CARCER_STATE(carcer_bytes_none, EMBED_SIZEOF(carcer_bytes_none));

/**
 * @brief The owner's record, written through its identity.
 *
 * @param[in] owner The owner [BORROWS].
 * @return          The record [BORROWS].
 * @note Explicit cast takes the const off the identity: the record is MMgr's to write, and the caller's const
 *       says only that the caller does not.
 */
EMBED_HOST_DEVICE EMBED_INLINE CellOwner *carcer_owner_record(const CellOwner *owner)
{
    return (CellOwner *)(embed_address)owner;
}

/**
 * @brief The owner at a place of the table, and the record counted by none where the place names no owner.
 *
 * @param[in] place A place field's value, counted from 1.
 * @return          The record [BORROWS].
 */
EMBED_HOST_DEVICE EMBED_INLINE CellOwner *carcer_owner_at(embed_word place)
{
    const embed_word listed = carcer_all(place != 0u) & carcer_all(place <= EMBED_PASS_NAME(mmgr_owner_table_count));

    return (CellOwner *)carcer_pick_at(
        listed, &EMBED_PASS_NAME(mmgr_owner_table)[carcer_pick(listed, (embed_word)(place - 1u), 0u)],
        &carcer_owner_none);
}

/**
 * @brief The place a cell's owner word names.
 *
 * @param[in] named The owner word.
 * @return          Its place field, 0 where it names no owner.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_owner_place(embed_atomic_word_value named)
{
    // Explicit cast reads the place field, which the word's width bounds, as the count it is
    return (embed_word)((named & MMGR_OWNER_PLACE_MASK) >> MMGR_OWNER_PLACE_SHIFT);
}

/**
 * @brief The owner a cell's owner word names.
 *
 * @param[in] named The owner word.
 * @return          The owner whose place the word's place field holds, EMBED_NULL where the field is 0 or past the
 *                  table [BORROWS].
 */
EMBED_HOST_DEVICE EMBED_INLINE CellOwner *carcer_owner_found(embed_atomic_word_value named)
{
    CellOwner *const at = carcer_owner_at(carcer_owner_place(named));

    return (CellOwner *)carcer_pick_at(carcer_all(at != &carcer_owner_none), at, EMBED_NULL);
}

/**
 * @brief The owner word a take writes behind the cell for an owner. It holds its place, no completion, no signal,
 *        and the nanosecond read now in the timestamp's bits.
 *
 * @param[in] owner The owner [BORROWS].
 * @return          The word.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_owner_word(const CellOwner *owner)
{
    // Explicit casts carry the place, which the field's width bounds, and the clock's low bits into the word
    return ((embed_atomic_word_value)owner->place << MMGR_OWNER_PLACE_SHIFT) |
           ((embed_atomic_word_value)mmgr_carcer_hw_clock_ns() & MMGR_OWNER_TIME_MASK);
}

/**
 * @brief Whether an owner word names an owner: one AND on the place field.
 *
 * @param[in] named The owner word.
 * @param[in] owner The owner [BORROWS].
 * @return          Every bit set where the word's place is the owner's.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_owner_is(embed_atomic_word_value named, const CellOwner *owner)
{
    // Explicit cast carries the place into the field the word holds it in
    return carcer_all((named & MMGR_OWNER_PLACE_MASK) ==
                      ((embed_atomic_word_value)owner->place << MMGR_OWNER_PLACE_SHIFT));
}

EMBED_HOST_DEVICE embed_bool mmgr_owner_listed(const CellOwner *owner)
{
    // Explicit casts read the two addresses as the integers that measure the table's span. The answer comes off
    // the address alone, and no record read: an address past the table or between two records is safe
    const embed_address off = (embed_address)owner - (embed_address)&EMBED_PASS_NAME(mmgr_owner_table)[0];
    const embed_address span =
        (embed_address)EMBED_PASS_NAME(mmgr_owner_table_count) * (embed_address)EMBED_SIZEOF(CellOwner);
    // an address below the table wraps off past the span and fails with the rest
    const embed_word within = carcer_all(off < span) & carcer_all((off % (embed_address)EMBED_SIZEOF(CellOwner)) == 0u);

    // Explicit cast narrows the mask's low bit to the embed_bool container
    return (embed_bool)(within & 1u);
}

/**
 * @brief Weak default for the library's clock, which answers 0 every time.
 *
 * @return 0.
 * @note EMBED_WEAK marks this weak where EMBED_HAS_ATTRIBUTE(weak) is non-zero, and EMBED_WEAK_DEFAULT names it
 *       the linker's alternate under MSVC. A port defines the name to replace it.
 * @note In the device pass of nvcc this default has a name that no call reaches. A program that takes from a
 *       cellblock in a kernel defines the clock for the device, as EMBED_WEAK_NAME states.
 */
EMBED_WEAK_DEFAULT(mmgr_carcer_hw_clock_ns)
EMBED_WEAK EMBED_HOST_DEVICE embed_u64 EMBED_WEAK_NAME(mmgr_carcer_hw_clock_ns)(void)
{
    return 0u;
}

/**
 * @brief Weak default for a program that declares no owners: a table of none, so that every take fails.
 *
 * @note EMBED_WEAK_OBJECT marks the table weak where EMBED_HAS_ATTRIBUTE(weak) is non-zero, and
 *       EMBED_WEAK_DEFAULT names it the linker's alternate under MSVC. MMGR_OWNERS defines both names in the
 *       program's one translation unit for its owners, and these are only where no unit expands it. A translation
 *       unit that expands MMGR_OWNERS and includes this source defines MMGR_OWNERS_IN_THIS_UNIT ahead of the
 *       include, and these stay out.
 * @note EMBED_WEAK_ZERO defines the count. GCC folds a weak const default into each read after it, and this form
 *       has no initializer to fold.
 * @note These are host objects in each pass of nvcc. A kernel reads the device twins that MMGR_OWNERS defines, and a
 *       program that takes from a cellblock in a kernel expands MMGR_OWNERS, or the device link names the twins.
 */
#if !defined(MMGR_OWNERS_IN_THIS_UNIT)
EMBED_WEAK_DEFAULT(mmgr_owner_table)
EMBED_WEAK_OBJECT CellOwner EMBED_WEAK_NAME(mmgr_owner_table)[1] = {
    {"", 1u, EMBED_ATOMIC_INIT(0u), EMBED_ATOMIC_INIT(0u)}};
EMBED_WEAK_ZERO(const embed_word, mmgr_owner_table_count)
#endif

/**
 * @brief Weak default for the report of a give or a growth that names an owner other than the cell's, which does
 *        nothing.
 *
 * @param[in] named      The owner the give or the growth named [BORROWS].
 * @param[in] cell_owner The owner the cell counts to [BORROWS].
 * @param[in] bytes      The cell's payload bytes.
 * @note EMBED_WEAK marks this weak where EMBED_HAS_ATTRIBUTE(weak) is non-zero, and EMBED_WEAK_DEFAULT names it
 *       the linker's alternate under MSVC. A port defines the name to replace it. A translation unit that defines
 *       the name and includes this source defines MMGR_MISNAMED_IN_THIS_UNIT ahead of the include, and this
 *       stays out.
 */
#if !defined(MMGR_MISNAMED_IN_THIS_UNIT)
EMBED_WEAK_DEFAULT(mmgr_carcer_owner_misnamed)
EMBED_WEAK EMBED_HOST_DEVICE void EMBED_WEAK_NAME(mmgr_carcer_owner_misnamed)(const CellOwner *named,
                                                                              const CellOwner *cell_owner,
                                                                              embed_word bytes)
{
    (void)named;
    (void)cell_owner;
    (void)bytes;
}
#endif

/** @brief The row of the report table a give that names the cell's own owner takes: nothing told. */
EMBED_HOST_DEVICE static void carcer_told_none(const CellOwner *named, const CellOwner *cell_owner, embed_word bytes)
{
    (void)named;
    (void)cell_owner;
    (void)bytes;
}

/**
 * @brief Counts a cell's payload to the persistent tier's total.
 *
 * @param[in,out] series Cellblock the cell is in [BORROWS].
 * @param[in]     bytes  The payload bytes.
 */
EMBED_HOST_DEVICE static void carcer_tier_counted(SeriesCellularum *series, embed_word bytes)
{
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &series->persistent_in_use,
                     .value = bytes);
}

/**
 * @brief Takes a cell's payload off the persistent tier's total.
 *
 * @param[in,out] series Cellblock the cell is in [BORROWS].
 * @param[in]     bytes  The payload bytes.
 */
EMBED_HOST_DEVICE static void carcer_tier_uncounted(SeriesCellularum *series, embed_word bytes)
{
    (void)EMBED_CALL(embed_atomic_word_table.fetch_sub, EmbedAtomicWordFetchSubCfg, .word = &series->persistent_in_use,
                     .value = bytes);
}

/** @brief The row of a tier table a temporary cell takes: the persistent total untouched. */
EMBED_HOST_DEVICE static void carcer_tier_none(SeriesCellularum *series, embed_word bytes) // NOSONAR
{
    (void)series;
    (void)bytes;
}

/**
 * @brief Counts a cell's payload to its owner and to the cellblock's totals.
 *
 * @param[in,out] series  Cellblock the cell is in [BORROWS].
 * @param[in]     owner      The owner [BORROWS].
 * @param[in]     bytes      The payload bytes.
 * @param[in]     persistent Every bit set where the cell lies in the persistent tier.
 * @note The owner's peak rises to its count after the add. The persistent total is a row of a two-row
 *       table, the row the tier.
 */
EMBED_HOST_DEVICE static void carcer_counted(SeriesCellularum *series, const CellOwner *owner, embed_word bytes,
                                             embed_word persistent)
{
    static void (*const tiers[2])(SeriesCellularum *, embed_word) = {carcer_tier_none, carcer_tier_counted};
    CellOwner *const record = carcer_owner_record(owner);
    // Explicit cast reads the count before the add, embed_word's width, as the bytes it holds
    const embed_word in_use = (embed_word)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg,
                                                     .word = &record->in_use, .value = bytes) +
                              bytes;

    (void)EMBED_CALL(embed_atomic_word_table.raise, EmbedAtomicWordRaiseCfg, .word = &record->high_water,
                     .value = in_use);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &series->in_use,
                     .value = bytes);
    tiers[persistent & 1u](series, bytes);
}

/**
 * @brief Takes a cell's payload off its owner and the cellblock's totals.
 *
 * @param[in,out] series  Cellblock the cell is in [BORROWS].
 * @param[in]     owner      The owner [BORROWS].
 * @param[in]     bytes      The payload bytes.
 * @param[in]     persistent Every bit set where the cell lies in the persistent tier.
 */
EMBED_HOST_DEVICE static void carcer_uncounted(SeriesCellularum *series, const CellOwner *owner, embed_word bytes,
                                               embed_word persistent)
{
    static void (*const tiers[2])(SeriesCellularum *, embed_word) = {carcer_tier_none, carcer_tier_uncounted};

    (void)EMBED_CALL(embed_atomic_word_table.fetch_sub, EmbedAtomicWordFetchSubCfg,
                     .word = &carcer_owner_record(owner)->in_use, .value = bytes);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_sub, EmbedAtomicWordFetchSubCfg, .word = &series->in_use,
                     .value = bytes);
    tiers[persistent & 1u](series, bytes);
}

/** @brief The row of a count table a refused take or a cell counted off already takes: nothing counted. */
EMBED_HOST_DEVICE static void carcer_count_none(SeriesCellularum *series, // NOSONAR
                                                const CellOwner *owner, embed_word bytes, embed_word persistent)
{
    (void)series;
    (void)owner;
    (void)bytes;
    (void)persistent;
}

/**
 * @brief Takes the cell at off off the owner its owner word names, once.
 *
 * @param[in,out] series  Cellblock the cell sits in [BORROWS].
 * @param[in]     off        The cell's offset.
 * @param[in]     size       Its payload size.
 * @param[in]     persistent Every bit set where the cell lies in the persistent tier.
 * @param[in]     permit     Every bit set for a claim, none for a claim that touches nothing.
 * @note One fetch-or sets the completion bit on the owner word, or on the sink where the claim has no permit.
 *       The context whose fetch-or found the bit clear counts the cell off: two gives that reach the same cell
 *       count it off once between them. A word that names no owner counts off the record counted by none.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_foot_claimed(SeriesCellularum *series, embed_word off, embed_word size,
                                                        embed_word persistent, embed_word permit)
{
    static void (*const counts[2])(SeriesCellularum *, const CellOwner *, embed_word, embed_word) = {carcer_count_none,
                                                                                                     carcer_uncounted};
    const embed_atomic_word_value was =
        EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg,
                   .word = carcer_word_picked(series, permit, carcer_foot_of(off, size)),
                   .value = MMGR_OWNER_COMPLETE & carcer_atomic_mask(permit));
    const embed_word first =
        permit & carcer_all((was & MMGR_OWNER_COMPLETE) == 0u) & carcer_all(carcer_owner_place(was) != 0u);

    counts[first & 1u](series, carcer_owner_at(carcer_owner_place(was)), size, persistent);
}

/**
 * @brief A wake of nothing, the row of the wake table a clear sleeper flag takes.
 *
 * @param[in] args The word, as EmbedWordWakeCfg holds it [BORROWS].
 */
EMBED_HOST_DEVICE static void carcer_wake_none(const EmbedWordWakeCfg *args)
{
    (void)args;
}

/**
 * @brief The boundaries settled with the cellblock closed: each tier's overrun taken back off its boundary and
 *        zeroed, by plain stores.
 *
 * @param[in,out] series Cellblock to settle [BORROWS].
 * @note The writer's path, the first step of every exclusive section. With every pass drained, the persistent end
 *       is the chain's end plus the persistent overrun. The overrun is the bytes of every bump the gap refused
 *       since the last settle. The temporary top is the chain's start less the temporary overrun. The stores put
 *       each boundary
 *       at its chain, and docs/concepts/locus-carcerum-algorithm.md states the invariant and its proof.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_settled(SeriesCellularum *series)
{
    const embed_atomic_word_value word =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds);
    const embed_word end = carcer_bounds_end(word);
    const embed_word top = carcer_bounds_top(word);
    // Explicit casts read the words as the byte counts they hold
    const embed_word over_end = (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                                       .word = &series->persistent_overrun);
    const embed_word over_top = (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                                       .word = &series->temporary_overrun);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->bounds,
               .value = carcer_bounds(end - over_end, top + over_top));
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->persistent_overrun,
               .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->temporary_overrun, .value = 0u);
}

/**
 * @brief The cellblock closed to passes. The closed bit taken with one fetch-or, and a backoff step on the word for
 *        each fetch-or that found it taken. Every pass begun before the drain waited out.
 *
 * @param[in,out] series Cellblock to close [BORROWS].
 * @return               The closed word as the fetch-or that took the bit read it. The writer holds its frames until
 *                       it opens: only the writer changes them (Banks.writer_reads_current).
 * @note The writer's path. A pass that badges in after this reads the closed bit and touches nothing. The drain
 *       waits on a pass that badged in before. Two writers take turns on the bit. The boundaries settle once
 *       the drain is over, and every exclusive section reads each at its chain.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_shut(SeriesCellularum *series)
{
    EmbedTurnstileBackoff backoff;
    embed_atomic_word_value previous_word = EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg,
                                                       .word = &series->closed, .value = CARCER_CLOSED);

    EMBED_CALL(embed_turnstile_table.backoff_begin, EmbedTurnstileBackoffBeginCfg, .backoff = &backoff);
    while ((previous_word & CARCER_CLOSED) != 0u)
    {
        EMBED_CALL(embed_turnstile_table.backoff_step, EmbedTurnstileBackoffStepCfg, .word = &series->closed,
                   .old_value = previous_word, .sleeper_bit = CARCER_CLOSED_SLEEPERS, .backoff = &backoff,
                   .sleep_allowed = EMBED_TRUE);
        previous_word = EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg, .word = &series->closed,
                                   .value = CARCER_CLOSED);
    }
    // A full fence between the closed bit taken and the headers the writer reads. A give that stores a header free
    // and then reads the closed bit clear has its store visible to every walk after this
    EMBED_ATOMIC_ORDERED();
    EMBED_CALL(embed_turnstile_table.drain, EmbedTurnstilesDrainCfg, .set = &series->turnstiles);
    carcer_settled(series);
    return previous_word;
}

EMBED_HOST_DEVICE static void carcer_owed_trimmed(SeriesCellularum *series, embed_atomic_word_value held);

/**
 * @brief The cellblock opened to passes again. The trims the word owes taken with one fetch-and and run, then the
 *        closed bit and the sleeper flag cleared with a second fetch-and. The sleepers on the word woken where
 *        the flag was.
 *
 * @param[in,out] series Cellblock to open, its closed bit this context's [BORROWS].
 * @note A give that finds the cellblock closed sets its tier's trim bit and leaves; the writer with the bit runs
 *       the trim here. A give that sets its bit after the first fetch-and leaves it on the open word. The next
 *       take or reading of the gap runs it (carcer_owed_serviced). The open is one pass with no retry: no stream
 *       of gives holds a writer back. A give that finds the bit clear holds the cellblock itself.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_opened(SeriesCellularum *series)
{
    static void (*const wakes[2])(const EmbedWordWakeCfg *) = {carcer_wake_none, embed_word_wake};
    const embed_atomic_word_value taken = EMBED_CALL(embed_atomic_word_table.fetch_and, EmbedAtomicWordFetchAndCfg,
                                                     .word = &series->closed, .value = ~CARCER_TRIM_PENDING);

    // A full fence between the trim bits taken and the headers the trim reads, as in carcer_shut. The word the
    // fetch-and read holds the frames as the writer holds them, and the trim reads its frames there
    EMBED_ATOMIC_ORDERED();
    carcer_owed_trimmed(series, taken);
    const embed_atomic_word_value was =
        EMBED_CALL(embed_atomic_word_table.fetch_and, EmbedAtomicWordFetchAndCfg, .word = &series->closed,
                   .value = ~(CARCER_CLOSED | CARCER_CLOSED_SLEEPERS));
    EMBED_CALL(wakes[(was >> 1u) & 1u], EmbedWordWakeCfg, .word = &series->closed);
}

/** @brief A run of nothing, the row of the service table a word with no trim owed takes. */
EMBED_HOST_DEVICE static void carcer_owed_none(SeriesCellularum *series) // NOSONAR
{
    (void)series;
}

/** @brief The trims a word owes, run: the cellblock shut and opened, and the open takes the trim bits and runs them. */
EMBED_HOST_DEVICE static void carcer_owed_run(SeriesCellularum *series)
{
    (void)carcer_shut(series);
    carcer_opened(series);
}

/**
 * @brief The trims owed on the closed word run before a take or a reading of the gap.
 *
 * @param[in,out] series Cellblock to serve [BORROWS].
 * @note A give that sets its trim bit after a writer took the bits leaves it on the open word. The next context
 *       through runs that trim here, and every take reads a boundary with every owed trim run. One load where
 *       no trim is due. A bit set while a writer holds the cellblock waits for that writer's open first.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_owed_serviced(SeriesCellularum *series)
{
    static void (*const runs[2])(SeriesCellularum *) = {carcer_owed_none, carcer_owed_run};
    const embed_atomic_word_value word =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->closed);

    runs[(unsigned int)((word & CARCER_TRIM_PENDING) != 0u)](series);
}

/**
 * @brief The work a pass does, once it holds its lane. Its arguments, and a permit mask. The mask is every bit
 *        set where the work may touch the cellblock and none where it positions its words on the sink.
 *
 * @param[in,out] series  Cellblock the pass is through [BORROWS].
 * @param[in]     context The work's arguments [BORROWS].
 * @param[in]     permit  Every bit set for the work, none for a pass that found the cellblock closed or no lane.
 * @param[in]     frames  The closed word as the pass's one read found it. Its frames hold still for the pass
 *                        (Banks.pass_reads_current).
 * @return                The work's answer as an integer, 0 where the permit was none.
 */
typedef embed_address (*CarcerWork)(SeriesCellularum *series, const void *context, embed_word permit,
                                    embed_atomic_word_value frames);

/** @brief One row of touches, counted to a lane: its key and its touches. */
typedef struct
{
    embed_atomic_word key;     /**< The badge id plus one, CARCER_ROW_OTHERS for the last row, zero where unused. */
    embed_atomic_word touches; /**< The passes through the lane. */
} CarcerTouchRow;

/** @brief The key of the row that counts every lane past the others. */
#define CARCER_ROW_OTHERS (~(embed_atomic_word_value)0u)

/**
 * @brief One movable cell's place in the translation table: the mutable word its const identity points at.
 *
 * @note word is the offset of the cell's payload in the cellblock, zero where the entry is free. No payload lies
 *       at offset zero, since a cell's header is ahead of it.
 */
struct CarcerMovableEntry
{
    embed_atomic_word word; /**< Where the cell is. */
};

EMBED_STATIC_ASSERT(EMBED_SIZEOF(CarcerMovableEntry) == EMBED_SIZEOF(embed_atomic_word),
                    "CarcerMovableEntry is not the one word MMGR_MOVABLE_STORAGE_BYTES counts");
EMBED_STATIC_ASSERT(EMBED_SIZEOF(CarcerTouchRow) == (2u * EMBED_SIZEOF(embed_atomic_word)),
                    "CarcerTouchRow is not the two words MMGR_MOVABLE_STORAGE_BYTES counts");

/**
 * @brief The movable option's state, at the start of the storage the program gave.
 *
 * @note claimed is one bit an entry, set while the entry names a cell. The bits past cells in its last word stay
 *       set for good. The member lowest is the word of claimed a claim's search starts at, lowered by each
 *       release. The member named is one past the highest entry named, which bounds the mover's reads.
 */
typedef struct
{
    CarcerMovableEntry *entry;     /**< The table. */
    embed_word cells;              /**< Entries at entry. */
    embed_atomic_word *claimed;    /**< One bit an entry, set while it names a cell. */
    embed_word claimed_words;      /**< Words at claimed. */
    embed_atomic_word lowest;      /**< The word of claimed a search starts at. */
    embed_atomic_word named;       /**< One past the highest entry named. */
    CarcerTouchRow *row;           /**< The rows of touches, one a lane, the last for the lanes past them. */
    embed_word rows;               /**< Rows at row. */
    embed_word width;              /**< The lanes open bound the mover reads the cellblock quiet under. */
    embed_atomic_word passes;      /**< Passes through the turnstiles, which the mover reads as pressure. */
    embed_bool wipes;              /**< Whether a cell left behind gets a zero fill first. */
    embed_word (*thread_id)(void); /**< The id of the thread that calls, for the badge of a pass with no owner. */
    embed_bool (*thread_wait)(embed_u32); /**< The mover's sleep. */
    void (*thread_yield)(void);           /**< What the mover calls between moves. */
    void (*thread_moving)(embed_bool);    /**< Told as a sort's moves start and end. */
} CarcerMovable;

EMBED_STATIC_ASSERT(EMBED_SIZEOF(CarcerMovable) <= MMGR_MOVABLE_HEAD_BYTES,
                    "CarcerMovable has outgrown MMGR_MOVABLE_HEAD_BYTES");

EMBED_HOST_DEVICE static embed_word carcer_thread_none(void);
EMBED_HOST_DEVICE static void carcer_yield_none(void);
EMBED_HOST_DEVICE static void carcer_moving_none(embed_bool moving);

/**
 * @brief An entry that names no cell, where a call with no cell reads.
 *
 * @note EMBED_PASS_MEMORY gives each pass of nvcc its own copy of this entry and of the three objects below it.
 */
static EMBED_PASS_MEMORY CarcerMovableEntry carcer_entry_none = {EMBED_ATOMIC_INIT(0u)};

/** @brief The claim word of the option with none, where a release with no cell clears nothing. */
static EMBED_PASS_MEMORY embed_atomic_word carcer_claimed_none = EMBED_ATOMIC_INIT(0u);

/** @brief A row of touches no lane counts to, where a reader past the rows reads. */
static EMBED_PASS_MEMORY CarcerTouchRow carcer_row_none = {EMBED_ATOMIC_INIT(0u), EMBED_ATOMIC_INIT(0u)};

/**
 * @brief The option a cellblock with none reads. Its table is the entry of none and the claim word of none, and
 *        its rows the row of none. So a release with no cell and a reader of the rows index an object, with a
 *        width of none and calls of nothing.
 */
static EMBED_PASS_MEMORY CarcerMovable carcer_movable_none = {&carcer_entry_none,
                                                              0u,
                                                              &carcer_claimed_none,
                                                              0u,
                                                              EMBED_ATOMIC_INIT(0u),
                                                              EMBED_ATOMIC_INIT(0u),
                                                              &carcer_row_none,
                                                              0u,
                                                              0u,
                                                              EMBED_ATOMIC_INIT(0u),
                                                              EMBED_FALSE,
                                                              carcer_thread_none,
                                                              EMBED_NULL,
                                                              carcer_yield_none,
                                                              carcer_moving_none};

/**
 * @brief A cellblock's movable option.
 *
 * @param[in] series Cellblock to read [BORROWS].
 * @return           The option's state, or EMBED_NULL without it [BORROWS].
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerMovable *carcer_movable_of(const SeriesCellularum *series)
{
    // Explicit casts read the word's integer back as the address it holds
    return (CarcerMovable *)(embed_address)EMBED_CALL(embed_atomic_uptr_table.load, EmbedAtomicUptrLoadCfg,
                                                      .word = &series->movable);
}

/** @brief The option's row a lane touches: the lane's own, or the last for a lane past the rows. */
EMBED_HOST_DEVICE static void carcer_touched(CarcerMovable *movable, unsigned int at, embed_atomic_word_value id)
{
    const embed_word last = (embed_word)(movable->rows - 1u);
    const embed_word past = carcer_all((embed_word)at >= last);
    CarcerTouchRow *const row = &movable->row[carcer_pick(past, last, (embed_word)at)];

    // Explicit cast carries the id into the word the key holds it in
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &row->key,
               .value = (past != 0u) ? CARCER_ROW_OTHERS : ((embed_atomic_word_value)id + 1u));
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &row->touches, .value = 1u);
}

/** @brief The row of the touch table an option with no rows takes. */
EMBED_HOST_DEVICE static void carcer_touched_none(CarcerMovable *movable, // NOSONAR
                                                  unsigned int at, embed_atomic_word_value id)
{
    (void)movable;
    (void)at;
    (void)id;
}

/** @brief One pass counted to the option, for the mover's reading of pressure. */
EMBED_HOST_DEVICE static void carcer_pass_counted(CarcerMovable *movable)
{
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &movable->passes,
                     .value = 1u);
}

/** @brief The row of the count table a cellblock with no option takes. */
EMBED_HOST_DEVICE static void carcer_pass_counted_none(CarcerMovable *movable) // NOSONAR
{
    (void)movable;
}

/**
 * @brief One pass: an entry at the lane of the caller's address, the closed bit read, the work done with the permit
 *        the bit allows. Then the lane let go.
 *
 * @param[in,out] series  Cellblock the pass is through [BORROWS].
 * @param[in]     id      The pass's id for the movable option's touch rows: an owner's place, or a thread's id.
 * @param[in]     work    The work [BORROWS].
 * @param[in]     context Its arguments [BORROWS].
 * @param[out]    missed  Every bit set where the pass found the cellblock closed [BORROWS].
 * @return                The work's answer, 0 where the pass missed.
 * @note The entry's address is `missed`, a word on the caller's stack. Each thread's stack has its own place, so the
 *       threads start at lanes of their own, and the entry spills where a lane is busy.
 * @note The permit is the closed bit as read after the entry. That drain waits on a pass that entered before it
 *       read the lanes; one that entered after reads the closed bit. The same read gives the work its frames.
 */
EMBED_HOST_DEVICE static embed_address carcer_attempted(SeriesCellularum *series, embed_atomic_word_value id,
                                                        CarcerWork work, const void *context, embed_word *missed)
{
    static void (*const touches[2])(CarcerMovable *, unsigned int, embed_atomic_word_value) = {carcer_touched_none,
                                                                                               carcer_touched};
    static void (*const counts[2])(CarcerMovable *) = {carcer_pass_counted_none, carcer_pass_counted};
    // Explicit cast carries the address of the caller's word as the entry's integer
    const unsigned int at = EMBED_CALL(embed_turnstile_table.enter, EmbedTurnstileEnterCfg, .set = &series->turnstiles,
                                       .address = (embed_atomic_uptr_value)(embed_address)missed);
    const embed_atomic_word_value frames =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->closed);
    const embed_word closed = carcer_all((frames & CARCER_CLOSED) != 0u);
    const embed_word permit = ~closed;
    CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has = permit & carcer_all(movable != EMBED_NULL);
    CarcerMovable *const option = (CarcerMovable *)carcer_pick_at(has, movable, &carcer_movable_none);
    const embed_word has_rows = has & carcer_all(option->rows != 0u);

    counts[has & 1u](option);
    touches[has_rows & 1u](option, at, id);
    const embed_address answer = work(series, context, permit, frames);

    EMBED_CALL(embed_turnstile_table.leave, EmbedTurnstileLeaveCfg, .set = &series->turnstiles, .place = at);
    *missed = ~permit;
    return answer;
}

/**
 * @brief Work carried through the turnstiles: one pass, and for a pass that missed, a backoff step on the closed
 *        word and the entry again. That repeats until a pass lands.
 *
 * @param[in,out] series  Cellblock the work is on [BORROWS].
 * @param[in]     id      The pass's id for the touch rows.
 * @param[in]     work    The work [BORROWS].
 * @param[in]     context Its arguments [BORROWS].
 * @return                The work's answer.
 * @note The hot path is a single pass. A miss is a cellblock closed to a writer, and the reader enters again after
 *       a backoff step. The step is a pause inside the first unit, then a sleep on the closed word that doubles to
 *       its ceiling. The writer's open wakes the sleep. The sleep comes only where the word read holds the closed bit;
 *       a miss on an open word is a pause alone.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address carcer_passed(SeriesCellularum *series, embed_atomic_word_value id,
                                                           CarcerWork work, const void *context)
{
    EmbedTurnstileBackoff backoff;
    embed_word missed = 0u;
    embed_address answer = carcer_attempted(series, id, work, context, &missed);

    EMBED_CALL(embed_turnstile_table.backoff_begin, EmbedTurnstileBackoffBeginCfg, .backoff = &backoff);
    while (missed != 0u)
    {
        // The sleep needs the closed bit in the value read. A writer's open wakes only a word it closed, and a value
        // read open has no writer to wake it (Sleep.lean). A miss on an open word pauses and tries again.
        const embed_atomic_word_value closed_word =
            EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->closed);
        // Explicit cast narrows the test of the closed bit to the embed_bool container
        const embed_bool sleep_allowed = (embed_bool)((closed_word & CARCER_CLOSED) != 0u);

        EMBED_CALL(embed_turnstile_table.backoff_step, EmbedTurnstileBackoffStepCfg, .word = &series->closed,
                   .old_value = closed_word, .sleeper_bit = CARCER_CLOSED_SLEEPERS, .backoff = &backoff,
                   .sleep_allowed = sleep_allowed);
        answer = carcer_attempted(series, id, work, context, &missed);
    }
    return answer;
}

/** @brief The arguments of a take. */
typedef struct
{
    embed_word want;        /**< Payload wanted, rounded. */
    const CellOwner *owner; /**< The owner the cell counts to, listed [BORROWS]. */
    embed_word down;        /**< Every bit set for the tier that grows down. */
    embed_word permit;      /**< Every bit set for a take, none for one refused ahead of the pass. */
    embed_word region;      /**< The region a temporary take goes to, 0 where the temporary tier is one stack. */
} CarcerTakeCtx;

/**
 * @brief Lays a cell's two words and counts it, where a mask holds; on the sink and to nothing where it is clear.
 *
 * @param[in,out] series  Cellblock the cell lies in [BORROWS].
 * @param[in]     taken      Every bit set for a cell.
 * @param[in]     off        The cell's offset.
 * @param[in]     size       Its payload size.
 * @param[in]     owner      The owner it counts to [BORROWS].
 * @param[in]     persistent Every bit set where the cell lies in the persistent tier.
 * @return                   The payload's address as an integer, 0 where the mask is clear.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address carcer_positioned(SeriesCellularum *series, embed_word taken,
                                                               embed_word off, embed_word size, const CellOwner *owner,
                                                               embed_word persistent)
{
    static void (*const counts[2])(SeriesCellularum *, const CellOwner *, embed_word, embed_word) = {carcer_count_none,
                                                                                                     carcer_counted};

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, taken, carcer_foot_of(off, size)), .value = carcer_owner_word(owner));
    // Explicit cast carries the tier's mask into the header's width, which is embed_word's
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = carcer_word_picked(series, taken, off),
               .value = carcer_word(size, CARCER_BUSY | (CARCER_DOWNWARD & (embed_atomic_word_value)~persistent)));
    counts[taken & 1u](series, owner, size, persistent);
    // Explicit cast carries the base as the integer the offset adds to and the mask works on. A refused bump's
    // offset lies past the cellblock, and the sum is an integer's, never a pointer's
    return ((embed_address)series->base + off + CARCER_WORD) & carcer_address_mask(taken);
}

/**
 * @brief Raises the high-water mark of the tier a take moved, where the build tracks one.
 *
 * @param[in,out] series Cellblock to record against [BORROWS].
 * @param[in]     end    The persistent end after the take.
 * @param[in]     top    The temporary top after the take.
 * @note Where the build tracks none, the arm reads its arguments and does nothing, and its cellblock is const.
 */
#if MMGR_ENABLE_HW_MEM_CAPACITY_CB
EMBED_HOST_DEVICE EMBED_INLINE void carcer_marked(SeriesCellularum *series, embed_word end, embed_word top)
{
    (void)EMBED_CALL(embed_atomic_word_table.raise, EmbedAtomicWordRaiseCfg, .word = &series->persistent_high_water,
                     .value = end);
    (void)EMBED_CALL(embed_atomic_word_table.raise, EmbedAtomicWordRaiseCfg, .word = &series->temporary_high_water,
                     .value = series->size - top);
}
#else
EMBED_HOST_DEVICE EMBED_INLINE void carcer_marked(const SeriesCellularum *series, embed_word end, embed_word top)
{
    (void)series;
    (void)end;
    (void)top;
}
#endif

/**
 * @brief A take out of the gap, the work of a pass. The tier's boundary bumped by one fetch-add, and the room read
 *        off the other boundary. The bump's bytes added to the tier's overrun where the gap could not meet it,
 *        and the cell's words positioned.
 *
 * @param[in,out] series  Cellblock to take from [BORROWS].
 * @param[in]     context The take's arguments [BORROWS].
 * @param[in]     permit  Every bit set for the take, none for a pass that positions its words on the sink.
 * @return                The payload's address as an integer, 0 where the gap could not meet the take.
 * @note The upward tier's end moves by the cell's bytes and the downward tier's top by their negation, one
 *       fetch-add either way. The cell is the bytes the bump covered: from the old end upward, or from the new
 *       top upward. A refused bump moves nothing back: the boundary stays where the bump moved it. The bytes go
 *       on the tier's overrun by one more fetch-add, 0 for a bump that landed.
 * @note The room is the other boundary as read after the bump. A cell that crosses it answers 0, as does a bump
 *       that wrapped below its frame. So does a temporary position read past MMGR_CARCER_BYTES_MAX, which is a bump
 *       down wrapped. Between writers a boundary only moves toward the other, and every bump of the tier after a
 *       refused one fails too. The writer the refused take goes on to settles the boundary first.
 *       docs/concepts/locus-carcerum-algorithm.md states the invariant and its proof.
 * @note Each boundary is its frame's base and its position. The pass reads the frames off the closed word, and they
 *       hold still until it leaves its lane. The room compares offsets in the pool, and the wrap tests compare
 *       positions. Banks.lean proves the bump in its frames.
 */
EMBED_HOST_DEVICE static embed_address carcer_bumped(SeriesCellularum *series, const void *context, embed_word permit,
                                                     embed_atomic_word_value frames)
{
    const CarcerTakeCtx *const take = (const CarcerTakeCtx *)context;
    const embed_word down = take->down;
    const embed_word up = ~down;
    // The word read ahead. A bump up whose position already is past MMGR_CARCER_BYTES_MAX moves nothing. The
    // bumps a round refuses move the end into the half's headroom and never carry into the top's half. A want past
    // MMGR_CARCER_WANT_MAX goes to the writer's path unmoved, which bounds what the bumps in flight add
    const embed_atomic_word_value ahead =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds);
    const embed_word within = carcer_all(take->want <= MMGR_CARCER_WANT_MAX) &
                              (down | carcer_all(carcer_bounds_end(ahead) <= MMGR_CARCER_BYTES_MAX));
    const embed_word allowed = permit & take->permit & within;
    const embed_word need = (CARCER_HDR + take->want) & allowed;
    // Explicit casts carry the need into the word. A bump up adds it to the low half. A bump down takes it off the
    // high half, where a borrow leaves the word and the low half is
    const embed_atomic_word_value moved = (down != 0u) ? ((embed_atomic_word_value)0u - (embed_atomic_word_value)need)
                                                             << MMGR_CARCER_HALF_BITS
                                                       : (embed_atomic_word_value)need;
    embed_atomic_word *const overrun =
        (embed_atomic_word *)carcer_pick_at(down, &series->temporary_overrun, &series->persistent_overrun);
    // the frames of the pass's one read, which hold still while the pass holds its lane: the writer drains every
    // pass before it moves them
    const embed_word own_base = carcer_pick(down, carcer_top_base(frames), carcer_end_base(frames));
    const embed_word other_base = carcer_pick(down, carcer_end_base(frames), carcer_top_base(frames));
    // the one fetch-add: the bump's own position moved, and the other read as it was at that same instant
    const embed_atomic_word_value word = EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg,
                                                    .word = &series->bounds, .value = moved);
    const embed_word end_was = carcer_bounds_end(word);
    const embed_word top_was = carcer_bounds_top(word);
    const embed_word was_at = carcer_pick(down, top_was, end_was);
    const embed_word across_at = carcer_pick(down, end_was, top_was);
    const embed_word now_at = carcer_pick(down, top_was - need, end_was + need);
    const embed_word was = own_base + was_at;
    const embed_word across = other_base + across_at;
    const embed_word now = own_base + now_at;
    // A temporary position past MMGR_CARCER_BYTES_MAX is a bump down wrapped below its frame: no room either way. A
    // boundary past the cellblock's size holds no cell, whatever the words read
    const embed_word fits_up = carcer_all(now <= across) & carcer_all(now_at >= was_at) &
                               carcer_all(across_at <= MMGR_CARCER_BYTES_MAX) & carcer_all(across <= series->size);
    const embed_word fits_down = carcer_all(now >= across) & carcer_all(now_at <= was_at) &
                                 carcer_all(now_at <= MMGR_CARCER_BYTES_MAX) & carcer_all(now <= series->size);
    const embed_word taken = allowed & ((fits_up & up) | (fits_down & down));
    const embed_word off = carcer_pick(down, now, was);

    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = overrun,
                     .value = need & ~taken);
    carcer_marked(series, carcer_pick(taken & up, now, 0u), carcer_pick(taken & down, now, series->size));
    return carcer_positioned(series, taken, off, take->want, take->owner, up);
}

#if MMGR_CARCER_REGIONS > 0u
/**
 * @brief A take out of a region, the work of a pass. The region's depth bumped by one fetch-add, the bump taken
 *        back by one fetch-sub where the region cannot hold it, and the cell's words positioned.
 *
 * @param[in,out] series  Cellblock to take from [BORROWS].
 * @param[in]     context The take's arguments, its region the thread's own [BORROWS].
 * @param[in]     permit  Every bit set for the take, none for a pass that positions its words on the sink.
 * @return                The payload's address as an integer, 0 where the region could not hold the take.
 * @note The region's depth never passes MMGR_CARCER_REGION_BYTES. A bump past it goes back before the pass ends,
 *       so a writer that drains the passes reads every depth exact. The take then goes on to the writer's path,
 *       which sweeps the region alone. A bump that another bump in flight pushed past the size goes back the same
 *       way, and finds its room on the writer's path. Regions.lean proves the bound.
 */
EMBED_HOST_DEVICE static embed_address carcer_region_bumped(SeriesCellularum *series, const void *context,
                                                            embed_word permit, embed_atomic_word_value frames)
{
    const CarcerTakeCtx *const take = (const CarcerTakeCtx *)context;

    (void)frames;
    const embed_word allowed = permit & take->permit;
    const embed_word need = (CARCER_HDR + take->want) & allowed;
    embed_atomic_word *const depth = &series->regions[take->region].depth;
    // Explicit cast reads the depth before the bump, embed_word's width, as the bytes it holds
    const embed_word was = (embed_word)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg,
                                                  .word = depth, .value = need);
    const embed_word now = was + need;
    const embed_word taken = allowed & carcer_all(now <= carcer_region_bytes(take->region));
    const embed_word off = (carcer_region_end(series, take->region) - now) & taken;

    (void)EMBED_CALL(embed_atomic_word_table.fetch_sub, EmbedAtomicWordFetchSubCfg, .word = depth,
                     .value = need & ~taken);
    carcer_marked(series, 0u, series->size - (now & taken));
    return carcer_positioned(series, taken, off, take->want, take->owner, 0u);
}
#endif

/**
 * @brief What one walk of a tier found: a free run that holds the take, and the tier's boundary after the walk.
 */
typedef struct
{
    embed_word found;             /**< Every bit set where a run went to the take. */
    embed_word at;                /**< The run's offset. */
    embed_word size;              /**< The run's payload size, its cells merged. */
    embed_word boundary;          /**< The tier's boundary after the walk: the free run at it returned to the gap. */
    embed_atomic_word_value busy; /**< The payload of the cells the walk read busy. */
} CarcerSweep;

/**
 * @brief One walk of a tier with the cellblock closed. Every run of free cells merged into one free cell. The run
 *        that holds want farthest from the gap and lies below an offset taken. The free run at the tier's
 *        boundary returned to the gap.
 *
 * @param[in,out] series Cellblock to walk [BORROWS].
 * @param[in]     want   Payload wanted, rounded.
 * @param[in]     below  The offset the run taken must end at or below.
 * @param[in]     down   Every bit set for the tier that grows down, none for the tier that grows up.
 * @param[in]     permit Every bit set for the walk, none for a walk that reads nothing and takes nothing.
 * @return               What the walk found.
 * @note The writer's path, with no pass under way: every header read is a positioned cell's, and every store is plain.
 *       The two tiers are one algorithm with the base at opposite ends.
 * @note The persistent tier lies from offset 0 to the end, its base at 0. Its take is the first run that fits,
 *       and the free run that reaches the end goes back to the gap. The end moves down to its offset.
 * @note The temporary tier lies from the top to the cellblock's size, its base at the size. Its take is the last
 *       run that fits, and the free run that starts at the top goes back to the gap. The top moves up to its end.
 * @note The loop steps a cell at a time and its body holds no branch. A busy cell closes the run before it, and
 *       the run goes down as one free cell on its own offset or on the sink. Both walks have proofs in
 *       theory/locus_carcerum/LocusCarcerum/Layout.lean and Temporary.lean.
 * @warning Costs the tier's cells. Reached only where the gap could not meet a take, by a trim a give owes, and by
 *          the mover.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerSweep carcer_swept_between(SeriesCellularum *series, embed_word want,
                                                                embed_word below, embed_word down, embed_word permit,
                                                                embed_word from, embed_word to)
{
    const embed_word walked = to & permit;
    embed_word off = from;
    embed_word run_at = 0u;
    embed_word run_size = 0u;
    CarcerSweep sweep = {0u, 0u, 0u, from | (to & ~down), 0u};

    while (off < walked)
    {
        const embed_atomic_word_value word =
            EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = carcer_word_at(series, off));
        const embed_word size = carcer_word_size(word);
        const embed_word free = carcer_all(carcer_word_state(word) == CARCER_FREE);
        const embed_word open = carcer_all(run_size != 0u);
        const embed_word closes = ~free & open;
        // a closed run at the tier's boundary, the downward tier's run from the top, returns to the gap. The boundary
        // moves to the busy cell that closed it. Any other closed run goes down as one free cell
        const embed_word returns = closes & down & carcer_all(run_at == from);
        const embed_word positions = closes & ~returns;
        const embed_word takes =
            positions & (down | ~sweep.found) & carcer_all(run_size >= want) & carcer_all(off <= below);

        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, positions, carcer_foot_of(run_at, run_size)), .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, positions, run_at), .value = carcer_word(run_size, CARCER_FREE));
        sweep.at = carcer_pick(takes, run_at, sweep.at);
        sweep.size = carcer_pick(takes, run_size, sweep.size);
        sweep.found |= takes;
        sweep.boundary = carcer_pick(returns, off, sweep.boundary);
        sweep.busy += size & ~free;
        run_at = carcer_pick(free & ~open, off, run_at);
        run_size = (embed_word)((run_size + size + (CARCER_HDR & open)) & free);
        off = carcer_end_of(off, size);
    }
    // the run open at the walk's end reaches the tier's far side. It returns to the gap where that side is the
    // boundary: the upward tier's end, or the downward tier's whole run from the top. It goes down where that
    // side is the base, the downward tier's run nearest the cellblock's size, which the take falls on where it fits
    const embed_word open_end = carcer_all(run_size != 0u);
    const embed_word returns_end = open_end & (~down | carcer_all(run_at == from));
    const embed_word positions_end = open_end & ~returns_end;
    const embed_word takes_end = positions_end & carcer_all(run_size >= want) & carcer_all(to <= below);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, positions_end, carcer_foot_of(run_at, run_size)), .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, positions_end, run_at), .value = carcer_word(run_size, CARCER_FREE));
    sweep.at = carcer_pick(takes_end, run_at, sweep.at);
    sweep.size = carcer_pick(takes_end, run_size, sweep.size);
    sweep.found |= takes_end;
    sweep.boundary = carcer_pick(returns_end, carcer_pick(down, to, run_at), sweep.boundary);
    return sweep;
}

/**
 * @brief One walk of a tier between its boundary and its base, as the boundary word holds them.
 *
 * @param[in,out] series Cellblock to walk [BORROWS].
 * @param[in]     held   The closed word as the writer holds it.
 * @param[in]     want   Payload wanted, rounded.
 * @param[in]     below  The offset the run taken must end at or below.
 * @param[in]     down   Every bit set for the tier that grows down, none for the tier that grows up.
 * @param[in]     permit Every bit set for the walk, none for a walk that reads nothing and takes nothing.
 * @return               What the walk found.
 * @note The persistent tier lies from offset 0 to the end. The temporary tier lies from the top to the size, or
 *       where the tier is regions, from the top to the regions' start, which holds no cell.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerSweep carcer_swept(SeriesCellularum *series, embed_atomic_word_value held,
                                                        embed_word want, embed_word below, embed_word down,
                                                        embed_word permit)
{
    const CarcerBounds bounds = carcer_bounds_at(
        held, EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds));
    const embed_word from = carcer_pick(down, bounds.top, 0u);
    const embed_word to = carcer_pick(down, series->size - MMGR_CARCER_REGION_AREA, bounds.end);

    return carcer_swept_between(series, want, below, down, permit, from, to);
}

#if MMGR_CARCER_REGIONS > 0u
/**
 * @brief Every region trimmed with the cellblock closed: each one's free runs merged, and the free run at its top
 *        returned to the region's gap.
 *
 * @param[in,out] series Cellblock to trim, its closed bit this context's [BORROWS].
 * @param[in]     held   The closed word as the writer holds it.
 * @param[in]     permit Every bit set for the trim, none for one that reads nothing and stores each depth as it is.
 * @return               The temporary top as the boundary word holds it, which the regions never move.
 * @note The writer's path. Every pass is drained, so each depth is exact, and the walk from a region's top to its
 *       end reads positioned cells alone.
 */
EMBED_HOST_DEVICE static embed_word carcer_down_trimmed(SeriesCellularum *series, embed_atomic_word_value held,
                                                        embed_word permit)
{
    embed_word region;

    for (region = 0u; region < MMGR_CARCER_REGION_COUNT; region++)
    {
        const embed_word end = carcer_region_end(series, region);
        const embed_word depth = carcer_region_depth(series, region);
        const CarcerSweep down =
            carcer_swept_between(series, MMGR_WORD_MAX, series->size, carcer_all(1), permit, end - depth, end);

        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->regions[region].depth,
                   .value = carcer_pick(permit, end - down.boundary, depth));
    }
    return carcer_bounds_at(held,
                            EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds))
        .top;
}
#else
/**
 * @brief The one temporary stack trimmed with the cellblock closed: its free runs merged, and the free run at the
 *        top returned to the gap.
 *
 * @param[in,out] series Cellblock to trim, its closed bit this context's [BORROWS].
 * @param[in]     held   The closed word as the writer holds it.
 * @param[in]     permit Every bit set for the trim, none for one that reads nothing and answers the top as it is.
 * @return               The temporary top after the trim.
 */
EMBED_HOST_DEVICE static embed_word carcer_down_trimmed(SeriesCellularum *series, embed_atomic_word_value held,
                                                        embed_word permit)
{
    return carcer_swept(series, held, MMGR_WORD_MAX, series->size, carcer_all(1), permit).boundary;
}
#endif

/**
 * @brief The trims a give left owed, with the cellblock closed: each tier swept where its bit holds, and both
 *        boundaries stored.
 *
 * @param[in,out] series Cellblock to trim, its closed bit this context's [BORROWS].
 * @param[in]     held   The closed word as the open's fetch-and read it: the trim bits it took, and the frames as
 *                       the writer holds them.
 * @note The writer's path, reached from carcer_opened with every pass drained. A word with no bit set walks
 *       nothing and stores the boundaries as they are.
 */
EMBED_HOST_DEVICE static void carcer_owed_trimmed(SeriesCellularum *series, embed_atomic_word_value held)
{
    const CarcerSweep up =
        carcer_swept(series, held, MMGR_WORD_MAX, series->size, 0u, carcer_all((held & CARCER_TRIM_PERSISTENT) != 0u));
    const embed_word top = carcer_down_trimmed(series, held, carcer_all((held & CARCER_TRIM_TEMPORARY) != 0u));

    (void)carcer_bounds_stored(series, held, up.boundary, top);
}

/** @brief Where a take lies over the run the walk found for it, and the payload it carries. */
typedef struct
{
    embed_word at;   /**< The cell's offset: the run's offset, or past the rest in the downward tier. */
    embed_word size; /**< The payload the take carries: want where the run splits, the whole run where it does not. */
} CarcerPlaced;

/**
 * @brief Lays a take over a free run the walk found for it. The run splits where its rest holds a cell of its
 *        own. The cell sits at the run's end away from the gap, and the rest stays free toward the gap.
 *
 * @param[in,out] series Cellblock the run lies in [BORROWS].
 * @param[in]     sweep  The run, found or not.
 * @param[in]     want   Payload wanted, rounded.
 * @param[in]     down   Every bit set for the tier that grows down.
 * @return               Where the cell lies and what it carries. That is want where the run splits, or the whole
 *                       run where it does not. Where the walk found no run, it is want at the run's offset.
 * @note The rest goes down as a free cell, its header and its owner word of none. It lands on the sink where the
 *       run does not split: above the cell in the upward tier, below it in the downward one.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerPlaced carcer_split(SeriesCellularum *series, CarcerSweep sweep, embed_word want,
                                                         embed_word down)
{
    const embed_word splits = sweep.found & carcer_all(sweep.size >= (want + CARCER_HDR + MMGR_CARCER_ALIGN));
    const embed_word rest_size = (embed_word)((sweep.size - want - CARCER_HDR) & splits);
    const embed_word rest_at = carcer_pick(down, sweep.at, carcer_end_of(sweep.at, want));
    const embed_word cell_at = carcer_pick(splits & down, (embed_word)(sweep.at + sweep.size - want), sweep.at);
    const CarcerPlaced placed = {cell_at, carcer_pick(sweep.found & ~splits, sweep.size, want)};

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, splits, carcer_foot_of(rest_at, rest_size)), .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, splits, rest_at), .value = carcer_word(rest_size, CARCER_FREE));
    return placed;
}

/**
 * @brief A take the gap could not meet, with the cellblock closed. Its tier swept for a free run, and its boundary
 *        trimmed of the free run at it. The gap read exactly, and bumped where it holds the take.
 *
 * @param[in,out] series Cellblock to take from [BORROWS].
 * @param[in]     take   The take's arguments: its want rounded, its owner, and its tier [BORROWS].
 * @return               The payload's address as an integer, 0 where no free run and no gap holds the take.
 * @note The writer's path, the same for both tiers. Both boundaries get plain stores: no pass is under way. The
 *       other tier's boundary is as the settle left it; the trims due to it run as the cellblock opens.
 */
EMBED_HOST_DEVICE static embed_address carcer_spilled(SeriesCellularum *series, const CarcerTakeCtx *take)
{
    const embed_word want = take->want;
    const CellOwner *const owner = take->owner;
    const embed_word down = take->down;
    const embed_word up = ~down;
    const embed_word need = CARCER_HDR + want;

    const embed_atomic_word_value held = carcer_shut(series);
    const CarcerSweep sweep = carcer_swept(series, held, want, series->size, down, carcer_all(1));
    const CarcerBounds bounds = carcer_bounds_at(
        held, EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds));
    const embed_word end = carcer_pick(down, bounds.end, sweep.boundary);
    const embed_word top = carcer_pick(down, sweep.boundary, bounds.top);
    const embed_word room = carcer_all(top >= end) & carcer_all((top - end) >= need) & ~sweep.found;
    const embed_word end_after = end + (need & room & up);
    const embed_word top_after = top - (need & room & down);
    const CarcerPlaced placed = carcer_split(series, sweep, want, down);
    const embed_word off = carcer_pick(sweep.found, placed.at, carcer_pick(down, top_after, end));

    (void)carcer_bounds_stored(series, held, end_after, top_after);
    carcer_marked(series, end_after, top_after);
    const embed_address prisoner = carcer_positioned(series, sweep.found | room, off, placed.size, owner, up);

    carcer_opened(series);
    return prisoner;
}

#if MMGR_CARCER_REGIONS > 0u
/**
 * @brief A take its region could not hold, with the cellblock closed. The region swept for a free run, and its top
 *        trimmed of the free run at it. The region's gap read exactly, and bumped where it holds the take.
 *
 * @param[in,out] series Cellblock to take from [BORROWS].
 * @param[in]     take   The take's arguments: its want rounded, its owner, and its region [BORROWS].
 * @return               The payload's address as an integer, 0 where no free run and no gap of the region holds it.
 * @note The writer's path, the spill of the temporary tier inside one region. The depth gets a plain store: no pass
 *       is under way. A take refused here changes no busy cell, as Regions.lean states.
 */
EMBED_HOST_DEVICE static embed_address carcer_region_spilled(SeriesCellularum *series, const CarcerTakeCtx *take)
{
    const embed_word want = take->want;
    const embed_word region = take->region;
    const embed_word need = CARCER_HDR + want;
    const embed_word end = carcer_region_end(series, region);

    (void)carcer_shut(series);
    const embed_word depth = carcer_region_depth(series, region);
    const CarcerSweep sweep =
        carcer_swept_between(series, want, series->size, carcer_all(1), carcer_all(1), end - depth, end);
    const embed_word top = sweep.boundary;
    const embed_word room = carcer_all(((end - top) + need) <= carcer_region_bytes(region)) & ~sweep.found;
    const embed_word top_after = top - (need & room);
    const CarcerPlaced placed = carcer_split(series, sweep, want, carcer_all(1));
    const embed_word off = carcer_pick(sweep.found, placed.at, top_after);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->regions[region].depth,
               .value = end - top_after);
    carcer_marked(series, 0u, series->size - (end - top_after));
    const embed_address prisoner = carcer_positioned(series, sweep.found | room, off, placed.size, take->owner, 0u);

    carcer_opened(series);
    return prisoner;
}
#endif

/** @brief The row of the spill table a take that landed in the gap takes. */
EMBED_HOST_DEVICE static embed_address carcer_spilled_none(SeriesCellularum *series, // NOSONAR
                                                           const CarcerTakeCtx *take)
{
    (void)series;
    (void)take;
    return 0u;
}

#if MMGR_CARCER_REGIONS > 0u
/**
 * @brief The large region's turn at a temporary take the thread's region refused: the bump and the spill again,
 *        in the large region.
 *
 * @param[in,out] series Cellblock to take from [BORROWS].
 * @param[in]     take   The take, its region the large one [BORROWS].
 * @return               The payload's address as an integer, 0 where the large region refused it as well.
 * @note The large region's bound is its own, as Regions.lean proves, so the fall through keeps every region
 *       within its size. A take the thread's region refuses lands here before it is refused for good.
 */
EMBED_HOST_DEVICE static embed_address carcer_large_tried(SeriesCellularum *series, const CarcerTakeCtx *take)
{
    static embed_address (*const spills[2])(SeriesCellularum *, const CarcerTakeCtx *) = {carcer_spilled_none,
                                                                                          carcer_region_spilled};
    // Explicit cast carries the owner's place as the badge's id
    const embed_address bumped =
        carcer_passed(series, (embed_atomic_word_value)take->owner->place, carcer_region_bumped, take);
    const embed_word spilled = take->permit & carcer_all(bumped == 0u);

    return bumped | spills[spilled & 1u](series, take);
}
#define CARCER_LARGE_TRIED carcer_large_tried
#else
#define CARCER_LARGE_TRIED carcer_spilled_none
#endif

/**
 * @brief The take both tiers and both security levels share. The owner tested, the bump through the turnstiles,
 *        and the exclusive path where the gap could not meet it.
 *
 * @param[in,out] series Cellblock to take from [BORROWS].
 * @param[in]     size   Bytes wanted.
 * @param[in]     owner  The owner named, or EMBED_NULL [BORROWS].
 * @param[in]     down   Every bit set for the tier that grows down.
 * @param[in]     permit Every bit set for a take, none for one refused ahead of this.
 * @return               The cell, or EMBED_NULL [RETURNS OWNERSHIP].
 * @note An owner not of the table permits nothing, and the pass runs on the record counted by none. A request over
 *       the cellblock's size permits nothing the same way, before the round. The size is at max
 *       MMGR_CARCER_POOL_BYTES_MAX, and the round and the header added to it never wrap. The exclusive path is a row of
 *       a two-row table, the row whether the bump answered a cell.
 * @note Where the temporary tier is regions, a temporary take goes to the region the thread's place selects, or to
 *       the large region where it does not fit a region's room. A take the thread's region refuses, bumped and
 *       swept, goes to the large region as well, and is refused where the large region refuses it or the build
 *       declares none. A take over the largest region's room permits nothing. The bump and the spill are the
 *       tier's rows of their tables, and the large region's turn is a row of its own.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *carcer_taken(SeriesCellularum *series, embed_word size, const CellOwner *owner,
                                                  embed_word down, embed_word permit)
{
    static const CarcerWork bumps[2] = {carcer_bumped, CARCER_DOWN_BUMP};
    static embed_address (*const spills[2][2])(SeriesCellularum *, const CarcerTakeCtx *) = {
        {carcer_spilled_none, carcer_spilled}, {carcer_spilled_none, CARCER_DOWN_SPILL}};
    static embed_address (*const larges[2])(SeriesCellularum *, const CarcerTakeCtx *) = {carcer_spilled_none,
                                                                                          CARCER_LARGE_TRIED};
    const embed_word want = carcer_want(size);
    // a size at or over the cellblock's permits nothing, and a cellblock not yet placed has size 0
    const embed_word listed = permit & carcer_all(mmgr_owner_listed(owner)) & carcer_all(size < series->size) &
                              (CARCER_DOWN_FITS(want) | ~down);
    const CellOwner *const safe =
        (const CellOwner *)carcer_pick_at(listed, carcer_owner_record(owner), &carcer_owner_none);
    const CarcerTakeCtx take = {want, safe, down, listed, carcer_region_of_place(want)};

    carcer_owed_serviced(series);
    // Explicit cast carries the owner's place as the badge's id
    const embed_address bumped = carcer_passed(series, (embed_atomic_word_value)safe->place, bumps[down & 1u], &take);
    const embed_word spilled = listed & carcer_all(bumped == 0u);
    const embed_address first = bumped | spills[down & 1u][spilled & 1u](series, &take);
    // The large region's turn. The thread's own region refused this temporary take, the build declares a large
    // region, and the take did not go there first
    const embed_word again = listed & down & carcer_all(first == 0u) &
                             carcer_all(take.region != (embed_word)MMGR_CARCER_REGIONS) &
                             carcer_all(MMGR_CARCER_LARGE_REGIONS != 0u);
    const CarcerTakeCtx large = {want, safe, down, listed, (embed_word)MMGR_CARCER_REGIONS};

    // Explicit cast reads the integer back as the address it holds
    return (void *)(first | larges[again & 1u](series, &large));
}

EMBED_HOST_DEVICE void *mmgr_persistent_buf_alloc(SeriesCellularum *series, embed_word size, const CellOwner *owner)
{
    return carcer_taken(series, size, owner, 0u, carcer_all(1));
}

EMBED_HOST_DEVICE void *mmgr_persistent_max_security_buf_alloc(SeriesCellularum *series, embed_word size,
                                                               const CellOwner *owner)
{
    return carcer_taken(series, size, owner, 0u, carcer_all(1));
}

EMBED_HOST_DEVICE void *mmgr_temporary_buf_alloc(SeriesCellularum *series, embed_word size, const CellOwner *owner)
{
    return carcer_taken(series, size, owner, carcer_all(1), carcer_all(1));
}

EMBED_HOST_DEVICE void *mmgr_temporary_max_security_buf_alloc(SeriesCellularum *series, embed_word size,
                                                              const CellOwner *owner)
{
    return carcer_taken(series, size, owner, carcer_all(1), carcer_all(1));
}

EMBED_HOST_DEVICE void mmgr_buf_zero(void *prisoner, embed_word size)
{
    // the run stores one machine word a step, and its boundary and its step are the word's width, which the cell
    // grain may exceed
    const embed_word width = EMBED_SIZEOF(embed_word);
    // Explicit cast takes the prisoner to a volatile byte pointer, the scope the edge walks use
    volatile embed_u8 *walk = (volatile embed_u8 *)prisoner;
    embed_word left = size;
    // Explicit casts take walk to embed_address for the alignment test, then that result to the embed_word that
    // carries edge
    embed_word edge = (embed_word)(((embed_address)walk) & (width - 1u));

    // Head: bytes up to the first word boundary, where the run below starts aligned
    edge = carcer_pick(carcer_all(edge != 0u), width - edge, 0u);
    edge = carcer_pick(carcer_all(edge < left), edge, left);
    carcer_zero_bytes(&walk, &left, edge);

    // Explicit casts go through volatile void * to reach the word scope the run stores in. The head above
    // leaves walk on a word boundary whenever it had the bytes to reach one
    volatile embed_word *word_walk = (volatile embed_word *)(volatile void *)walk;

    while (left >= width)
    {
        // Store, pointer advance and count advance are separate statements; *word_walk++ = 0 would put an
        // increment inside the volatile store. Explicit cast gives the zero the word scope
        *word_walk = (embed_word)0;
        word_walk++;
        left -= width;
    }

    // Explicit casts return to the byte scope for the tail, which is under one word
    walk = (volatile embed_u8 *)(volatile void *)word_walk;
    carcer_zero_bytes(&walk, &left, left);
}

/** @brief The stop a prisoner from another cellblock meets: there is no state to carry on from. */
EMBED_HOST_DEVICE static void carcer_stopped(void)
{
    MMGR_FATAL("a prisoner was passed to a cellblock that does not hold it");
}

/** @brief The row of the stop table a prisoner of this cellblock takes. */
EMBED_HOST_DEVICE static void carcer_stopped_none(void)
{
    // A prisoner of this cellblock needs no stop, and so this row does nothing
}

/**
 * @brief Whether a prisoner is this cellblock's, with the program stopped where it is another's.
 *
 * @param[in] series   Cellblock to read [BORROWS].
 * @param[in] prisoner The prisoner, or EMBED_NULL [BORROWS].
 * @param[in] given    Every bit set where the call gave a prisoner.
 * @note A prisoner of another cellblock has no state to carry on from, and the stop is a row of a two-row table.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_owned(const SeriesCellularum *series, const void *prisoner, embed_word given)
{
    static void (*const stops[2])(void) = {carcer_stopped_none, carcer_stopped};
    const embed_word foreign = given & ~carcer_all(mmgr_buf_inside(series, prisoner));

    stops[foreign & 1u]();
}

/**
 * @brief A cell as a give or a growth reads it: its offset, its size, its tier, and whether the owner named is its
 *        own.
 */
typedef struct
{
    embed_word off;      /**< The cell's offset. */
    embed_word size;     /**< Its payload size. */
    embed_word down;     /**< Every bit set where its header names the temporary tier. */
    embed_word proceeds; /**< Every bit set where the cell is the owner's and still counted. */
} CarcerCell;

/**
 * @brief Reads a prisoner's cell for a give or a growth that names an owner.
 *
 * @param[in] series   Cellblock the prisoner came from [BORROWS].
 * @param[in] prisoner First byte of the payload, a cell of this cellblock [BORROWS].
 * @param[in] owner    The owner named [BORROWS].
 * @param[in] permit   Every bit set for the call.
 * @return             The cell, which proceeds where its owner word names owner and is not complete.
 * @note A word counted off already names no owner any more and nothing hears. A word that names another listed
 *       owner goes to the port through mmgr_carcer_owner_misnamed, a row of a two-row table.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerCell carcer_cell_read(const SeriesCellularum *series, const void *prisoner,
                                                           const CellOwner *owner, embed_word permit)
{
    static void (*const tells[2])(const CellOwner *, const CellOwner *, embed_word) = {carcer_told_none,
                                                                                       mmgr_carcer_owner_misnamed};
    const embed_word off = carcer_off_of(series, prisoner);
    const embed_atomic_word_value header =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = carcer_word_at(series, off));
    const embed_word size = carcer_word_size(header);
    const embed_atomic_word_value named = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                                     .word = carcer_word_at(series, carcer_foot_of(off, size)));
    const embed_word counted = permit & carcer_all((named & MMGR_OWNER_COMPLETE) == 0u);
    const embed_word mine = counted & carcer_owner_is(named, owner);
    const CellOwner *const found = carcer_owner_found(named);
    const embed_word another = counted & ~mine & carcer_all(found != EMBED_NULL);
    const CarcerCell cell = {off, size, carcer_all((header & CARCER_DOWNWARD) != 0u), mine};

    tells[another & 1u](owner, found, size);
    return cell;
}

/**
 * @brief A tier's boundary trimmed with the cellblock closed. The persistent end down to the first free run
 *        that reaches it, the temporary top up over the free cells at it.
 *
 * @param[in,out] series  Cellblock to trim, its closed bit this context's [BORROWS].
 * @param[in]     persistent Every bit set for the persistent tier, none for the temporary one.
 * @note The writer's path, reached by a give of the cell at its tier's boundary. The give first set the header
 *       free and its tier's trim bit with the closed bit. The open runs the trim the bit owes, and every trim
 *       another give left due while this one had the bit set. The tier winds back as its newest cells go, and a
 *       cellblock whose every cell went back reads idle. The persistent tier's walk merges every free run on the way.
 */
EMBED_HOST_DEVICE static void carcer_trimmed_held(SeriesCellularum *series, embed_word persistent)
{
    (void)persistent;
    EMBED_CALL(embed_turnstile_table.drain, EmbedTurnstilesDrainCfg, .set = &series->turnstiles);
    carcer_settled(series);
    carcer_opened(series);
}

/** @brief The row of the trim table a give takes where its cell is below its tier's boundary and the cellblock is
 * open. */
EMBED_HOST_DEVICE static void carcer_trimmed_none(SeriesCellularum *series, embed_word persistent) // NOSONAR
{
    (void)series;
    (void)persistent;
}

/**
 * @brief A tier's boundary trimmed where the closed bit is free to take. One fetch-or of the closed bit and the
 *        tier's trim bit, and the trim where the closed bit was clear.
 *
 * @param[in,out] series  Cellblock to trim [BORROWS].
 * @param[in]     persistent Every bit set for the persistent tier, none for the temporary one.
 * @note A give waits for no writer. Where another holds the closed bit, the fetch-or leaves the tier's trim bit
 *       set. The writer with the closed bit runs the trim as it opens.
 */
EMBED_HOST_DEVICE static void carcer_trimmed(SeriesCellularum *series, embed_word persistent)
{
    static void (*const trims[2])(SeriesCellularum *, embed_word) = {carcer_trimmed_none, carcer_trimmed_held};
    // Explicit cast narrows the pick to the closed word's width. Both arms are trim bits, which that word holds
    const embed_atomic_word_value owed =
        (embed_atomic_word_value)carcer_pick(persistent, CARCER_TRIM_PERSISTENT, CARCER_TRIM_TEMPORARY);
    const embed_atomic_word_value was = EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg,
                                                   .word = &series->closed, .value = CARCER_CLOSED | owed);

    trims[(unsigned int)((was & CARCER_CLOSED) == 0u)](series, persistent);
}

/** @brief The bit of a give's answer that holds where the cell went back. */
#define CARCER_GIVEN_BACK ((embed_word)1u)

/** @brief The bit of a give's answer set where the cell is at its tier's boundary once free, or the cellblock
 * holds the closed bit. */
#define CARCER_GIVEN_AT_BOUNDARY ((embed_word)2u)

/** @brief The bit of a give's answer that holds where the cell position in the persistent tier. */
#define CARCER_GIVEN_PERSISTENT ((embed_word)4u)

/**
 * @brief The give both security levels share. The cell read, the payload zeroed where asked, the owner word
 *        claimed and the bytes counted off, and the header set free.
 *
 * @param[in,out] site      Cellblock the prisoner came from, EMBED_NULL where there is none [BORROWS].
 * @param[in]     prisoner  First byte of the payload, or EMBED_NULL [TAKES OWNERSHIP].
 * @param[in]     owner     The owner named, or EMBED_NULL [BORROWS].
 * @param[in]     zeroing   Every bit set where the payload gets a zero fill before the give.
 * @param[in]     permit    Every bit set for the give.
 * @return                  CARCER_GIVEN_BACK where the cell went back. With CARCER_GIVEN_AT_BOUNDARY where it is
 *                          at its tier's boundary once free or finds the cellblock closed, and CARCER_GIVEN_PERSISTENT
 *                          where it position in the persistent tier.
 * @note No pass: a busy cell's words are its holder's alone, and the compaction reads a header free only after
 *       this store, which comes last. The header says the tier, and so the give reads no frame. The caller trims
 *       the boundary a cell was at, outside any pass of its own.
 * @note A give that names another owner, or a cell given back already, changes nothing, the payload included.
 *       Every store lands on the sink and every count is a row of none. A give with no cellblock, no prisoner or
 *       no owner reads the record over bytes of none and changes nothing.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_given(SeriesCellularum *site, void *prisoner, const CellOwner *owner,
                                                       embed_word zeroing, embed_word permit)
{
    // a cellblock not yet placed has no base to read a word at: its give reads the record over bytes of none
    const SeriesCellularum *const placed =
        (const SeriesCellularum *)carcer_pick_at(carcer_all(site != EMBED_NULL), site, &carcer_block_none);
    const embed_word given = permit & carcer_all(site != EMBED_NULL) & carcer_all(placed->base != EMBED_NULL) &
                             carcer_all(prisoner != EMBED_NULL) & carcer_all(owner != EMBED_NULL);
    SeriesCellularum *const series = (SeriesCellularum *)carcer_pick_at(given, site, &carcer_block_none);
    void *const safe = carcer_pick_at(given, prisoner, series->base + CARCER_WORD);
    const CellOwner *const named =
        (const CellOwner *)carcer_pick_at(given, carcer_owner_record(owner), &carcer_owner_none);

    carcer_owned(series, prisoner, given);
    const CarcerCell cell = carcer_cell_read(series, safe, named, given);
    const embed_word persistent = ~cell.down;

    mmgr_buf_zero(safe, cell.size & zeroing & cell.proceeds);
    carcer_foot_claimed(series, cell.off, cell.size, persistent, cell.proceeds);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, cell.proceeds, cell.off),
               .value = carcer_word(cell.size, CARCER_FREE));
    // The read of the boundary comes after the header is free, with a full fence between the store and the reads.
    // A writer whose walk read the header busy still holds the closed bit, and the give leaves it the trim. Or the
    // writer stored the boundary it walked to, and this read sees that boundary.
    EMBED_ATOMIC_ORDERED();
    const embed_word closed =
        carcer_all((EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->closed) &
                    CARCER_CLOSED) != 0u);
    const embed_atomic_word_value word =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds);
    // the boundary word alone, compared modulo a bank: a cell at its boundary passes whatever the frame
    const embed_word at_boundary =
        closed | carcer_pick(persistent, carcer_bank_met(carcer_end_of(cell.off, cell.size), carcer_bounds_end(word)),
                             carcer_down_met(series, cell.off, word, ~persistent));
    return cell.proceeds &
           (CARCER_GIVEN_BACK | (CARCER_GIVEN_AT_BOUNDARY & at_boundary) | (CARCER_GIVEN_PERSISTENT & persistent));
}

/**
 * @brief A give as the release entries make it: the give, and the boundary trimmed where the cell was at it.
 *
 * @param[in,out] series   Cellblock the prisoner came from [BORROWS].
 * @param[in]     prisoner First byte of the payload, or EMBED_NULL [TAKES OWNERSHIP].
 * @param[in]     owner    The owner named, or EMBED_NULL [BORROWS].
 * @param[in]     zeroing  Every bit set where the payload gets a zero fill before the give.
 * @note The trim is a row of a two-row table, the row the give's boundary bit.
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_released(SeriesCellularum *series, void *prisoner, const CellOwner *owner,
                                                    embed_word zeroing)
{
    static void (*const trims[2])(SeriesCellularum *, embed_word) = {carcer_trimmed_none, carcer_trimmed};
    const embed_word given = carcer_given(series, prisoner, owner, zeroing, carcer_all(1));

    trims[(given & CARCER_GIVEN_AT_BOUNDARY) >> 1u](series, carcer_all((given & CARCER_GIVEN_PERSISTENT) != 0u));
}

EMBED_HOST_DEVICE void mmgr_buf_release(SeriesCellularum *series, void *prisoner, const CellOwner *owner)
{
    carcer_released(series, prisoner, owner, 0u);
}

EMBED_HOST_DEVICE void mmgr_max_security_buf_release(SeriesCellularum *series, void *prisoner, const CellOwner *owner)
{
    carcer_released(series, prisoner, owner, carcer_all(1));
}

/**
 * @brief The growth both grow entries share, with the cellblock closed. The newest cell of its tier grown in
 *        place, the persistent end up or the temporary top down, by plain stores.
 *
 * @param[in,out] site      Cellblock the prisoner came from, EMBED_NULL where there is none [BORROWS].
 * @param[in,out] prisoner  First byte of the payload, or EMBED_NULL [BORROWS].
 * @param[in]     size      Payload bytes the cell is to carry.
 * @param[in]     owner     The owner the cell's owner word names, or EMBED_NULL [BORROWS].
 * @param[in]     zeroing   Every bit set where the bytes the growth adds get a zero fill.
 * @return                  The cell after the growth, moved for a temporary cell; the prisoner itself where it
 *                          carries size already; or EMBED_NULL with nothing changed.
 * @note The writer's path. A persistent cell is the newest where the end is at its end, a temporary cell where
 *       the top is at its header. The growth reads the gap exactly with no pass under way.
 * @note A persistent cell retains its address, its owner word written past the growth and its header with the new
 *       size. A temporary cell moves down by the growth. Its header goes at the new top, its payload moves down,
 *       and its owner word stays where it was. The bytes the growth adds get a zero fill where asked.
 */
EMBED_HOST_DEVICE static void *carcer_grown(SeriesCellularum *site, void *prisoner, embed_word size,
                                            const CellOwner *owner, embed_word zeroing)
{
    static void (*const counts[2])(SeriesCellularum *, const CellOwner *, embed_word, embed_word) = {carcer_count_none,
                                                                                                     carcer_counted};
    // a cellblock not yet placed has no base to read a word at: its grow reads the record over bytes of none
    const SeriesCellularum *const placed =
        (const SeriesCellularum *)carcer_pick_at(carcer_all(site != EMBED_NULL), site, &carcer_block_none);
    const embed_word given = carcer_all(site != EMBED_NULL) & carcer_all(placed->base != EMBED_NULL) &
                             carcer_all(prisoner != EMBED_NULL) & carcer_all(owner != EMBED_NULL);
    SeriesCellularum *const series = (SeriesCellularum *)carcer_pick_at(given, site, &carcer_block_none);
    const void *const safe = carcer_pick_at(given, prisoner, series->base + CARCER_WORD);
    const CellOwner *const named =
        (const CellOwner *)carcer_pick_at(given, carcer_owner_record(owner), &carcer_owner_none);

    carcer_owned(series, prisoner, given);
    const embed_atomic_word_value held = carcer_shut(series);
    const CarcerCell cell = carcer_cell_read(series, safe, named, given);
    // a size at or over the cellblock's fails before the round, and the round never wraps
    const embed_word fits = carcer_all(size < series->size);
    const embed_word want = carcer_want(size);
    const embed_word grows = cell.proceeds & fits & carcer_all(want > cell.size);
    const embed_word extra = (want - cell.size) & grows;
    const CarcerBounds bounds = carcer_bounds_at(
        held, EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds));
    const embed_word end = bounds.end;
    const embed_word top = bounds.top;
    const embed_word up = carcer_all(cell.off < end);
    const embed_word newest = carcer_pick(up, carcer_all(end == carcer_end_of(cell.off, cell.size)),
                                          carcer_all(carcer_down_top(series, cell.off, bounds, ~up) == cell.off));
    const embed_word room = carcer_pick(up, carcer_all(top >= end) & carcer_all((top - end) >= extra),
                                        carcer_down_room(series, cell.off, bounds, extra, ~up));
    const embed_word moving = grows & newest & room;
    const embed_word at = (embed_word)(cell.off - (extra & moving & ~up));
    const embed_word grown = carcer_pick(moving, want, cell.size);
    // the temporary tier's growth: the one stack's top down by the bytes, or the cell's region deepened by them
    const embed_word top_after = carcer_down_grown(series, cell.off, bounds, extra & moving & ~up, ~up);

    (void)carcer_bounds_stored(series, held, end + (extra & moving & up),
                               carcer_pick(CARCER_TIER_DOWN, top_after, top));
    // the words: a persistent cell's owner word past the growth, a temporary cell's header at the new top
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = carcer_word_picked(series, moving & up, carcer_foot_of(cell.off, want)),
               .value = carcer_owner_word(named));
    // Explicit cast carries the tier's mask into the header's width, which is embed_word's
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = carcer_word_picked(series, moving, at),
               .value = carcer_word(grown, CARCER_BUSY | (CARCER_DOWNWARD & (embed_atomic_word_value)~up)));
    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = series->base + at + CARCER_WORD,
               .src = series->base + cell.off + CARCER_WORD, .bytes = cell.size & moving & ~up);
    // the bytes added: past the old owner word for a persistent cell, past the moved payload for a temporary one
    mmgr_buf_zero(series->base + at + CARCER_WORD + cell.size, extra & zeroing & moving);
    counts[moving & 1u](series, named, extra, up);
    carcer_marked(series, end + (extra & moving & up), top_after);
    carcer_opened(series);
    // Explicit cast carries the payload's address as the integer the mask works on, and back
    return (void *)((embed_address)(series->base + at + CARCER_WORD) &
                    carcer_address_mask((embed_word)(moving | (cell.proceeds & fits & ~grows))));
}

EMBED_HOST_DEVICE void *mmgr_buf_grow(SeriesCellularum *series, void *prisoner, embed_word size, const CellOwner *owner)
{
    return carcer_grown(series, prisoner, size, owner, 0u);
}

EMBED_HOST_DEVICE void *mmgr_max_security_buf_grow(SeriesCellularum *series, void *prisoner, embed_word size,
                                                   const CellOwner *owner)
{
    return carcer_grown(series, prisoner, size, owner, carcer_all(1));
}

EMBED_HOST_DEVICE const CellOwner *mmgr_owner_of_buf(const SeriesCellularum *site, const void *prisoner)
{
    // a cellblock not yet placed has no base to read a word at, and owns no cell: the read goes over bytes of none.
    // Explicit casts take the const record through the pick as the address it is, and back
    const SeriesCellularum *const series = (const SeriesCellularum *)carcer_pick_at(
        carcer_all(site->base != EMBED_NULL), (void *)(embed_address)site, &carcer_block_none);
    const embed_word owns = carcer_all(prisoner != EMBED_NULL) & carcer_all(mmgr_buf_inside(series, prisoner));
    const void *const safe = carcer_pick_at(owns, (void *)(embed_address)prisoner, series->base + CARCER_WORD);
    const embed_word off = carcer_off_of(series, safe);
    const embed_atomic_word_value word =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = carcer_word_at(series, off));
    const embed_word size = carcer_word_size(word);
    const embed_word busy = owns & carcer_all((carcer_word_state(word) & CARCER_BUSY) != 0u) &
                            carcer_all(carcer_end_of(off, size) <= series->size);
    const embed_word foot = carcer_pick(busy, carcer_foot_of(off, size), off);

    return (const CellOwner *)carcer_pick_at(
        busy,
        carcer_owner_found(
            EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = carcer_word_at(series, foot))),
        EMBED_NULL);
}

EMBED_HOST_DEVICE void mmgr_owner_bytes_taken(const CellOwner *owner, embed_word bytes)
{
    CellOwner *const record = carcer_owner_record(owner);
    // Explicit cast reads the count before the add, embed_word's width, as the bytes it holds
    const embed_word in_use = (embed_word)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg,
                                                     .word = &record->in_use, .value = bytes) +
                              bytes;

    (void)EMBED_CALL(embed_atomic_word_table.raise, EmbedAtomicWordRaiseCfg, .word = &record->high_water,
                     .value = in_use);
}

EMBED_HOST_DEVICE void mmgr_owner_bytes_given(const CellOwner *owner, embed_word bytes)
{
    (void)EMBED_CALL(embed_atomic_word_table.fetch_sub, EmbedAtomicWordFetchSubCfg,
                     .word = &carcer_owner_record(owner)->in_use, .value = bytes);
}

/**
 * @brief The fragmentation of a tier: its bytes that no payload holds, as a percentage of the bytes it occupies.
 *
 * @param[in] occupied The bytes the tier occupies.
 * @param[in] in_use   The payload bytes in it.
 * @return             The percentage, 0 for a tier under a hundred bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_u32 carcer_fragmentation(embed_atomic_word_value occupied,
                                                              embed_atomic_word_value in_use)
{
    const embed_atomic_word_value holes = (occupied > in_use) ? (occupied - in_use) : 0u;
    const embed_atomic_word_value hundredth = (occupied / 100u) + (((occupied % 100u) != 0u) ? 1u : 0u);

    // The hundredth of the bytes occupied divides. A product of the holes and a hundred can pass what a narrow word
    // counts. The hundredth rounds up, so that a hundred of it are at least the bytes occupied. The holes, never more
    // than those, read at max 100; a tier under a hundred bytes answers 0. Explicit cast narrows that percentage
    return (occupied >= 100u) ? (embed_u32)(holes / hundredth) : 0u;
}

EMBED_HOST_DEVICE embed_word mmgr_series_cellularum_fragmentation(const SeriesCellularum *series)
{
    // Explicit cast takes the end to the type of the bytes in use, which has the width of both
    const embed_atomic_word_value end = (embed_atomic_word_value)mmgr_series_cellularum_persistent_end(series);

    return (embed_word)carcer_fragmentation(
        end, EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->persistent_in_use));
}

/**
 * @brief The place of the lowest bit set in a word, 0 for a word of none.
 *
 * @param[in] bits The word.
 * @return         The place from 0.
 * @note theory/locus_carcerum/LocusCarcerum/Lowest.lean proves the place for every word of 64 bits or fewer.
 *       It also proves that the bit a claim isolates is the one bit at that place.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word carcer_lowest(embed_atomic_word_value bits)
{
    // Explicit casts widen the word to the count's operand, which is as wide as any claim word. Every bit set
    // is in for a word of none; six masked steps isolate and place the lowest bit
    const unsigned long long whole = (unsigned long long)bits | (0ULL - (unsigned long long)(bits == 0u));
    const unsigned long long low = whole & (0ULL - whole);
    embed_word place = 0u;

    place = (embed_word)(place + (((low & 0xFFFFFFFF00000000ULL) != 0u) ? 32u : 0u));
    place = (embed_word)(place + (((low & 0xFFFF0000FFFF0000ULL) != 0u) ? 16u : 0u));
    place = (embed_word)(place + (((low & 0xFF00FF00FF00FF00ULL) != 0u) ? 8u : 0u));
    place = (embed_word)(place + (((low & 0xF0F0F0F0F0F0F0F0ULL) != 0u) ? 4u : 0u));
    place = (embed_word)(place + (((low & 0xCCCCCCCCCCCCCCCCULL) != 0u) ? 2u : 0u));
    place = (embed_word)(place + (((low & 0xAAAAAAAAAAAAAAAAULL) != 0u) ? 1u : 0u));
    return place;
}

/**
 * @brief One claim on the table. The word of claimed with a free bit nearest the search's start found, and its
 *        lowest free bit set with one fetch-or. The entry named where the fetch-or found the bit clear.
 *
 * @param[in,out] movable The option [BORROWS].
 * @param[in]     payload The payload offset the entry is to hold.
 * @param[in]     permit  Every bit set for a claim, none for one that takes nothing.
 * @return                The entry, or EMBED_NULL where every entry has a name or another claim set the same bit first.
 * @note The loop steps every word of claimed from the start and wraps, and its body holds no branch. A mask
 *       picks the first word with a free bit. The start moves to the word claimed.
 * @note The claim is in no pass, and a step of the mover can run between the take and it. That step reads no entry
 *       for the cell. So the claim counts a pass once the entry names the cell, and the mover reads a change
 *       (Record.lean, unchanged_none).
 */
EMBED_HOST_DEVICE static CarcerMovableEntry *carcer_entry_claimed(CarcerMovable *movable, embed_word payload,
                                                                  embed_word permit)
{
    const embed_word words = movable->claimed_words;
    // Explicit cast reads the word as the index it holds
    const embed_word from =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->lowest);
    embed_word at_word = 0u;
    embed_word got = 0u;

    for (embed_word tried = 0u; tried < words; tried += 1u)
    {
        const embed_word reached = from + tried;
        const embed_word place = reached - (words & carcer_all(reached >= words));
        const embed_atomic_word_value free =
            ~EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->claimed[place]);
        const embed_word has = carcer_all(free != 0u);

        at_word = carcer_pick(has & ~got, place, at_word);
        got |= has;
    }
    const embed_atomic_word_value free =
        ~EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->claimed[at_word]);
    const embed_atomic_word_value bit = free & (0u - free) & carcer_atomic_mask(permit);
    const embed_atomic_word_value was = EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg,
                                                   .word = &movable->claimed[at_word], .value = bit);
    const embed_word won = carcer_all((bit & ~was) != 0u);
    const embed_word index = (embed_word)((at_word * MMGR_MOVABLE_CLAIM_BITS) + carcer_lowest(bit));
    CarcerMovableEntry *const entry = (CarcerMovableEntry *)carcer_pick_at(
        won, &movable->entry[index & carcer_all(index < movable->cells)], &carcer_entry_none);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &entry->word, .value = payload & won);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &movable->lowest,
               .value = carcer_pick(won, at_word, from));
    (void)EMBED_CALL(embed_atomic_word_table.raise, EmbedAtomicWordRaiseCfg, .word = &movable->named,
                     .value = (index + 1u) & won);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &movable->passes,
                     .value = won & 1u);
    return (CarcerMovableEntry *)carcer_pick_at(won, entry, EMBED_NULL);
}

/** @brief The row of the claim table a take that answered no cell takes. */
EMBED_HOST_DEVICE static CarcerMovableEntry *carcer_entry_claimed_none(CarcerMovable *movable, // NOSONAR
                                                                       embed_word payload, embed_word permit)
{
    (void)movable;
    (void)payload;
    (void)permit;
    return EMBED_NULL;
}

/** @brief A give of a cell no entry could name, the row of the give table that take takes. */
EMBED_HOST_DEVICE static void carcer_given_back(SeriesCellularum *series, void *prisoner, const CellOwner *owner,
                                                embed_word zeroing)
{
    carcer_released(series, prisoner, owner, zeroing);
}

/** @brief The row of the give table a named cell takes. */
EMBED_HOST_DEVICE static void carcer_given_none(SeriesCellularum *series, // NOSONAR
                                                void *prisoner, const CellOwner *owner, embed_word zeroing)
{
    (void)series;
    (void)prisoner;
    (void)owner;
    (void)zeroing;
}

EMBED_HOST_DEVICE const CarcerMovableEntry *mmgr_movable_buf_alloc(SeriesCellularum *series, embed_word size,
                                                                   const CellOwner *owner)
{
    static CarcerMovableEntry *(*const claims[2])(CarcerMovable *, embed_word, embed_word) = {carcer_entry_claimed_none,
                                                                                              carcer_entry_claimed};
    static void (*const gives[2])(SeriesCellularum *, void *, const CellOwner *, embed_word) = {carcer_given_none,
                                                                                                carcer_given_back};
    CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has = carcer_all(movable != EMBED_NULL);
    // a cellblock with no option claims through the option of none, and so no claim reads through EMBED_NULL
    CarcerMovable *const option = (CarcerMovable *)carcer_pick_at(has, movable, &carcer_movable_none);
    void *const prisoner = carcer_taken(series, size, owner, 0u, has);
    const embed_word taken = carcer_all(prisoner != EMBED_NULL);
    // Explicit casts take the payload's address to the offset the entry holds
    const embed_word payload = (embed_word)((embed_u8 *)prisoner - series->base) & taken;
    CarcerMovableEntry *const first = claims[taken & 1u](option, payload, carcer_all(1));
    const embed_word missed = taken & carcer_all(first == EMBED_NULL);
    const CarcerMovableEntry *const entry =
        (const CarcerMovableEntry *)carcer_pick_at(missed, claims[missed & 1u](option, payload, carcer_all(1)), first);
    const embed_word wipes = carcer_all(option->wipes != 0u);

    gives[(taken & carcer_all(entry == EMBED_NULL)) & 1u](series, prisoner, owner, wipes);
    return entry;
}

/** @brief The arguments of a movable release. */
typedef struct
{
    CarcerMovable *movable;    /**< The option, the none option for a cellblock without one [BORROWS]. */
    CarcerMovableEntry *entry; /**< The entry, the one that names no cell for an EMBED_NULL identity [BORROWS]. */
    const CellOwner *owner;    /**< The owner named [BORROWS]. */
} CarcerEntryGiveCtx;

/**
 * @brief A movable release, the work of a pass. The entry read, and the cell given back where the owner is its own.
 *        The entry's word and its bit of claimed cleared, and the search's start lowered to its word.
 *
 * @param[in,out] series  Cellblock the cell is in [BORROWS].
 * @param[in]     context The release's arguments [BORROWS].
 * @param[in]     permit  Every bit set for the release.
 * @return                The give's bits where the cell went back, 0 where the entry named none, the owner was
 *                        another's, or the pass missed.
 */
EMBED_HOST_DEVICE static embed_address carcer_entry_given(SeriesCellularum *series, const void *context,
                                                          embed_word permit, embed_atomic_word_value frames)
{
    const CarcerEntryGiveCtx *const give = (const CarcerEntryGiveCtx *)context;
    CarcerMovable *const movable = give->movable;
    // Explicit cast reads the word as the offset it holds
    const embed_word payload =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &give->entry->word);
    (void)frames;
    const embed_word named = permit & carcer_all(payload != 0u);
    void *const prisoner = series->base + (payload & named) + (CARCER_WORD & ~named);
    const embed_word wipes = carcer_all(movable->wipes != 0u);
    const embed_word given = carcer_given(series, prisoner, give->owner, wipes, named);
    const embed_word went = carcer_all((given & CARCER_GIVEN_BACK) != 0u);
    // Explicit cast reads the entry's distance from the table's start as the place it is
    const embed_word place = (embed_word)(give->entry - movable->entry) & went;
    const embed_word word = place / MMGR_MOVABLE_CLAIM_BITS;
    // Explicit cast carries the bit's place into the word it is a bit of
    const embed_atomic_word_value bit =
        ((embed_atomic_word_value)1u << (place % MMGR_MOVABLE_CLAIM_BITS)) & carcer_atomic_mask(went);
    embed_atomic_word *const claimed =
        (embed_atomic_word *)carcer_pick_at(went, &movable->claimed[word], &series->sink);
    // Explicit cast reads the word as the index it holds
    const embed_word lowest =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->lowest);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
               .word = (embed_atomic_word *)carcer_pick_at(went, &give->entry->word, &series->sink), .value = 0u);
    (void)EMBED_CALL(embed_atomic_word_table.fetch_and, EmbedAtomicWordFetchAndCfg, .word = claimed, .value = ~bit);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &movable->lowest,
               .value = carcer_pick(went & carcer_all(word < lowest), word, lowest));
    return given;
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_buf_release(SeriesCellularum *series, const CarcerMovableEntry *cell,
                                                      const CellOwner *owner)
{
    CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has =
        carcer_all(movable != EMBED_NULL) & carcer_all(cell != EMBED_NULL) & carcer_all(owner != EMBED_NULL);
    // Explicit cast takes the const off the identity: the entry is MMgr's to write, and the caller's const says
    // only that the caller does not
    const CarcerEntryGiveCtx give = {
        (CarcerMovable *)carcer_pick_at(has, movable, &carcer_movable_none),
        (CarcerMovableEntry *)carcer_pick_at(has, (CarcerMovableEntry *)(embed_address)cell, &carcer_entry_none),
        (const CellOwner *)carcer_pick_at(has, carcer_owner_record(owner), &carcer_owner_none)};
    static void (*const trims[2])(SeriesCellularum *, embed_word) = {carcer_trimmed_none, carcer_trimmed};
    const CellOwner *const named = give.owner;
    // Explicit casts carry the owner's place as the badge's id, and the pass's integer back as the give's bits
    const embed_word given =
        (embed_word)carcer_passed(series, (embed_atomic_word_value)named->place, carcer_entry_given, &give) & has;

    // the boundary trimmed after the pass: a writer waits out every pass, this one's among them
    trims[(given & CARCER_GIVEN_AT_BOUNDARY) >> 1u](series, carcer_all((given & CARCER_GIVEN_PERSISTENT) != 0u));
    // Explicit cast narrows the answer's low bit to the embed_bool container
    return (embed_bool)(given & CARCER_GIVEN_BACK);
}

/**
 * @brief The badge id of a pass with no owner: the thread's id plus one where the option has thread_id, 1 without.
 *
 * @param[in] movable The option [BORROWS].
 * @return            The id, nonzero.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_atomic_word_value carcer_thread_badge(const CarcerMovable *movable)
{
    // Explicit cast carries the thread's id into the badge's word
    return (embed_atomic_word_value)movable->thread_id() + 1u;
}

/** @brief The thread id a program that gave none reads: 0 for every thread. */
EMBED_HOST_DEVICE static embed_word carcer_thread_none(void)
{
    return 0u;
}

/**
 * @brief Where a span of a movable cell starts, and whether it fits the cell.
 */
typedef struct
{
    embed_u8 *at;    /**< The span's first byte, the cellblock's first byte where it does not fit [BORROWS]. */
    embed_word fits; /**< Every bit set where the entry names a cell and the span lies in it. */
    embed_word room; /**< The bytes from the span's start to the cell's end. */
} CarcerSpan;

/**
 * @brief Reads an entry and places a span in its cell.
 *
 * @param[in] series Cellblock the cell is in [BORROWS].
 * @param[in] entry   The entry, the one that names no cell for an EMBED_NULL identity [BORROWS].
 * @param[in] offset Where in the cell the span starts.
 * @param[in] bytes  The span's bytes.
 * @param[in] permit Every bit set for the call.
 * @return           The span placed.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerSpan carcer_span_read(const SeriesCellularum *series,
                                                           const CarcerMovableEntry *entry, embed_word offset,
                                                           embed_word bytes, embed_word permit)
{
    // Explicit cast reads the word as the offset it holds
    const embed_word payload =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &entry->word);
    const embed_word named = permit & carcer_all(payload != 0u);
    const embed_word size = carcer_size_at(series, (embed_word)((payload - CARCER_WORD) & named));
    const embed_word fits = named & carcer_all(offset <= size) & carcer_all(bytes <= (size - offset));
    const CarcerSpan span = {series->base + ((payload + offset) & fits), fits, (size - offset) & fits};

    return span;
}

/** @brief The arguments of a read, a write, a compare or a measure of a movable cell. */
typedef struct
{
    const CarcerMovableCfg *args;   /**< The caller's arguments [BORROWS]. */
    const CarcerMovableEntry *cell; /**< The cell's entry, the one that names no cell for EMBED_NULL [BORROWS]. */
    const CarcerMovableEntry
        *other;     /**< The other cell's entry, the one that names no cell for EMBED_NULL [BORROWS]. */
    embed_u8 *sink; /**< Where a copy of nothing lands [BORROWS]. */
} CarcerSpanCtx;

/** @brief A read, the work of a pass: args->bytes copied out of the cell where the span fits. */
EMBED_HOST_DEVICE static embed_address carcer_span_read_out(SeriesCellularum *series, const void *context,
                                                            embed_word permit, embed_atomic_word_value frames)
{
    const CarcerSpanCtx *const call = (const CarcerSpanCtx *)context;
    const CarcerSpan span = carcer_span_read(series, call->cell, call->args->offset, call->args->bytes, permit);

    (void)frames;
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = carcer_pick_at(span.fits, call->args->dst, call->sink), .src = span.at,
               .bytes = call->args->bytes & span.fits);
    return span.fits & 1u;
}

/** @brief A write, the work of a pass: args->bytes copied into the cell where the span fits. */
EMBED_HOST_DEVICE static embed_address carcer_span_written(SeriesCellularum *series, const void *context,
                                                           embed_word permit, embed_atomic_word_value frames)
{
    const CarcerSpanCtx *const call = (const CarcerSpanCtx *)context;
    const CarcerSpan span = carcer_span_read(series, call->cell, call->args->offset, call->args->bytes, permit);

    (void)frames;
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = carcer_pick_at(span.fits, span.at, call->sink),
               .src = carcer_pick_at(span.fits, (void *)(embed_address)call->args->src, call->sink),
               .bytes = call->args->bytes & span.fits);
    return span.fits & 1u;
}

/**
 * @brief A compare, the work of a pass. The cell's span ordered against args->src, or against the other cell's
 *        span where args names one; 1 where a span does not fit.
 *
 * @note The answer is an embed_iword carried in the pass's integer: the caller reads it back as such.
 */
EMBED_HOST_DEVICE static embed_address carcer_span_compared(SeriesCellularum *series, const void *context,
                                                            embed_word permit, embed_atomic_word_value frames)
{
    const CarcerSpanCtx *const call = (const CarcerSpanCtx *)context;
    const embed_word against_cell = carcer_all(call->args->other_cell != EMBED_NULL);
    const CarcerSpan span = carcer_span_read(series, call->cell, call->args->offset, call->args->bytes, permit);
    const CarcerSpan other =
        carcer_span_read(series, call->other, call->args->other_offset, call->args->bytes, permit & against_cell);
    const embed_word fits = span.fits & (other.fits | ~against_cell);
    const void *const other_at = carcer_pick_at(against_cell, other.at, (void *)(embed_address)call->args->src);
    const embed_iword order = EMBED_CALL(memor.cmp, MemoriaCfg, .src = carcer_pick_at(fits, span.at, call->sink),
                                         .other = carcer_pick_at(fits, (void *)(embed_address)other_at, call->sink),
                                         .bytes = call->args->bytes & fits);

    (void)frames;
    // Explicit casts carry the order, an embed_iword, as the pass's integer, 1 where a span did not fit
    return ((embed_address)order & carcer_address_mask(fits)) | ((embed_address)1u & ~carcer_address_mask(fits));
}

/** @brief A measure, the work of a pass: the bytes from args->offset to the cell's next zero, or to its end. */
EMBED_HOST_DEVICE static embed_address carcer_span_measured(SeriesCellularum *series, const void *context,
                                                            embed_word permit, embed_atomic_word_value frames)
{
    const CarcerSpanCtx *const call = (const CarcerSpanCtx *)context;
    const CarcerSpan span = carcer_span_read(series, call->cell, call->args->offset, 0u, permit);
    const embed_u8 *const zero =
        (const embed_u8 *)EMBED_CALL(memor.chr, MemoriaCfg, .src = span.at, .bytes = span.room, .val = 0u);
    const embed_word found = carcer_all(zero != EMBED_NULL);
    // Explicit cast reads the distance, which the cell's size bounds, as the bytes it is
    const embed_word measured = carcer_pick(found, (embed_word)(zero - span.at) & found, span.room);

    (void)frames;
    return (embed_address)(measured & span.fits);
}

/**
 * @brief A call on a movable cell carried through the turnstiles, badged with the id of the thread that calls.
 *
 * @param[in,out] series Cellblock the cell is in [BORROWS].
 * @param[in]     args   The caller's arguments [BORROWS].
 * @param[in]     work   The work [BORROWS].
 * @return               The work's answer, 0 without the option.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address carcer_span_passed(SeriesCellularum *series, const CarcerMovableCfg *args,
                                                                CarcerWork work)
{
    CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has = carcer_all(movable != EMBED_NULL);
    const CarcerSpanCtx call = {
        args,
        (const CarcerMovableEntry *)carcer_pick_at(carcer_all(args->cell != EMBED_NULL),
                                                   (void *)(embed_address)args->cell, &carcer_entry_none),
        (const CarcerMovableEntry *)carcer_pick_at(carcer_all(args->other_cell != EMBED_NULL),
                                                   (void *)(embed_address)args->other_cell, &carcer_entry_none),
        (embed_u8 *)(void *)&series->sink};
    // Explicit cast narrows the badge to the turnstile word's width, which bounds every badge
    const embed_atomic_word_value id = (embed_atomic_word_value)carcer_pick(
        has, (embed_word)carcer_thread_badge((const CarcerMovable *)carcer_pick_at(has, movable, &carcer_movable_none)),
        1u);

    return carcer_passed(series, id, work, &call) & carcer_address_mask(has);
}

/**
 * @brief A call on a movable cell that writes no cell, carried through the turnstiles as carcer_span_passed carries
 *        it.
 *
 * @param[in] series Cellblock the cell is in [BORROWS].
 * @param[in] args   The caller's arguments [BORROWS].
 * @param[in] work   The work, which writes no cell [BORROWS].
 * @return           The work's answer, 0 without the option.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address carcer_span_read_passed(const SeriesCellularum *series,
                                                                     const CarcerMovableCfg *args, CarcerWork work)
{
    // Explicit cast takes the const off the cellblock. A pass writes its turnstiles, and the caller's const says
    // only that the caller does not write the cells
    return carcer_span_passed((SeriesCellularum *)(embed_address)series, args, work);
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_buf_read(const SeriesCellularum *series, const CarcerMovableCfg *args)
{
    // Explicit cast narrows the pass's integer to the embed_bool container
    return (embed_bool)carcer_span_read_passed(series, args, carcer_span_read_out);
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_buf_write(SeriesCellularum *series, const CarcerMovableCfg *args)
{
    // Explicit cast narrows the pass's integer to the embed_bool container
    return (embed_bool)carcer_span_passed(series, args, carcer_span_written);
}

EMBED_HOST_DEVICE embed_iword mmgr_movable_buf_compare(const SeriesCellularum *series, const CarcerMovableCfg *args)
{
    const CarcerMovable *const movable = carcer_movable_of(series);
    const embed_address ordered = carcer_span_read_passed(series, args, carcer_span_compared);

    // Explicit cast reads the pass's integer back as the order it carries; a cellblock with no option orders 1
    return (embed_iword)carcer_pick(carcer_all(movable != EMBED_NULL), (embed_word)ordered, 1u);
}

EMBED_HOST_DEVICE embed_word mmgr_movable_buf_measure(const SeriesCellularum *series, const CarcerMovableCfg *args)
{
    // Explicit cast reads the pass's integer back as the bytes it carries
    return (embed_word)carcer_span_read_passed(series, args, carcer_span_measured);
}

/**
 * @brief The highest named cell below an offset that is smaller than a size.
 *
 * @param[in]  movable The option [BORROWS].
 * @param[in]  series  Cellblock the cells are in [BORROWS].
 * @param[in]  below   The offset the cell's payload lies below.
 * @param[in]  refused The size the cell is smaller than.
 * @param[out] payload The cell's payload offset, 0 where none is [BORROWS].
 * @return             Its entry, the one that names no cell where none is [BORROWS].
 * @note The loop steps every named entry and its body holds no branch: a mask picks the highest that qualifies.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerMovableEntry *carcer_entry_highest(const CarcerMovable *movable,
                                                                        const SeriesCellularum *series,
                                                                        embed_word below, embed_word refused,
                                                                        embed_word *payload)
{
    // Explicit cast reads the word as the entries it counts, which the table's size bounds
    const embed_word named =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->named);
    CarcerMovableEntry *highest = &carcer_entry_none;
    embed_word highest_at = 0u;

    for (embed_word place = 0u; place < named; place += 1u)
    {
        // Explicit cast reads the word as the offset it holds
        const embed_word at = (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                                     .word = &movable->entry[place].word);
        const embed_word is = carcer_all(at != 0u);
        const embed_word size = carcer_size_at(series, (embed_word)((at - CARCER_WORD) & is));
        const embed_word better =
            is & carcer_all(at > highest_at) & carcer_all(at < below) & carcer_all(size < refused);

        highest = (CarcerMovableEntry *)carcer_pick_at(better, &movable->entry[place], highest);
        highest_at = carcer_pick(better, at, highest_at);
    }
    *payload = highest_at;
    return highest;
}

/** @brief What the first walk of a step of the mover saw of the persistent tier. */
typedef struct
{
    embed_atomic_word_value busy;   /**< The payload of the cells it read busy. */
    embed_atomic_word_value end;    /**< The end of the tier. */
    embed_atomic_word_value passes; /**< The passes counted when the cellblock closed. */
    embed_u32 percent;              /**< The fragmentation of the tier. */
} CarcerSeen;

/**
 * @brief One step of the mover: mmgr_movable_buf_move, and what the step saw.
 *
 * @param[in,out] series Cellblock whose cells to move [BORROWS].
 * @param[out]    seen   The tier as the first walk of the step read its headers [BORROWS].
 * @return               EMBED_TRUE where a cell moved, EMBED_FALSE where none could.
 * @note The payload comes from the headers and not from the running count. A give takes its bytes off the count before
 *       it stores its header free, and a persistent give is in no pass. So the count can hold a hole that no walk of
 *       the step read. Record.lean proves that what the step saw counts no such hole (record_seen, release_rises).
 * @note The passes are read once the drain ends. Each pass that landed before the walk is in them, and each one that
 *       lands after the step is not.
 * @note The first walk runs in a cellblock with no movable cell too. It takes no run there, since no run lies below
 *       offset 0, and what it saw is the whole tier.
 */
EMBED_HOST_DEVICE static embed_bool carcer_moved(SeriesCellularum *series, CarcerSeen *seen)
{
    static void (*const counts[2])(SeriesCellularum *, const CellOwner *, embed_word, embed_word) = {carcer_count_none,
                                                                                                     carcer_counted};
    const CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has = carcer_all(movable != EMBED_NULL);
    const CarcerMovable *const option =
        (const CarcerMovable *)carcer_pick_at(has, (void *)(embed_address)movable, &carcer_movable_none);
    embed_word below = series->size & has;
    embed_word refused = series->size;
    embed_word moved = 0u;
    embed_word is = has;
    embed_bool first = (movable != EMBED_NULL);
    // the closed word as the writer holds it. Each store of the boundaries gives back the frames it picked
    embed_atomic_word_value held = carcer_shut(series);

    seen->passes = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &option->passes);
    while ((is & ~moved) != 0u)
    {
        embed_word payload = 0u;
        CarcerMovableEntry *const entry = carcer_entry_highest(option, series, below, refused, &payload);

        is = carcer_all(payload != 0u);
        const embed_word off = (embed_word)((payload - CARCER_WORD) & is);
        const embed_word size = carcer_size_at(series, off);
        // the first free run below the cell that holds it, the tier merged and trimmed on the way
        const CarcerSweep sweep = carcer_swept(series, held, size, off, 0u, is | carcer_all(first));

        // Explicit cast takes the boundary to the type of the payload, which has the width of both
        seen->end = first ? (embed_atomic_word_value)sweep.boundary : seen->end;
        seen->busy = first ? sweep.busy : seen->busy;
        first = EMBED_FALSE;
        const embed_word retained = carcer_split(series, sweep, size, 0u).size;
        const embed_word wipes = carcer_all(option->wipes != 0u);

        // the end after the move: the cell's offset where the cell was at the end, the walk's end elsewhere
        const embed_word at_end = sweep.found & carcer_all(carcer_end_of(off, size) == sweep.boundary);

        held = carcer_bounds_stored(series, held, carcer_pick(at_end, off, sweep.boundary),
                                    carcer_bounds_at(held, EMBED_CALL(embed_atomic_word_table.load,
                                                                      EmbedAtomicWordLoadCfg, .word = &series->bounds))
                                        .top);
        EMBED_CALL(memor.cpy, MemoriaCfg,
                   .dst = carcer_pick_at(sweep.found, series->base + sweep.at + CARCER_WORD, &series->sink),
                   .src = series->base + payload, .bytes = size & sweep.found);
        // the copy's words: its owner word the cell's own, carried over, and its header; then the entry names it
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, sweep.found, carcer_foot_of(sweep.at, retained)),
                   .value = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                       .word = carcer_word_at(series, carcer_foot_of(off, size))));
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, sweep.found, sweep.at),
                   .value = carcer_word(retained, CARCER_BUSY));
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = (embed_atomic_word *)carcer_pick_at(sweep.found, &entry->word, &series->sink),
                   .value = sweep.at + CARCER_WORD);
        // a run too short to split stays whole. The bytes it carries past the cell's count to the cell's owner,
        // since the release counts off what the header says
        counts[(sweep.found & carcer_all(retained > size)) & 1u](
            series,
            carcer_owner_found(EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                          .word = carcer_word_at(series, carcer_foot_of(off, size)))),
            retained - size, carcer_all(1));
        // the cell left behind goes free, its owner word none and its payload zeroed where the option wipes
        mmgr_buf_zero(series->base + payload, size & sweep.found & wipes);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, sweep.found, carcer_foot_of(off, size)), .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg,
                   .word = carcer_word_picked(series, sweep.found, off), .value = carcer_word(size, CARCER_FREE));
        moved |= sweep.found;
        refused = carcer_pick(is & ~sweep.found, size, refused);
        below = carcer_pick(is, payload, below);
    }
    seen->percent = carcer_fragmentation(seen->end, seen->busy);
    // A run larger than the cell splits, and its rest stays free under the end with the cell's old place above it.
    // The persistent trim bit makes the open sweep the tier, which winds the end back over them (Move.lean,
    // move_ends). A release of the moved cell then finds it at the boundary.
    // Explicit cast carries the pick into the closed word's width
    (void)EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg, .word = &series->closed,
                     .value = (embed_atomic_word_value)carcer_pick(moved, CARCER_TRIM_PERSISTENT, 0u));
    carcer_opened(series);
    // Explicit cast narrows the mask's low bit to the embed_bool container
    return (embed_bool)(moved & 1u);
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_buf_move(SeriesCellularum *series)
{
    CarcerSeen seen = {0u, 0u, 0u, 0u};

    return carcer_moved(series, &seen);
}

/**
 * @brief Whether the mover reads the cellblock quiet. Quiet is twice the lanes open at or under the option's
 *        width plus one, and no pass since the last reading.
 *
 * @param[in]     series  Cellblock to read [BORROWS].
 * @param[in]     movable The option [BORROWS].
 * @param[in,out] passes  The passes at the last reading, moved to the passes now [BORROWS].
 * @return                EMBED_TRUE where it is quiet.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_bool carcer_quiet(const SeriesCellularum *series, const CarcerMovable *movable,
                                                       embed_atomic_word_value *passes)
{
    const embed_atomic_word_value passes_now =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->passes);
    const embed_bool steady = (passes_now == *passes);
    const embed_u32 open_lane_count =
        EMBED_CALL(embed_turnstile_table.open_lane_count, EmbedTurnstileOpenLaneCountCfg, .set = &series->turnstiles);

    *passes = passes_now;
    return steady && ((open_lane_count * 2u) <= (movable->width + 1u));
}

/**
 * @brief What the mover holds from one of its readings to the next.
 *
 * @note tried holds after a sort that ran until no cell would move, and seen is then what its last step saw. A
 *       sort that backed off leaves tried clear, since cells are left that it did not try.
 */
typedef struct
{
    CarcerSeen seen;                /**< What the last step of the last sort saw. */
    embed_atomic_word_value passes; /**< The passes at the last reading. */
    embed_u32 wait;                 /**< The milliseconds until the next reading. */
    embed_u32 hold;                 /**< The hold-off after the last sort in milliseconds, 0 for none. */
    embed_u32 due;                  /**< The milliseconds of the hold-off still to wait. */
    embed_u32 left;                 /**< The fragmentation a reading rises over to end the hold-off. */
    embed_u32 quiet;                /**< The readings in a row that found the cellblock quiet, up to those needed. */
    embed_bool tried;               /**< Whether no cell could move at the last step. */
    embed_bool rested;              /**< Whether the last reading was settled. */
} CarcerMoverHold;

/** @brief A wait doubled, up to a bound. The test halves the bound, and so no double passes what the type counts. */
EMBED_HOST_DEVICE EMBED_INLINE embed_u32 carcer_doubled(embed_u32 wait, embed_u32 most)
{
    return (wait < (most / 2u)) ? (wait * 2u) : most;
}

/** @brief The wait until the next reading in a hold-off: what is left of it, from one reading's time to the idle max.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_u32 carcer_hold_wait(embed_u32 due)
{
    const embed_u32 most = (due < MMGR_MOVABLE_IDLE_MAX_MS) ? due : MMGR_MOVABLE_IDLE_MAX_MS;

    return (most > MMGR_MOVABLE_READ_MS) ? most : MMGR_MOVABLE_READ_MS;
}

/**
 * @brief One sort. Cells moved one at a time, the cellblock opened between moves and the processor yielded. It
 *        ends when no cell moves, or when a pass or the lanes open say that the moves meet pressure.
 *
 * @param[in,out] series  Cellblock whose cells to move [BORROWS].
 * @param[in]     movable The option [BORROWS].
 * @param[in,out] mover   What the mover holds [BORROWS].
 * @param[in]     hard    Whether the sort has a hard start.
 * @note A sort that moved cells until none was left has no hold-off after it. One that moved none, and one that backed
 *       off, double the hold-off up to MMGR_MOVABLE_BACKOFF_MAX_MS.
 * @note A hard start that backed off reads again after MMGR_MOVABLE_READ_MS, and so it moves a cell at each reading at
 *       the fewest.
 */
EMBED_HOST_DEVICE static void carcer_sort_run(SeriesCellularum *series, const CarcerMovable *movable,
                                              CarcerMoverHold *mover, embed_bool hard)
{
    embed_bool steady = EMBED_TRUE;
    embed_bool moving = EMBED_TRUE;
    embed_bool moved = EMBED_FALSE;

    movable->thread_moving(EMBED_TRUE);
    while (steady && moving)
    {
        moving = carcer_moved(series, &mover->seen);
        moved = moved || moving;
        movable->thread_yield();
        steady = carcer_quiet(series, movable, &mover->passes);
    }
    movable->thread_moving(EMBED_FALSE);

    const embed_u32 from = (mover->hold != 0u) ? mover->hold : MMGR_MOVABLE_READ_MS;

    mover->tried = !moving;
    mover->hold = (!moving && moved) ? 0u : carcer_doubled(from, MMGR_MOVABLE_BACKOFF_MAX_MS);
    mover->due = mover->hold;
    // a sort that backed off knows no fragmentation that it leaves, and no reading rises over 100
    mover->left = moving ? 100u : mover->seen.percent;
    mover->wait = (hard && moving) ? MMGR_MOVABLE_READ_MS : carcer_hold_wait(mover->due);
}

/** @brief The row of the sort table a reading that calls for no sort takes. */
EMBED_HOST_DEVICE static void carcer_sort_none(SeriesCellularum *series,                             // NOSONAR
                                               const CarcerMovable *movable, CarcerMoverHold *mover, // NOSONAR
                                               embed_bool hard)
{
    (void)series;
    (void)movable;
    (void)mover;
    (void)hard;
}

/**
 * @brief One of the mover's readings of its cellblock, and the sort it starts where the reading calls for one.
 *
 * @param[in,out] series  Cellblock whose cells to move [BORROWS].
 * @param[in]     movable The option [BORROWS].
 * @param[in,out] mover   What the mover holds [BORROWS].
 * @note A reading under MMGR_MOVABLE_SETTLE_PERCENT settles everything. A reading over it calls for a sort only where
 *       the cellblock changed since a step that found no cell to move. Each take, each movable give and each claim of
 *       an entry counts a pass, and a persistent give takes bytes off the count. So the passes and the bytes in use
 *       say that nothing changed (Record.lean, unchanged_none).
 * @note Under MMGR_MOVABLE_KNEE_PERCENT the sort is a best attempt. It waits out the hold-off, and it waits for
 *       MMGR_MOVABLE_QUIET_READINGS quiet readings in a row. A reading that rises over what the last sort left ends
 *       the hold-off, and the next hold-off still doubles from it.
 * @note At the knee and over it the sort has a hard start: at this reading, with no wait for quiet and none for the
 *       hold-off. It asks for a change of the bytes in use or of the end. A pass alone can be a read of a cell.
 * @note A reading that nothing calls to act on doubles the wait up to MMGR_MOVABLE_IDLE_MAX_MS. The first reading over
 *       the threshold after a settled one waits MMGR_MOVABLE_READ_MS again (Mover.lean, rise_wakes).
 */
EMBED_HOST_DEVICE EMBED_INLINE void carcer_mover_read(SeriesCellularum *series, const CarcerMovable *movable,
                                                      CarcerMoverHold *mover)
{
    static void (*const sorts_run[2])(SeriesCellularum *, const CarcerMovable *, CarcerMoverHold *,
                                      embed_bool) = {carcer_sort_none, carcer_sort_run};
    // Explicit casts take the end and the bytes in use to one type, which has the width of both
    const embed_atomic_word_value end = (embed_atomic_word_value)mmgr_series_cellularum_persistent_end(series);
    const embed_atomic_word_value busy =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->persistent_in_use);
    const embed_u32 percent = carcer_fragmentation(end, busy);
    const embed_bool steady = carcer_quiet(series, movable, &mover->passes);
    const embed_bool settled = (percent < MMGR_MOVABLE_SETTLE_PERCENT);
    const embed_bool relaid = !mover->tried || (busy != mover->seen.busy) || (end != mover->seen.end);
    const embed_bool changed = !settled && (relaid || (mover->passes != mover->seen.passes));
    const embed_bool ends = settled || (percent > mover->left) || (mover->due <= mover->wait);
    const embed_u32 due = ends ? 0u : (mover->due - mover->wait);
    const embed_bool open = changed && (due == 0u);
    const embed_u32 counted = (mover->quiet < MMGR_MOVABLE_QUIET_READINGS) ? (mover->quiet + 1u) : mover->quiet;
    const embed_u32 quiet = (changed && steady) ? counted : 0u;
    const embed_bool hard = !settled && relaid && (percent >= MMGR_MOVABLE_KNEE_PERCENT);
    const embed_bool sorts = hard || (open && (quiet >= MMGR_MOVABLE_QUIET_READINGS));
    const embed_u32 doubled = carcer_doubled(mover->wait, MMGR_MOVABLE_IDLE_MAX_MS);
    const embed_u32 idle = steady ? doubled : MMGR_MOVABLE_READ_MS;
    const embed_u32 held = (due != 0u) ? carcer_hold_wait(due) : doubled;
    const embed_u32 over = (mover->rested || open) ? MMGR_MOVABLE_READ_MS : held;

    mover->tried = mover->tried && !settled;
    mover->left = settled ? 0u : mover->left;
    mover->hold = settled ? 0u : mover->hold;
    mover->due = due;
    mover->quiet = sorts ? 0u : quiet;
    mover->rested = settled;
    mover->wait = settled ? idle : over;
    sorts_run[sorts ? 1u : 0u](series, movable, mover, hard);
}

EMBED_HOST_DEVICE void mmgr_movable_run(SeriesCellularum *series)
{
    const CarcerMovable *const movable = carcer_movable_of(series);
    CarcerMoverHold mover = {{0u, 0u, 0u, 0u}, 0u, MMGR_MOVABLE_READ_MS, 0u, 0u, 0u, 0u, EMBED_FALSE, EMBED_FALSE};

    mover.passes = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &movable->passes);
    while (movable->thread_wait(mover.wait))
    {
        carcer_mover_read(series, movable, &mover);
    }
}

/**
 * @brief What the thread the program gave runs.
 *
 * @param[in,out] context The cellblock [BORROWS].
 */
EMBED_HOST_DEVICE static void carcer_mover_entered(void *context)
{
    mmgr_movable_run((SeriesCellularum *)context);
}

/** @brief A yield of nothing, for a program that gave no thread_yield. */
EMBED_HOST_DEVICE static void carcer_yield_none(void)
{
    // A program that gave no yield has no processor to give back, and so this call does nothing
}

/** @brief A move report of nothing, for a program that gave no thread_moving. */
EMBED_HOST_DEVICE static void carcer_moving_none(embed_bool moving)
{
    (void)moving;
}

/** @brief A thread start of nothing, for a program that gave no thread or no wait: the option on, nothing to move a
 * cell.
 */
EMBED_HOST_DEVICE static embed_bool carcer_started_none(void (*run)(void *context), void *context)
{
    (void)run;
    (void)context;
    return EMBED_TRUE;
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_init(SeriesCellularum *series, const CarcerMovableInitCfg *args,
                                               embed_bool wipes)
{
    const embed_word words = (embed_word)((args->cells + MMGR_MOVABLE_CLAIM_BITS - 1u) / MMGR_MOVABLE_CLAIM_BITS);
    const embed_word fits =
        carcer_all(carcer_movable_of(series) == EMBED_NULL) & carcer_all(args->storage != EMBED_NULL) &
        carcer_all(args->cells != 0u) & carcer_all(args->width != 0u) &
        carcer_all(args->storage_bytes >= MMGR_MOVABLE_STORAGE_BYTES(args->cells, args->width, args->rows));

    if (fits == 0u)
    {
        return EMBED_FALSE;
    }
    embed_u8 *const storage = (embed_u8 *)args->storage;
    CarcerMovable *const movable = (CarcerMovable *)args->storage;
    embed_u8 *const entries = storage + MMGR_MOVABLE_HEAD_BYTES;
    embed_u8 *const claimed = entries + (args->cells * EMBED_SIZEOF(embed_atomic_word));
    embed_u8 *const rows = claimed + (words * EMBED_SIZEOF(embed_atomic_word));

    movable->entry = (CarcerMovableEntry *)(void *)entries;
    movable->cells = args->cells;
    movable->claimed = (embed_atomic_word *)(void *)claimed;
    movable->claimed_words = words;
    movable->row = (CarcerTouchRow *)(void *)rows;
    movable->rows = args->rows;
    movable->width = args->width;
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &movable->passes, .value = 0u);
    movable->wipes = wipes;
    // a call the program gave none of is the call of nothing
    movable->thread_id = (args->thread_id != EMBED_NULL) ? args->thread_id : &carcer_thread_none;
    movable->thread_wait = args->thread_wait;
    movable->thread_yield = (args->thread_yield != EMBED_NULL) ? args->thread_yield : &carcer_yield_none;
    movable->thread_moving = (args->thread_moving != EMBED_NULL) ? args->thread_moving : &carcer_moving_none;
    // the bits past the cells in the last word of claimed stay set for good: no claim lands on them
    const embed_word spare = (embed_word)((words * MMGR_MOVABLE_CLAIM_BITS) - args->cells);
    const embed_atomic_word_value past = ~(((embed_atomic_word_value)1u << (MMGR_MOVABLE_CLAIM_BITS - spare)) - 1u) &
                                         (0u - (embed_atomic_word_value)(spare != 0u));

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &movable->claimed[words - 1u],
               .value = past);
    // Explicit cast carries the state's address as the integer the word holds
    EMBED_CALL(embed_atomic_uptr_table.store, EmbedAtomicUptrStoreCfg, .word = &series->movable,
               .value = (embed_atomic_uptr_value)(embed_address)movable);
    const int threaded = (args->thread_started != EMBED_NULL) && (args->thread_wait != EMBED_NULL);
    embed_bool (*const started)(void (*)(void *), void *) = threaded ? args->thread_started : &carcer_started_none;

    return started(carcer_mover_entered, series);
}

EMBED_HOST_DEVICE embed_word mmgr_movable_queue_depth(const SeriesCellularum *series)
{
    const CarcerMovable *const movable = carcer_movable_of(series);

    // Explicit cast reads the readers queued as the count it is
    return (embed_word)EMBED_CALL(embed_atomic_u32_table.load, EmbedAtomicU32LoadCfg,
                                  .word = &series->turnstiles.queue_length) &
           carcer_all(movable != EMBED_NULL);
}

EMBED_HOST_DEVICE embed_bool mmgr_movable_touches(const SeriesCellularum *series, embed_word at, embed_word *id,
                                                  embed_word *touches)
{
    const CarcerMovable *const movable = carcer_movable_of(series);
    const embed_word has = carcer_all(movable != EMBED_NULL);
    const CarcerMovable *const option =
        (const CarcerMovable *)carcer_pick_at(has, (void *)(embed_address)movable, &carcer_movable_none);
    const embed_word rows = has & carcer_all(at < option->rows);
    const CarcerTouchRow *const row =
        (const CarcerTouchRow *)carcer_pick_at(rows, &option->row[at & rows], &carcer_row_none);
    const embed_atomic_word_value key =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &row->key);
    const embed_word used = rows & carcer_all(key != 0u);
    const embed_word others = used & carcer_all(key == CARCER_ROW_OTHERS);

    // Explicit casts read the words as the id and the count they hold
    *id = carcer_pick(others, MMGR_WORD_MAX, (embed_word)(((embed_word)key - 1u) & used));
    *touches =
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &row->touches) & used;
    // Explicit cast narrows the mask's low bit to the embed_bool container
    return (embed_bool)(used & 1u);
}

EMBED_HOST_DEVICE embed_bool mmgr_buf_inside(const SeriesCellularum *series, const void *at)
{
    // Explicit casts to embed_address let one unsigned compare cover both ends: below base wraps high. Explicit cast
    // narrows the int result of < to the embed_bool container
    return (embed_bool)(((embed_address)at - (embed_address)series->base) < series->size);
}

/**
 * @brief Both boundaries as offsets, read outside a pass, in a cellblock whose frames stay at bank 0: the boundary
 *        word alone.
 *
 * @param[in] series Cellblock to read, of two banks or less [BORROWS].
 * @return           The two boundaries, each its position.
 * @note A cellblock of two banks or less has a frame cap of 0, and no writer changes its frames (Banks.frames_still).
 */
EMBED_HOST_DEVICE static CarcerBounds carcer_bounds_read_still(const SeriesCellularum *series)
{
    return carcer_bounds_at(0u,
                            EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds));
}

/**
 * @brief Both boundaries as offsets, read outside a pass, in a cellblock whose frames can change. The read takes the
 *        epoch, the frames, the boundary word and the epoch again, until the two agree and are even.
 *
 * @param[in] series Cellblock to read [BORROWS].
 * @return           The two boundaries, each its frame's base and its position.
 * @note A writer moves the epoch to odd before it changes the frames and back to even after. Two epochs that agree
 *       bound a read with no change of frame between them, and so the frames and the word name one instant
 *       (Banks.reader_pair). A read waits out at most the three stores of a writer that changes the frames. Each
 *       load acquires, so the later loads stay after the earlier ones.
 */
EMBED_HOST_DEVICE static CarcerBounds carcer_bounds_read_framed(const SeriesCellularum *series)
{
    embed_atomic_word_value first = 1u;
    embed_atomic_word_value last = 0u;
    embed_atomic_word_value frames = 0u;
    embed_atomic_word_value word = 0u;

    while ((first != last) || ((first & 1u) != 0u))
    {
        first = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->epoch);
        frames = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->closed);
        word = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds);
        last = EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->epoch);
    }
    return carcer_bounds_at(frames, word);
}

/**
 * @brief Both boundaries as offsets, read outside a pass. The cellblock's size picks the read: the boundary word
 *        alone where the frames stay at bank 0, and the epoch's read where they can change.
 *
 * @param[in] series Cellblock to read [BORROWS].
 * @return           The two boundaries.
 */
EMBED_HOST_DEVICE EMBED_INLINE CarcerBounds carcer_bounds_read(const SeriesCellularum *series)
{
    static CarcerBounds (*const reads[2])(const SeriesCellularum *) = {carcer_bounds_read_still,
                                                                       carcer_bounds_read_framed};

    // A bank count over two gives a cap over 0, and so no run takes the arm where that cap is 0
    return reads[(unsigned int)(MMGR_CARCER_FRAME_CAP(series->size) != 0u)](series); // GCOVR_EXCL_BR_LINE
}

EMBED_HOST_DEVICE embed_word mmgr_series_cellularum_persistent_end(const SeriesCellularum *series)
{
    return carcer_bounds_read(series).end;
}

EMBED_HOST_DEVICE embed_word mmgr_series_cellularum_temporary_top(const SeriesCellularum *series)
{
    return carcer_bounds_read(series).top;
}

EMBED_HOST_DEVICE embed_word mmgr_buf_available(SeriesCellularum *series)
{
    carcer_owed_serviced(series);
    const CarcerBounds bounds = carcer_bounds_read(series);

    // a top below the end is a refused bump's overrun not yet settled: the gap reads 0
    return (bounds.top - bounds.end) & carcer_all(bounds.top >= bounds.end);
}

EMBED_HOST_DEVICE embed_word mmgr_buf_align_up(embed_word size)
{
    return carcer_round(size);
}

EMBED_HOST_DEVICE embed_word mmgr_buf_bytes_needed(embed_u64 count, embed_u64 size, embed_u64 extra)
{
    const embed_u64 count_high = count >> 32u;
    const embed_u64 count_low = count & 0xFFFFFFFFu;
    const embed_u64 size_high = size >> 32u;
    const embed_u64 size_low = size & 0xFFFFFFFFu;
    // a product that fits has a high half of 0 in one factor, and then one of these two terms is 0
    const embed_u64 cross = (count_high * size_low) + (count_low * size_high);
    const embed_u64 low = count_low * size_low;
    const embed_u64 product = low + (cross << 32u);
    const embed_u64 total = product + extra;
    // the shift by a whole word goes in two halves, since a shift by the full width of embed_u64 has no meaning in C
    const embed_u64 past_word = (total >> (EMBED_WORD_BITS / 2u)) >> (EMBED_WORD_BITS / 2u);
    const embed_word fits = (carcer_all(count_high == 0u) | carcer_all(size_high == 0u)) &
                            carcer_all((cross >> 32u) == 0u) & carcer_all(product >= low) &
                            carcer_all(total >= product) & carcer_all(past_word == 0u);

    // Explicit cast narrows to the word, and fits says that no bit is lost
    return carcer_pick(fits, (embed_word)total, MMGR_WORD_MAX);
}

EMBED_HOST_DEVICE void mmgr_series_cellularum_emptied(SeriesCellularum *series)
{
    // a cellblock over a hospes pool not yet placed has size 0, and both boundaries and every field stay at 0
    const embed_word placed = carcer_all(series->size != 0u);

    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->bounds,
               .value = MMGR_CARCER_BOUNDS_AT_REST(series->size) & carcer_atomic_mask(placed));
#if MMGR_CARCER_REGIONS > 0u
    EMBED_CALL(memor.set, MemoriaCfg, .dst = series->regions, .bytes = EMBED_SIZEOF(series->regions), .val = 0u);
#endif
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->persistent_overrun,
               .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->temporary_overrun, .value = 0u);
#if MMGR_ENABLE_HW_MEM_CAPACITY_CB
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->persistent_high_water,
               .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->temporary_high_water,
               .value = 0u);
#endif
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->in_use, .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->persistent_in_use, .value = 0u);
    EMBED_CALL(embed_atomic_uptr_table.store, EmbedAtomicUptrStoreCfg, .word = &series->movable, .value = 0u);
    // Explicit cast carries the mask into the closed word's width, which is embed_word's
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->closed,
               .value = MMGR_CARCER_CLOSED_AT_REST(series->size) & carcer_atomic_mask(placed));
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->epoch, .value = 0u);
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &series->sink, .value = 0u);
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &series->turnstiles, .bytes = EMBED_SIZEOF(series->turnstiles), .val = 0u);
}

EMBED_HOST_DEVICE embed_bool mmgr_series_cellularum_placed(SeriesCellularum *series, embed_u8 *storage,
                                                           embed_word bytes)
{
    const embed_word least = (embed_word)MMGR_CARCER_REGION_AREA + (2u * (embed_word)MMGR_CARCER_ALIGN);
    const embed_word fits = carcer_all(storage != EMBED_NULL) & carcer_all(bytes >= least) &
                            carcer_all(MMGR_CARCER_BANK_COUNT(bytes) <= MMGR_CARCER_BANK_FIELD_MASK);

    series->base = (embed_u8 *)carcer_pick_at(fits, storage, series->base);
    series->size = carcer_pick(fits, bytes, series->size);
    mmgr_series_cellularum_emptied(series);
    return (embed_bool)(fits & 1u);
}

EMBED_HOST_DEVICE void mmgr_series_cellularum_idle_each(SeriesCellularum *series, CarcerIdleEach each, void *context)
{
    const embed_atomic_word_value held = carcer_shut(series);
    const CarcerBounds bounds = carcer_bounds_at(
        held, EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &series->bounds));
    const embed_word end = bounds.end;
    const embed_word top = bounds.top;

    // the gap between the tiers; a top below the end is a refused bump's overrun not yet settled, and the gap reads 0
    each(context, series->base + end, (top - end) & carcer_all(top >= end));
#if MMGR_CARCER_REGIONS > 0u
    for (embed_word region = 0u; region < (embed_word)MMGR_CARCER_REGION_COUNT; region += 1u)
    {
        const embed_word region_end = carcer_region_end(series, region);
        const embed_word bytes = carcer_region_bytes(region);

        // the region's room from its start up to its depth: the stack grows down from its end
        each(context, series->base + (region_end - bytes), bytes - carcer_region_depth(series, region));
    }
#endif
    carcer_opened(series);
}
