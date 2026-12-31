/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file locus_carcerum_fuzz.c
 * @brief A libFuzzer harness over every LocusCarcerum entry, on one cellblock: takes of both tiers at any size,
 *        a size past the cellblock's among them. Gives plain and with a zero fill, growths plain and with a
 *        zero fill, and gives and growths that name the wrong owner. All run against a model of the cells in
 *        place, every payload filled with its cell's mark and read back before it goes. The owner lookups, the
 *        gap, the fragmentation, the round and the zero fill run beside them. On a second cellblock with the
 *        movable option: movable takes, writes, reads, compares, measures, gives and moves against a copy of
 *        each cell's bytes. Each cellblock reads idle once every cell goes back.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#include "locus_carcerum/locus_carcerum.h"

#include "fuzz_input.h"

#include "embed_types.h"
#include <stdlib.h>
#include <string.h>

#define FUZZ_BYTES 16384u
#define FUZZ_LIVE_MAX 64u
#define FUZZ_MOVING_BYTES 8192u
#define FUZZ_MOVING_CELLS 16u
#define FUZZ_MOVING_MAX 512u

#define FUZZ_OWNERS(owner_) owner_(s_f0, "f0") owner_(s_f1, "f1") owner_(s_f2, "f2") owner_(s_f3, "f3")
MMGR_OWNERS(FUZZ_OWNERS)

ParsMemoriaeInternae(fuzzed, FUZZ_BYTES);
ParsMemoriaeInternae(moving, FUZZ_MOVING_BYTES);
ParsMemoriaeInternae(moving_option, MMGR_MOVABLE_STORAGE_BYTES(FUZZ_MOVING_CELLS, 1u, 0u));
LocusCarcerum(fuzz, MMGR_MINIMUM_SECURITY(fuzzed));
LocusCarcerum(mover, MMGR_MINIMUM_SECURITY(moving));

#define BLOCK (&fuzz_fuzzed_ctx)
#define MOVING (&mover_moving_ctx)

/** @brief One cell the model is: its payload, its bytes, its mark, its owner and whether it is temporary. */
typedef struct
{
    embed_u8 *payload;
    embed_word bytes;
    embed_u8 mark;
    unsigned int owner;
    int temporary;
} FuzzLive;

/** @brief One movable cell the model is: its identity, its bytes and a copy of what they hold. */
typedef struct
{
    const CarcerMovableEntry *entry;
    embed_word bytes;
    unsigned int owner;
    embed_u8 copy[FUZZ_MOVING_MAX];
} FuzzMovable;

static const CellOwner *s_owner[4];
static FuzzLive s_live[FUZZ_LIVE_MAX];
static unsigned int s_count;
static FuzzMovable s_movable[FUZZ_MOVING_CELLS];
static unsigned int s_movable_count;
static int s_option_assigned;
static int s_misnamed_expected;
static unsigned int s_misnamed_told;

/** @brief Told of a give or growth that names the wrong owner: expected where the harness named one, a stop where not.
 */
void mmgr_carcer_owner_misnamed(const CellOwner *named, const CellOwner *cell_owner, embed_word bytes)
{
    (void)bytes;
    fuzz_check(s_misnamed_expected && (named != cell_owner), "a give or growth is told misnamed only where it was");
    s_misnamed_told += 1u;
}

static void checked(const FuzzLive *live)
{
    for (embed_word at = 0u; at < live->bytes; at += 1u)
    {
        fuzz_check(live->payload[at] == live->mark, "a cell's payload holds its mark until it goes");
    }
}

static int zeroed(const embed_u8 *bytes, embed_word size)
{
    for (embed_word at = 0u; at < size; at += 1u)
    {
        if (bytes[at] != 0u)
        {
            return 0;
        }
    }
    return 1;
}

static void removed(unsigned int at)
{
    s_live[at] = s_live[s_count - 1u];
    s_count -= 1u;
}

