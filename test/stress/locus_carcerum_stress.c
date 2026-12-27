/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file locus_carcerum_stress.c
 * @brief Threads that hammer one cellblock through LocusCarcerum's entries, each on an owner of its own. The
 *        cellblock's storage and its state each lie between pages that fault on any touch. A write that leaves its
 *        cell or its word faults at once and does not land on a neighbor. Every payload holds its holder's mark
 *        and reads back before its give, and the cellblock reads idle once every thread ends.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#if !defined(_WIN32)
#define _GNU_SOURCE
#endif
#include "locus_carcerum/locus_carcerum.h"

#include "embed_atomic.h"
#include "host_threads.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

/** @brief The max threads, the max cells one thread holds at once, and the sizes a take asks. */
#define STRESS_THREADS_MAX MMGR_HOST_THREADS_MAX
#define STRESS_HELD_MAX 32u
#define STRESS_SIZE_LEAST 1u
#define STRESS_SIZE_MAX 512u

#define STRESS_OWNERS(owner_)                                                                                          \
    owner_(s_o0, "o0") owner_(s_o1, "o1") owner_(s_o2, "o2") owner_(s_o3, "o3") owner_(s_o4, "o4") owner_(s_o5, "o5")  \
        owner_(s_o6, "o6") owner_(s_o7, "o7") owner_(s_o8, "o8") owner_(s_o9, "o9") owner_(s_o10, "o10")               \
            owner_(s_o11, "o11") owner_(s_o12, "o12") owner_(s_o13, "o13") owner_(s_o14, "o14") owner_(s_o15, "o15")
MMGR_OWNERS(STRESS_OWNERS)

/** @brief One thread's live cells: the payload, its bytes, and whether it lies in the temporary tier. */
typedef struct
{
    embed_u8 *payload;
    embed_word bytes;
    int temporary;
} StressHeld;

/** @brief One step of the trace: the thread, what it did, the cell's offset and bytes, and the boundaries after. */
typedef struct
{
    embed_u32 seq;
    embed_u8 thread;
    embed_u8 op;
    embed_u16 size;
    embed_u32 off;
    embed_u32 end;
    embed_u32 top;
    embed_u32 over_end;
    embed_u32 over_top;
} StressTrace;

#define STRESS_TRACE_MAX (1u << 20)
#define STRESS_TRACE_DISPLAYED 40000u
#define STRESS_TRACE_NEAR 2048u
#define STRESS_OP_PERSISTENT 1u
#define STRESS_OP_TEMPORARY 2u
#define STRESS_OP_RELEASE 3u
#define STRESS_OP_REFUSED_PERSISTENT 4u
#define STRESS_OP_REFUSED_TEMPORARY 5u
#define STRESS_OP_BEGUN_PERSISTENT 6u
#define STRESS_OP_BEGUN_TEMPORARY 7u
#define STRESS_TRACE_WHOLE 1500u
#define STRESS_OFF_NONE 0xffffffffu

static const CellOwner *s_own[STRESS_THREADS_MAX];
static SeriesCellularum *s_block;
static unsigned int s_rounds;
static embed_u64 s_seed;
static embed_atomic_u32 s_next = EMBED_ATOMIC_INIT(0u);
static StressTrace s_trace[STRESS_TRACE_MAX];
static embed_atomic_u32 s_trace_next = EMBED_ATOMIC_INIT(0u);
static embed_atomic_u32 s_broken = EMBED_ATOMIC_INIT(0u);
/** @brief One entry a word of the storage: the trace step of the take that holds it, plus one, or 0 for a free word. */
#define STRESS_SHADOW_MAX (1u << 19)
static embed_atomic_u32 s_shadow[STRESS_SHADOW_MAX];
static embed_atomic_word s_refused = EMBED_ATOMIC_INIT(0u);
static embed_atomic_word s_taken = EMBED_ATOMIC_INIT(0u);
static embed_atomic_word s_damaged = EMBED_ATOMIC_INIT(0u);
static embed_atomic_word s_misnamed = EMBED_ATOMIC_INIT(0u);

void mmgr_carcer_owner_misnamed(const CellOwner *named, const CellOwner *cell_owner, embed_word bytes)
{
    (void)named;
    (void)cell_owner;
    (void)bytes;
    (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_misnamed, .value = 1u);
}

/** @brief The system's page in bytes. */
static embed_word page_bytes(void)
{
#if defined(_WIN32)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (embed_word)info.dwPageSize;
#else
    const long page = sysconf(_SC_PAGESIZE);
    return (page > 0) ? (embed_word)page : 4096u;
#endif
}