static void gone(unsigned int at, int wiping)
{
    FuzzLive *const live = &s_live[at];
    checked(live);
    fuzz_check(mmgr_owner_of_buf(BLOCK, live->payload) == s_owner[live->owner],
               "a cell counts to the owner that took it");
    if (wiping)
    {
        mmgr_max_security_buf_release(BLOCK, live->payload, s_owner[live->owner]);
        fuzz_check(zeroed(live->payload, live->bytes), "a zeroing give zeroes the cell");
    }
    else
    {
        mmgr_buf_release(BLOCK, live->payload, s_owner[live->owner]);
    }
    removed(at);
}

/** @brief A request size: mostly a fit, sometimes zero, sometimes past the cellblock's. */
static embed_word drawn_size(FuzzInput *input, embed_u8 arg)
{
    const embed_u8 type = fuzz_byte(input);
    switch (type & 15u)
    {
    case 0:
        return MMGR_WORD_MAX - (embed_word)(type >> 4);
    case 1:
        return FUZZ_BYTES + 1u + (embed_word)(type >> 4);
    case 2:
        return 0u;
    default:
        return (embed_word)arg * 4u + 1u;
    }
}

/** @brief The state a refused call must leave: both boundaries, the gap and every owner's count. */
typedef struct
{
    embed_word end;
    embed_word top;
    embed_word available;
    embed_word in_use[4];
} BlockState;

static BlockState state_of(void)
{
    BlockState state;
    state.end = mmgr_series_cellularum_persistent_end(BLOCK);
    state.top = mmgr_series_cellularum_temporary_top(BLOCK);
    state.available = mmgr_buf_available(BLOCK);
    for (unsigned int each = 0u; each < 4u; each += 1u)
    {
        state.in_use[each] = mmgr_owner_in_use(s_owner[each]);
    }
    return state;
}

static void unchanged(const BlockState *before, const char *what)
{
    const BlockState after = state_of();
    fuzz_check(memcmp(before, &after, EMBED_SIZEOF(after)) == 0, what);
}

static void taken(FuzzInput *input, embed_u8 op, embed_u8 arg, unsigned int owner, embed_u8 mark)
{
    if (s_count >= FUZZ_LIVE_MAX)
    {
        return;
    }
    const embed_word bytes = drawn_size(input, arg);
    const int temporary = (op & 0x40u) != 0u;
    const int wiping = (op & 0x80u) != 0u;
    const BlockState before = state_of();
    embed_u8 *payload;
    if (temporary)
    {
        payload = wiping ? mmgr_temporary_max_security_buf_alloc(BLOCK, bytes, s_owner[owner])
                         : mmgr_temporary_buf_alloc(BLOCK, bytes, s_owner[owner]);
    }
    else
    {
        payload = wiping ? mmgr_persistent_max_security_buf_alloc(BLOCK, bytes, s_owner[owner])
                         : mmgr_persistent_buf_alloc(BLOCK, bytes, s_owner[owner]);
    }
    if (bytes > FUZZ_BYTES)
    {
        fuzz_check(payload == EMBED_NULL, "a take past the cellblock's size is refused");
    }
    if (payload == EMBED_NULL)
    {
        unchanged(&before, "a refused take changes nothing");
        return;
    }
    fuzz_check(mmgr_buf_inside(BLOCK, payload) != 0, "a cell lies in its cellblock's bytes");
    fuzz_check(((embed_address)payload % MMGR_CARCER_ALIGN) == 0u, "a cell's payload is aligned");
    fuzz_check(mmgr_owner_of_buf(BLOCK, payload) == s_owner[owner], "a cell counts to the owner that took it");
    fuzz_check(mmgr_owner_in_use(s_owner[owner]) >= before.in_use[owner] + bytes,
               "a take counts its bytes to its owner");
    memset(payload, mark, bytes);
    s_live[s_count] = (FuzzLive){payload, bytes, mark, owner, temporary};
    s_count += 1u;
}

static void grown(FuzzInput *input, embed_u8 op, embed_u8 arg, unsigned int owner)
{
    if (s_count == 0u)
    {
        return;
    }
    FuzzLive *const live = &s_live[arg % s_count];
    const embed_word size = drawn_size(input, fuzz_byte(input));
    const int wiping = (op & 0x80u) != 0u;
    const int misnamed = (op & 0x40u) != 0u;
    const unsigned int named = misnamed ? ((live->owner + 1u + owner % 3u) % 4u) : live->owner;
    const BlockState before = state_of();
    const unsigned int told = s_misnamed_told;

    s_misnamed_expected = misnamed;
    embed_u8 *const grew = wiping ? mmgr_max_security_buf_grow(BLOCK, live->payload, size, s_owner[named])
                                  : mmgr_buf_grow(BLOCK, live->payload, size, s_owner[named]);
    s_misnamed_expected = 0;
    if (misnamed)
    {
        fuzz_check((grew == EMBED_NULL) && (s_misnamed_told == told + 1u),
                   "a growth naming the wrong owner is told and refused");
    }
    if (size > FUZZ_BYTES)
    {
        fuzz_check(grew == EMBED_NULL, "a growth past the cellblock's size is refused");
    }
    if (grew == EMBED_NULL)
    {
        unchanged(&before, "a refused growth changes nothing");
        checked(live);
        return;
    }
    fuzz_check(live->temporary ? (grew <= live->payload) : (grew == live->payload),
               "a persistent cell grows where it is, a temporary one moves down");
    for (embed_word at = 0u; at < live->bytes; at += 1u)
    {
        fuzz_check(grew[at] == live->mark, "a growth retains the bytes the cell carried");
    }
    if (size > live->bytes)
    {
        // A cell carries its request rounded to a word, and one word for a request of nothing
        const embed_word carried = (live->bytes == 0u) ? MMGR_CARCER_ALIGN : mmgr_buf_align_up(live->bytes);
        if (wiping && (size > carried) && !zeroed(grew + carried, size - carried))
        {
            embed_word first = carried;
            while (grew[first] == 0u)
            {
                first += 1u;
            }
            fprintf(stderr, "%s growth from %zu bytes (%zu carried) to %zu, moved by %lld: byte %zu reads 0x%02x\n",
                    live->temporary ? "temporary" : "persistent", live->bytes, carried, size,
                    (long long)(live->payload - grew), first, grew[first]);
            fuzz_failed("a zeroing growth zeroes the bytes it adds");
        }
        memset(grew + live->bytes, live->mark, size - live->bytes);
        live->bytes = size;
    }
    live->payload = grew;
    fuzz_check(mmgr_owner_of_buf(BLOCK, grew) == s_owner[live->owner], "a grown cell counts to its owner");
}

static void misnamed_give(unsigned int at, unsigned int shift)
{
    FuzzLive *const live = &s_live[at];
    const unsigned int named = (live->owner + 1u + shift % 3u) % 4u;
    const BlockState before = state_of();
    const unsigned int told = s_misnamed_told;
    s_misnamed_expected = 1;
    mmgr_buf_release(BLOCK, live->payload, s_owner[named]);
    s_misnamed_expected = 0;
    fuzz_check(s_misnamed_told == told + 1u, "a give naming the wrong owner is told");
    unchanged(&before, "a give naming the wrong owner changes nothing");
    checked(live);
}