/** @brief `bytes` of writable storage with a page that faults on any touch before it and another after it. */
static embed_u8 *guarded(embed_word bytes)
{
    const embed_word page = page_bytes();
    const embed_word inner = ((bytes + page - 1u) / page) * page;
    const embed_word whole = inner + (2u * page);
#if defined(_WIN32)
    embed_u8 *const base = VirtualAlloc(EMBED_NULL, whole, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD was = 0u;
    if (base == EMBED_NULL)
    {
        return EMBED_NULL;
    }
    (void)VirtualProtect(base, page, PAGE_NOACCESS, &was);
    (void)VirtualProtect(base + page + inner, page, PAGE_NOACCESS, &was);
#else
    embed_u8 *const base = mmap(EMBED_NULL, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED)
    {
        return EMBED_NULL;
    }
    (void)mprotect(base, page, PROT_NONE);
    (void)mprotect(base + page + inner, page, PROT_NONE);
#endif
    // the storage ends against the page that follows, and a write past its last byte faults
    return base + page + (inner - bytes);
}

/** @brief The next reading of a thread's own generator. */
static embed_u64 next(embed_u64 *state)
{
    embed_u64 value = *state;
    value ^= value << 13;
    value ^= value >> 7;
    value ^= value << 17;
    *state = value;
    return value;
}

/** @brief The payload at `held` read back against its holder's mark: 1 where every byte is. */
static int intact(const StressHeld *held, embed_u8 mark)
{
    int whole = 1;
    for (embed_word at = 0u; at < held->bytes; at += 1u)
    {
        whole = whole && (held->payload[at] == mark);
    }
    return whole;
}

/** @brief The offset of a payload's header from the storage's start. */
static embed_u32 off_of(const embed_u8 *payload)
{
    return (embed_u32)(payload - s_block->base) - 8u;
}

/** @brief The header word a payload is behind, read as the library reads it. */
static embed_u64 header_of(const embed_u8 *payload)
{
    return *(const volatile embed_u64 *)(const void *)(payload - 8u);
}

/** @brief One step appended to the trace with the boundaries as they are after it: its sequence number. */
static embed_u32 traced(unsigned int thread, unsigned int op, embed_u32 off, embed_word size)
{
    const embed_u32 seq =
        EMBED_CALL(embed_atomic_u32_table.fetch_add, EmbedAtomicU32FetchAddCfg, .word = &s_trace_next, .value = 1u);
    StressTrace *const step = &s_trace[seq & (STRESS_TRACE_MAX - 1u)];

    step->thread = (embed_u8)thread;
    step->op = (embed_u8)op;
    step->size = (embed_u16)size;
    step->off = off;
    step->end = (embed_u32)mmgr_series_cellularum_persistent_end(s_block);
    step->top = (embed_u32)mmgr_series_cellularum_temporary_top(s_block);
    step->over_end = (embed_u32)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                           .word = &s_block->persistent_overrun);
    step->over_top = (embed_u32)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                           .word = &s_block->temporary_overrun);
    step->seq = seq;
    return seq;
}

/**
 * @brief Whether a header word is a busy cell's of at least `bytes` and within the storage. A temporary cell's header
 *        also carries the bit of its tier.
 */
static int header_fits(embed_u64 word, embed_word bytes, int temporary)
{
    const embed_word rounded = (bytes + 7u) & ~(embed_word)7u;
    const embed_word size = (embed_word)(word >> 2u);
    const embed_u64 state = (temporary != 0) ? 3u : 1u;

    return ((word & 3u) == state) && (size >= rounded) && (size <= s_block->size);
}

/** @brief A broken cell found: the record, the cell and the trace's steps near it printed once, then the program ends.
 */