static void lookups(FuzzInput *input)
{
    const embed_u8 local = 0u;
    fuzz_check(mmgr_buf_inside(BLOCK, &local) == 0, "bytes outside the cellblock are not its");
    fuzz_check(mmgr_owner_of_buf(BLOCK, EMBED_NULL) == EMBED_NULL, "no prisoner counts to no owner");
    fuzz_check(mmgr_buf_available(BLOCK) ==
                   mmgr_series_cellularum_temporary_top(BLOCK) - mmgr_series_cellularum_persistent_end(BLOCK),
               "the gap is the top less the end");
    fuzz_check(
        (mmgr_series_cellularum_persistent_high_water(BLOCK) == 0u) ||
            (mmgr_series_cellularum_persistent_high_water(BLOCK) >= mmgr_series_cellularum_persistent_end(BLOCK)),
        "the persistent mark, where the build tracks one, is at or past the end");
    fuzz_check(mmgr_series_cellularum_fragmentation(BLOCK) <= 100u, "fragmentation reads as a percent");
    for (unsigned int each = 0u; each < 4u; each += 1u)
    {
        fuzz_check(mmgr_owner_high_water(s_owner[each]) >= mmgr_owner_in_use(s_owner[each]),
                   "an owner's mark is at or past its count");
        fuzz_check(mmgr_owner_listed(s_owner[each]) != 0, "a registered owner is listed");
    }
    const embed_word size = (embed_word)fuzz_word(input) % (MMGR_WORD_MAX - MMGR_CARCER_ALIGN);
    const embed_word rounded = mmgr_buf_align_up(size);
    fuzz_check((rounded >= size) && (rounded - size < MMGR_CARCER_ALIGN) && ((rounded % MMGR_CARCER_ALIGN) == 0u),
               "the rounding takes a size up to the next whole word");
    embed_u8 scratch[64];
    memset(scratch, 0xEE, EMBED_SIZEOF(scratch));
    const embed_word wiped = fuzz_below(input, EMBED_SIZEOF(scratch) + 1u);
    mmgr_buf_zero(scratch, wiped);
    fuzz_check(zeroed(scratch, wiped) && ((wiped == EMBED_SIZEOF(scratch)) || (scratch[wiped] == 0xEEu)),
               "buf_zero zeroes the bytes it is told and no others");
    const embed_u64 count = fuzz_edge_word(input);
    const embed_u64 item = fuzz_edge_word(input);
    const embed_u64 extra = fuzz_edge_word(input);
    // the most items the word holds beside the extra bytes, by a division, which does not wrap
    const embed_u64 beside = (embed_u64)MMGR_WORD_MAX - extra;
    const int holds = (extra <= (embed_u64)MMGR_WORD_MAX) && ((item == 0u) || (count <= beside / item));
    fuzz_check(mmgr_buf_bytes_needed(count, item, extra) ==
                   (holds ? (embed_word)(count * item + extra) : MMGR_WORD_MAX),
               "the bytes needed are the total, or the largest word where the word cannot hold it");
}

static void movable_assigned(void)
{
    if (s_option_assigned)
    {
        return;
    }
    memset(mmgr_pars_storage_moving_option, 0, moving_option_bytes);
    fuzz_check(mmgr_movable_init(MOVING,
                                 &(CarcerMovableInitCfg){.storage = mmgr_pars_storage_moving_option,
                                                         .storage_bytes = moving_option_bytes,
                                                         .cells = FUZZ_MOVING_CELLS,
                                                         .width = 1u,
                                                         .rows = 0u},
                                 EMBED_FALSE) != 0,
               "the movable option is assigned over its storage");
    s_option_assigned = 1;
}

/** @brief A cell's header word, as the module positions it: a word rounded up to the alignment, ahead of the payload.
 */
#define FUZZ_CELL_HEADER ((EMBED_SIZEOF(embed_atomic_word) + (MMGR_CARCER_ALIGN - 1u)) & ~(MMGR_CARCER_ALIGN - 1u))

/** @brief A cell's header and owner word, as the module positions them: two words each rounded up to the alignment. */
#define FUZZ_CELL_WORDS (2u * FUZZ_CELL_HEADER)

/**
 * @brief The bytes a movable cell carries, read off the longest span a read from its start takes. That is its
 *        request rounded to the alignment. Up to a header and an owner word more comes where the take retained a free
 * run whole.
 */
static embed_word movable_capacity(const FuzzMovable *cell)
{
    static embed_u8 probe[FUZZ_MOVING_MAX + 2u * FUZZ_CELL_WORDS + MMGR_CARCER_ALIGN];
    const embed_word least = mmgr_buf_align_up(cell->bytes);
    embed_word carried = 0u;

    for (embed_word bytes = least; bytes <= least + FUZZ_CELL_WORDS + MMGR_CARCER_ALIGN; bytes += 1u)
    {
        if (mmgr_movable_buf_read(MOVING, &(CarcerMovableCfg){.cell = cell->entry, .dst = probe, .bytes = bytes}))
        {
            carried = bytes;
        }
    }
    fuzz_check((carried >= least) && (carried <= least + FUZZ_CELL_WORDS),
               "a movable cell carries its rounded request and at max a header more");
    return carried;
}