static void dumped(unsigned int thread, const StressHeld *held, embed_u64 word)
{
    if (EMBED_CALL(embed_atomic_u32_table.fetch_add, EmbedAtomicU32FetchAddCfg, .word = &s_broken, .value = 1u) != 0u)
    {
        for (;;)
        {
        }
    }
    const embed_u32 off = off_of(held->payload);
    const embed_u32 now = EMBED_CALL(embed_atomic_u32_table.load, EmbedAtomicU32LoadCfg, .word = &s_trace_next);
    const embed_u32 from = (now > STRESS_TRACE_DISPLAYED) ? (now - STRESS_TRACE_DISPLAYED) : 0u;
    static const char *const names[8] = {"?", "P", "T", "R", "p!", "t!", "p?", "t?"};

    fprintf(
        stderr,
        "BROKEN thread %u cell off=%#x bytes=%zu tier=%s header=%#llx end=%#zx top=%#zx over_end=%#zx over_top=%#zx\n",
        thread, off, held->bytes, held->temporary ? "temporary" : "persistent", (unsigned long long)word,
        (embed_word)mmgr_series_cellularum_persistent_end(s_block),
        (embed_word)mmgr_series_cellularum_temporary_top(s_block),
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                               .word = &s_block->persistent_overrun),
        (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                               .word = &s_block->temporary_overrun));
    for (embed_u32 seq = from; seq < now; seq += 1u)
    {
        const StressTrace *const step = &s_trace[seq & (STRESS_TRACE_MAX - 1u)];
        const int nearby = (step->off != STRESS_OFF_NONE) && (step->off + STRESS_TRACE_NEAR >= off) &&
                           (step->off <= off + STRESS_TRACE_NEAR);
        const int refused = (step->op == STRESS_OP_REFUSED_PERSISTENT) || (step->op == STRESS_OP_REFUSED_TEMPORARY);
        const int last = (seq + STRESS_TRACE_WHOLE) >= now;

        if ((step->seq == seq) && (nearby || refused || last))
        {
            fprintf(stderr, "%u t%u %s off=%#x size=%u end=%#x top=%#x over_end=%#x over_top=%#x\n", seq, step->thread,
                    names[step->op < 8u ? step->op : 0u], step->off, step->size, step->end, step->top, step->over_end,
                    step->over_top);
        }
    }
    fflush(stderr);
    abort();
}

/** @brief A take that landed on a word another live take holds: both steps and every step between them printed once. */
static void overlapped(unsigned int thread, embed_u32 seq, embed_u32 off, embed_word bytes, embed_u32 other)
{
    if (EMBED_CALL(embed_atomic_u32_table.fetch_add, EmbedAtomicU32FetchAddCfg, .word = &s_broken, .value = 1u) != 0u)
    {
        for (;;)
        {
        }
    }
    const embed_u32 now = EMBED_CALL(embed_atomic_u32_table.load, EmbedAtomicU32LoadCfg, .word = &s_trace_next);
    const embed_u32 oldest = (now > STRESS_TRACE_MAX - 64u) ? (now - (STRESS_TRACE_MAX - 64u)) : 0u;
    const embed_u32 from = (other > oldest) ? other : oldest;
    static const char *const names[8] = {"?", "P", "T", "R", "p!", "t!", "p?", "t?"};

    fprintf(stderr,
            "OVERLAP thread %u step %u cell off=%#x bytes=%zu lands on the cell of step %u; end=%#zx top=%#zx "
            "over_end=%#zx over_top=%#zx\n",
            thread, seq, off, bytes, other, (embed_word)mmgr_series_cellularum_persistent_end(s_block),
            (embed_word)mmgr_series_cellularum_temporary_top(s_block),
            (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                   .word = &s_block->persistent_overrun),
            (embed_word)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg,
                                   .word = &s_block->temporary_overrun));
    for (embed_u32 at = from; at < now; at += 1u)
    {
        const StressTrace *const step = &s_trace[at & (STRESS_TRACE_MAX - 1u)];

        if (step->seq == at)
        {
            fprintf(stderr, "%u t%u %s off=%#x size=%u end=%#x top=%#x over_end=%#x over_top=%#x\n", at, step->thread,
                    names[step->op < 8u ? step->op : 0u], step->off, step->size, step->end, step->top, step->over_end,
                    step->over_top);
        }
    }
    fflush(stderr);
    abort();
}

/** @brief The words of a cell just taken marked with its step: a word marked already is another live cell's. */
static void shadowed(unsigned int thread, embed_u32 seq, embed_u32 off, embed_word bytes)
{
    const embed_word rounded = (bytes + 7u) & ~(embed_word)7u;
    const embed_u32 first = off / 8u;
    const embed_u32 words = (embed_u32)((16u + rounded) / 8u);

    if ((embed_word)first + words > STRESS_SHADOW_MAX)
    {
        return;
    }
    for (embed_u32 at = first; at < first + words; at += 1u)
    {
        const embed_u32 was = EMBED_CALL(embed_atomic_u32_table.exchange, EmbedAtomicU32ExchangeCfg,
                                         .word = &s_shadow[at], .value = seq + 1u);

        if (was != 0u)
        {
            overlapped(thread, seq, off, bytes, was - 1u);
        }
    }
}

/** @brief The words of a cell about to go back cleared. */
static void unshadowed(embed_u32 off, embed_word bytes)
{
    const embed_word rounded = (bytes + 7u) & ~(embed_word)7u;
    const embed_u32 first = off / 8u;
    const embed_u32 words = (embed_u32)((16u + rounded) / 8u);

    if ((embed_word)first + words > STRESS_SHADOW_MAX)
    {
        return;
    }
    for (embed_u32 at = first; at < first + words; at += 1u)
    {
        EMBED_CALL(embed_atomic_u32_table.store, EmbedAtomicU32StoreCfg, .word = &s_shadow[at], .value = 0u);
    }
}

/** @brief Every taken cell's header read: a header that is not a busy cell's of its bytes is a broken cell. */
static void checked_all(unsigned int thread, const StressHeld *held, unsigned int count)
{
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        const embed_u64 word = header_of(held[at].payload);

        if (!header_fits(word, held[at].bytes, held[at].temporary))
        {
            dumped(thread, &held[at], word);
        }
    }
}

static void given(unsigned int thread, StressHeld *held, unsigned int *count, unsigned int at, const CellOwner *owner,
                  embed_u8 mark)
{
    const embed_u64 word = header_of(held[at].payload);

    if (!header_fits(word, held[at].bytes, held[at].temporary))
    {
        dumped(thread, &held[at], word);
    }
    if (!intact(&held[at], mark))
    {
        (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_damaged,
                         .value = 1u);
    }
    const embed_u32 off = off_of(held[at].payload);
    unshadowed(off, held[at].bytes);
    mmgr_buf_release(s_block, held[at].payload, owner);
    (void)traced(thread, STRESS_OP_RELEASE, off, held[at].bytes);
    held[at] = held[*count - 1u];
    *count -= 1u;
}

static void each(void)
{
    const unsigned int index =
        EMBED_CALL(embed_atomic_u32_table.fetch_add, EmbedAtomicU32FetchAddCfg, .word = &s_next, .value = 1u);
    const CellOwner *const owner = s_own[index];
    const embed_u8 mark = (embed_u8)(index + 1u);
    embed_u64 state = s_seed ^ (0x9E3779B97F4A7C15ull * (embed_u64)(index + 1u));
    StressHeld held[STRESS_HELD_MAX];
    unsigned int count = 0u;

    for (unsigned int round = 0u; round < s_rounds; round += 1u)
    {
        const embed_u64 roll = next(&state);
        const unsigned int choice = (unsigned int)(roll % 100u);
        const embed_word bytes =
            STRESS_SIZE_LEAST + (embed_word)((roll >> 8) % (STRESS_SIZE_MAX - STRESS_SIZE_LEAST + 1u));
        if ((choice < 55u) && (count < STRESS_HELD_MAX))
        {
            (void)traced(index, STRESS_OP_BEGUN_PERSISTENT, STRESS_OFF_NONE, bytes);
            embed_u8 *const payload = mmgr_persistent_buf_alloc(s_block, bytes, owner);
            if (payload == EMBED_NULL)
            {
                (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_refused,
                                 .value = 1u);
                (void)traced(index, STRESS_OP_REFUSED_PERSISTENT, STRESS_OFF_NONE, bytes);
                continue;
            }
            shadowed(index, traced(index, STRESS_OP_PERSISTENT, off_of(payload), bytes), off_of(payload), bytes);
            memset(payload, mark, bytes);
            held[count] = (StressHeld){payload, bytes, 0};
            count += 1u;
            (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_taken,
                             .value = 1u);
            checked_all(index, held, count);
        }
        else if ((choice < 70u) && (count < STRESS_HELD_MAX))
        {
            (void)traced(index, STRESS_OP_BEGUN_TEMPORARY, STRESS_OFF_NONE, bytes);
            embed_u8 *const payload = mmgr_temporary_buf_alloc(s_block, bytes, owner);
            if (payload == EMBED_NULL)
            {
                (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_refused,
                                 .value = 1u);
                (void)traced(index, STRESS_OP_REFUSED_TEMPORARY, STRESS_OFF_NONE, bytes);
                continue;
            }
            shadowed(index, traced(index, STRESS_OP_TEMPORARY, off_of(payload), bytes), off_of(payload), bytes);
            memset(payload, mark, bytes);
            held[count] = (StressHeld){payload, bytes, 1};
            count += 1u;
            (void)EMBED_CALL(embed_atomic_word_table.fetch_add, EmbedAtomicWordFetchAddCfg, .word = &s_taken,
                             .value = 1u);
            checked_all(index, held, count);
        }
        else if ((choice < 96u) && (count != 0u))
        {
            given(index, held, &count, (unsigned int)((roll >> 32) % count), owner, mark);
        }
        else
        {
            (void)mmgr_buf_available(s_block);
        }
    }
    while (count != 0u)
    {
        given(index, held, &count, count - 1u, owner, mark);
    }
}