static void movable_step(FuzzInput *input, embed_u8 op, unsigned int owner)
{
    switch (op % 7u)
    {
    case 0:
        if (s_movable_count < FUZZ_MOVING_CELLS)
        {
            const embed_word bytes = 1u + fuzz_below(input, FUZZ_MOVING_MAX);
            const CarcerMovableEntry *const entry = mmgr_movable_buf_alloc(MOVING, bytes, s_owner[owner]);
            if (entry != EMBED_NULL)
            {
                FuzzMovable *const cell = &s_movable[s_movable_count];
                cell->entry = entry;
                cell->bytes = bytes;
                cell->owner = owner;
                for (embed_word at = 0u; at < bytes; at += 1u)
                {
                    cell->copy[at] = (embed_u8)(0x5Au ^ (at * 7u) ^ s_movable_count);
                }
                fuzz_check(mmgr_movable_buf_write(
                               MOVING, &(CarcerMovableCfg){.cell = entry, .src = cell->copy, .bytes = bytes}),
                           "a movable cell takes its whole span");
                s_movable_count += 1u;
            }
        }
        break;
    case 1:
        if (s_movable_count != 0u)
        {
            const unsigned int which = (unsigned int)fuzz_below(input, s_movable_count);
            FuzzMovable *const cell = &s_movable[which];
            fuzz_check(mmgr_movable_buf_release(MOVING, cell->entry, s_owner[cell->owner]) != 0,
                       "a movable cell goes back");
            s_movable[which] = s_movable[s_movable_count - 1u];
            s_movable_count -= 1u;
        }
        break;
    case 2:
    case 3:
        if (s_movable_count != 0u)
        {
            FuzzMovable *const cell = &s_movable[fuzz_below(input, s_movable_count)];
            const embed_word offset = fuzz_below(input, cell->bytes + 16u);
            const embed_word bytes = fuzz_below(input, cell->bytes + 16u);
            embed_u8 span[FUZZ_MOVING_MAX + 32u];
            const int inside = (offset <= cell->bytes) && (bytes <= cell->bytes - offset);
            const int past = offset + bytes > movable_capacity(cell);
            if ((op % 7u) == 2u)
            {
                memset(span, 0xC3, EMBED_SIZEOF(span));
                const embed_bool copied = mmgr_movable_buf_read(
                    MOVING, &(CarcerMovableCfg){.cell = cell->entry, .offset = offset, .dst = span, .bytes = bytes});
                if (inside)
                {
                    fuzz_check(copied && (memcmp(span, cell->copy + offset, bytes) == 0),
                               "a read copies the cell's bytes");
                }
                if (past)
                {
                    fuzz_check(!copied, "a read past the cell's end is refused");
                }
            }
            else
            {
                for (embed_word at = 0u; at < bytes && at < EMBED_SIZEOF(span); at += 1u)
                {
                    span[at] = fuzz_byte(input);
                }
                const embed_bool copied = mmgr_movable_buf_write(
                    MOVING, &(CarcerMovableCfg){.cell = cell->entry, .offset = offset, .src = span, .bytes = bytes});
                if (inside)
                {
                    fuzz_check(copied != 0, "a write inside the cell is taken");
                }
                // A write the cell takes may reach into the word of its rounded request. The bytes of it that
                // lie within the request are the copy's
                if (copied && (offset < cell->bytes))
                {
                    const embed_word within = (bytes < cell->bytes - offset) ? bytes : (cell->bytes - offset);
                    memcpy(cell->copy + offset, span, within);
                }
                if (past)
                {
                    fuzz_check(!copied, "a write past the cell's end is refused");
                }
            }
        }
        break;
    case 4:
        if (s_movable_count != 0u)
        {
            FuzzMovable *const one = &s_movable[fuzz_below(input, s_movable_count)];
            FuzzMovable *const two = &s_movable[fuzz_below(input, s_movable_count)];
            const embed_word shortest = (one->bytes < two->bytes) ? one->bytes : two->bytes;
            const embed_word bytes = fuzz_below(input, shortest + 1u);
            const embed_iword order = mmgr_movable_buf_compare(
                MOVING, &(CarcerMovableCfg){.cell = one->entry, .other_cell = two->entry, .bytes = bytes});
            const int expected = memcmp(one->copy, two->copy, bytes);
            fuzz_check(((order < 0) == (expected < 0)) && ((order > 0) == (expected > 0)),
                       "compare orders two cells as their bytes do");
            const embed_word offset = fuzz_below(input, one->bytes);
            const embed_word measured =
                mmgr_movable_buf_measure(MOVING, &(CarcerMovableCfg){.cell = one->entry, .offset = offset});
            const embed_u8 *const zero = memchr(one->copy + offset, 0, one->bytes - offset);
            if (zero != EMBED_NULL)
            {
                fuzz_check(measured == (embed_word)(zero - (one->copy + offset)), "measure counts to the next zero");
            }
            else
            {
                fuzz_check(measured >= one->bytes - offset, "measure with no zero counts to the cell's end");
            }
        }
        break;
    case 5:
        for (unsigned int step = 0u; (step < 2u * FUZZ_MOVING_CELLS) && mmgr_movable_buf_move(MOVING); step += 1u)
        {
        }
        break;
    default:
        fuzz_check(mmgr_movable_queue_depth(MOVING) == 0u, "no context is queued while none runs");
        break;
    }
    for (unsigned int each = 0u; each < s_movable_count; each += 1u)
    {
        embed_u8 span[FUZZ_MOVING_MAX];
        fuzz_check(mmgr_movable_buf_read(MOVING, &(CarcerMovableCfg){.cell = s_movable[each].entry,
                                                                     .dst = span,
                                                                     .bytes = s_movable[each].bytes}) != 0,
                   "a located movable cell reads whole");
        fuzz_check(memcmp(span, s_movable[each].copy, s_movable[each].bytes) == 0,
                   "a movable cell retains its bytes through every move");
    }
}