int main(int argc, char **argv)
{
    const unsigned int threads = (argc > 1) ? (unsigned int)strtoul(argv[1], EMBED_NULL, 10) : 16u;
    const embed_word bytes = (argc > 3) ? (embed_word)strtoull(argv[3], EMBED_NULL, 10) : (embed_word)(64u * 1024u);
    const unsigned int runs = (argc > 4) ? (unsigned int)strtoul(argv[4], EMBED_NULL, 10) : 3u;
    s_rounds = (argc > 2) ? (unsigned int)strtoul(argv[2], EMBED_NULL, 10) : 20000u;
    s_seed = (argc > 5) ? strtoull(argv[5], EMBED_NULL, 10) : 0x0123456789ABCDEFull;
    if ((threads == 0u) || (threads > STRESS_THREADS_MAX) || (bytes < 1024u))
    {
        fprintf(stderr, "locus_carcerum_stress [threads<=%u] [rounds] [bytes>=1024] [runs] [seed]\n",
                STRESS_THREADS_MAX);
        return 2;
    }
    const CellOwner *const owners[STRESS_THREADS_MAX] = {s_o0, s_o1, s_o2,  s_o3,  s_o4,  s_o5,  s_o6,  s_o7,
                                                         s_o8, s_o9, s_o10, s_o11, s_o12, s_o13, s_o14, s_o15};
    memcpy(s_own, owners, EMBED_SIZEOF(owners));
    embed_u8 *const storage = guarded(bytes);
    embed_u8 *const state_page = guarded(EMBED_SIZEOF(SeriesCellularum) + 64u);
    if ((storage == EMBED_NULL) || (state_page == EMBED_NULL))
    {
        fprintf(stderr, "no guarded storage\n");
        return 2;
    }
    // the state positioned at the highest 64-aligned place of its page, and its last word is against the fault page
    s_block = (SeriesCellularum *)(void *)(state_page +
                                           ((EMBED_SIZEOF(SeriesCellularum) + 64u - EMBED_SIZEOF(SeriesCellularum)) &
                                            ~(embed_word)63u));
    const SeriesCellularum made = MMGR_CARCER_STATE(storage, bytes);
    memcpy(s_block, &made, EMBED_SIZEOF(made));
    int failed = 0;
    for (unsigned int run = 0u; run < runs; run += 1u)
    {
        EMBED_CALL(embed_atomic_u32_table.store, EmbedAtomicU32StoreCfg, .word = &s_next, .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_refused, .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_taken, .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_damaged, .value = 0u);
        EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_misnamed, .value = 0u);
        if (!mmgr_host_threads_run(each, threads))
        {
            fprintf(stderr, "run %u: the threads did not all start\n", run);
            return 2;
        }
        embed_word located = 0u;
        for (unsigned int at = 0u; at < threads; at += 1u)
        {
            located += mmgr_owner_in_use(s_own[at]);
        }
        // the gap, read first, runs every trim a give left owed on the open word, and the boundaries after it owe none
        const embed_word available = mmgr_buf_available(s_block);
        const embed_word end = mmgr_series_cellularum_persistent_end(s_block);
        const embed_word top = mmgr_series_cellularum_temporary_top(s_block);
        const int clean =
            (located == 0u) && (end == 0u) && (top == bytes) && (available == bytes) &&
            (EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_damaged) == 0u) &&
            (EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_misnamed) == 0u);
        printf(
            "run %u: taken=%llu refused=%llu damaged=%llu misnamed=%llu located=%llu end=%llu top=%llu "
            "available=%llu %s\n",
            run, (unsigned long long)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_taken),
            (unsigned long long)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_refused),
            (unsigned long long)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_damaged),
            (unsigned long long)EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_misnamed),
            (unsigned long long)located, (unsigned long long)end, (unsigned long long)top,
            (unsigned long long)available, clean ? "clean" : "BROKEN");
        fflush(stdout);
        failed = failed || !clean;
        mmgr_series_cellularum_emptied(s_block);
        memset(s_shadow, 0, EMBED_SIZEOF(s_shadow));
        s_seed += 0x9E3779B97F4A7C15ull;
    }
    return failed ? 1 : 0;
}