int LLVMFuzzerTestOneInput(const embed_u8 *data, embed_address size)
{
    FuzzInput input = fuzz_input(data, size);
    s_owner[0] = s_f0;
    s_owner[1] = s_f1;
    s_owner[2] = s_f2;
    s_owner[3] = s_f3;
    s_count = 0u;
    s_movable_count = 0u;
    movable_assigned();
    while (fuzz_left(&input))
    {
        const embed_u8 op = fuzz_byte(&input);
        const embed_u8 arg = fuzz_byte(&input);
        const unsigned int owner = op & 3u;
        const embed_u8 mark = (embed_u8)(0x11u * (owner + 1u) + arg + 1u);
        switch ((op >> 2) % 8u)
        {
        case 0:
        case 1:
            taken(&input, op, arg, owner, mark);
            break;
        case 2:
            if (s_count != 0u)
            {
                gone(arg % s_count, (op & 0x40u) != 0u);
            }
            break;
        case 3:
            grown(&input, op, arg, owner);
            break;
        case 4:
            if (s_count != 0u)
            {
                misnamed_give(arg % s_count, op);
            }
            break;
        case 5:
            lookups(&input);
            break;
        default:
            movable_step(&input, arg, owner);
            break;
        }
        for (unsigned int each = 0u; each < s_count; each += 1u)
        {
            checked(&s_live[each]);
        }
    }
    while (s_count != 0u)
    {
        gone(s_count - 1u, 0);
    }
    while (s_movable_count != 0u)
    {
        FuzzMovable *const cell = &s_movable[s_movable_count - 1u];
        fuzz_check(mmgr_movable_buf_release(MOVING, cell->entry, s_owner[cell->owner]) != 0,
                   "a movable cell goes back");
        s_movable_count -= 1u;
    }
    fuzz_check(mmgr_series_cellularum_persistent_end(BLOCK) == 0u, "every give leaves the persistent end at 0");
    fuzz_check(mmgr_series_cellularum_temporary_top(BLOCK) == FUZZ_BYTES,
               "every give leaves the temporary top at the size");
    fuzz_check(mmgr_buf_available(BLOCK) == FUZZ_BYTES, "an emptied cellblock has every byte between its tiers");
    fuzz_check(mmgr_series_cellularum_idle(BLOCK) != 0, "an emptied cellblock reads idle");
    for (unsigned int each = 0u; each < 4u; each += 1u)
    {
        fuzz_check(mmgr_owner_in_use(s_owner[each]) == 0u, "every owner's count returns to 0");
    }
    mmgr_series_cellularum_emptied(BLOCK);
    return 0;
}
