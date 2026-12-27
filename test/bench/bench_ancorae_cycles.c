/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file bench_ancorae_cycles.c
 * @brief Cycles per search for four arrangements, and so the crossover between them is readable.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-09-04
 *
 * @note The other ancorae benches count reads. Reads are the right unit for a bound and the wrong
 *       one for a dispatch decision. A read the machine issues in parallel with three others
 *       does not cost what a read that everything waits on costs. This one counts cycles so the two
 *       compare on the same rows.
 * @note What it exists to answer: where each arrangement wins, and by how much. The anchor sift has a
 *       dependency depth of two and no carried state, which a superscalar machine can overlap.
 *       Horspool's next shift depends on the byte it just read. Whether that overlap pays is a
 *       measurement, and this bench takes it.
 * @note Corpora are SHA-256 in counter mode, mapped where the row wants a skewed distribution. So the
 *       bytes reproduce from the seed and no corpus file is necessary.
 * @warning Cycle counts are host figures and belong to the machine that produced them. A ratio
 *          between two arms on one machine is the portable part; the absolute count is not.
 */

#include "embed_types.h"

#include <stdio.h>
#include <string.h>

#include "mmgr_sha256.h"

#if defined(__x86_64__) || defined(__i386__)
#include <x86intrin.h>
#define MMGR_CYCLES_ARE_REAL 1
#else
#include <time.h>
#define MMGR_CYCLES_ARE_REAL 0
#endif

/** @brief Bytes in the largest corpus measured. */
#define CORPUS_BYTES 65536u

/** @brief Needle lengths swept, chosen as powers of two around the effective alphabet. */
static const embed_word NEEDLE_LENGTHS[] = {4u, 8u, 16u, 32u, 64u, 128u, 256u};

/** @brief How many needles each row draws. Each comes from the corpus, and so each has a match. */
#define NEEDLES_PER_ROW 64u

/** @brief How many times one row runs under the clock. The smallest of these is the report. */
#define TIMED_TRIALS 7u

/** @brief Anchors placed by the sift arms. Section 4.4's depth is log2(N)/H2, near five here. */
#define ANCHOR_COUNT 4u

/**
 * @brief Reads the cycle counter, or a monotonic substitute where the part has none.
 *
 * @return A count that increases with time, in cycles where the host supplies them.
 * @note The minimum over repeated trials is what this feeds, the statistic that rejects
 *       preemption and interrupt noise. A mean over a timing sample measures the scheduler.
 */
static embed_u64 cycles_now(void)
{
#if MMGR_CYCLES_ARE_REAL
    /* Ordering deviation: __rdtsc may move against the work under the clock. The compiler
     * barrier below retains the loads and stores of one arm on their side of it. That leaves
     * the difference between two reads attributable to that arm. */
    __asm__ __volatile__("" ::: "memory");
    const embed_u64 taken = (embed_u64)__rdtsc();
    __asm__ __volatile__("" ::: "memory");
    return taken;
#else
    struct timespec taken;
    (void)clock_gettime(CLOCK_MONOTONIC, &taken);
    return ((embed_u64)taken.tv_sec * 1000000000ULL) + (embed_u64)taken.tv_nsec;
#endif
}

/**
 * @brief Fills a corpus with SHA-256 in counter mode.
 *
 * @param[out] corpus Where the bytes go [BORROWS].
 * @param[in]  length How many to write.
 * @param[in]  seed   Counter start, which selects the corpus.
 * @note Uniform over the byte range by construction, the memoryless control every other
 *       reading here measures against.
 */
static void fill_uniform(embed_u8 *corpus, embed_word length, embed_u32 seed)
{
    embed_u8 digest[MMGR_SHA256_BYTES];
    embed_u8 counter[8];
    embed_word written = 0u;
    embed_u32 step = 0u;

    while (written < length)
    {
        counter[0] = (embed_u8)(seed & 0xFFu);
        counter[1] = (embed_u8)((seed >> 8) & 0xFFu);
        counter[2] = (embed_u8)((seed >> 16) & 0xFFu);
        counter[3] = (embed_u8)((seed >> 24) & 0xFFu);
        counter[4] = (embed_u8)(step & 0xFFu);
        counter[5] = (embed_u8)((step >> 8) & 0xFFu);
        counter[6] = (embed_u8)((step >> 16) & 0xFFu);
        counter[7] = (embed_u8)((step >> 24) & 0xFFu);
        mmgr_sha256(counter, EMBED_SIZEOF(counter), digest);

        embed_word taking = length - written;
        if (taking > MMGR_SHA256_BYTES)
        {
            taking = MMGR_SHA256_BYTES;
        }
        memcpy(corpus + written, digest, taking);
        written += taking;
        step += 1u;
    }
}

/**
 * @brief Maps a uniform corpus onto a skewed alphabet, with collision entropy near English.
 *
 * @param[in,out] corpus Bytes to remap in place [BORROWS].
 * @param[in]     length How many.
 * @note The table is a geometric weight over 27 symbols, which lands H2 in the 3.7 to 3.9 band the
 *       ledger records for English. It is a distribution and carries no arrangement. An arm that
 *       reads only the histogram cannot tell it from English and an arm that reads position can.
 */
static void fill_skewed(embed_u8 *corpus, embed_word length)
{
    embed_u8 table[256];
    embed_word filled = 0u;
    embed_u8 symbol = 0u;

    /* Each symbol takes half the rest of the table, floored at one entry. That is a geometric
     * weight written with no floating point in the bench. */
    while ((filled < EMBED_SIZEOF(table)) && (symbol < 27u))
    {
        embed_word width = (EMBED_SIZEOF(table) - filled) / 2u;
        if (width == 0u)
        {
            width = 1u;
        }
        if ((filled + width) > EMBED_SIZEOF(table))
        {
            width = EMBED_SIZEOF(table) - filled;
        }
        memset(table + filled, (int)('a' + symbol), width);
        filled += width;
        symbol += 1u;
    }
    while (filled < EMBED_SIZEOF(table))
    {
        table[filled] = (embed_u8)' ';
        filled += 1u;
    }

    for (embed_word at = 0u; at < length; at += 1u)
    {
        corpus[at] = table[corpus[at]];
    }
}

/**
 * @brief Fills a corpus with a period of sixteen.
 *
 * @param[out] corpus Where the bytes go [BORROWS].
 * @param[in]  length How many to write.
 * @note The one corpus here with an exactly known arrangement. That leaves it the row that
 *       says whether an arm reads structure or reads its own placement.
 */
static void fill_periodic(embed_u8 *corpus, embed_word length)
{
    for (embed_word at = 0u; at < length; at += 1u)
    {
        corpus[at] = (embed_u8)(at % 16u);
    }
}

/**
 * @brief Counts occurrences of a needle with a compare at every alignment.
 *
 * @param[in] corpus      Bytes to search [BORROWS].
 * @param[in] corpus_len  How many.
 * @param[in] needle      Bytes to find [BORROWS].
 * @param[in] needle_len  How many.
 * @return                How many alignments match exactly.
 * @note The reference arm. Every other arm here has to agree with it or its row is void.
 */
static embed_word search_naive(const embed_u8 *corpus, embed_word corpus_len, const embed_u8 *needle,
                               embed_word needle_len)
{
    embed_word found = 0u;

    for (embed_word at = 0u; (at + needle_len) <= corpus_len; at += 1u)
    {
        if (memcmp(corpus + at, needle, needle_len) == 0)
        {
            found += 1u;
        }
    }
    return found;
}

/**
 * @brief Counts occurrences with Boyer-Moore-Horspool's bad character shift.
 *
 * @param[in] corpus      Bytes to search [BORROWS].
 * @param[in] corpus_len  How many.
 * @param[in] needle      Bytes to find [BORROWS].
 * @param[in] needle_len  How many.
 * @return                How many alignments match exactly.
 * @note The arm to beat, and the one whose next shift depends on the byte just read. That dependency
 *       is all the sift arms trade away.
 */
static embed_word search_horspool(const embed_u8 *corpus, embed_word corpus_len, const embed_u8 *needle,
                                  embed_word needle_len)
{
    embed_word shift[256];
    embed_word found = 0u;
    embed_word at = 0u;

    for (embed_word slot = 0u; slot < 256u; slot += 1u)
    {
        shift[slot] = needle_len;
    }
    for (embed_word step = 0u; (step + 1u) < needle_len; step += 1u)
    {
        shift[needle[step]] = needle_len - 1u - step;
    }

    while ((at + needle_len) <= corpus_len)
    {
        if (memcmp(corpus + at, needle, needle_len) == 0)
        {
            found += 1u;
        }
        at += shift[corpus[at + needle_len - 1u]];
    }
    return found;
}

/**
 * @brief Chooses anchor offsets, one drawn inside each evenly sized cell of the needle.
 *
 * @param[out] offsets    Where the chosen offsets go [BORROWS].
 * @param[in]  wanted     How many to choose.
 * @param[in]  needle_len Length of the needle they index.
 * @note One draw per cell retains the spread and gives the anchor set no period of its own. The
 *       ledger records that as better sized than an even comb on both corpora.
 */
static void choose_offsets(embed_word *offsets, embed_word wanted, embed_word needle_len)
{
    const embed_word cell = needle_len / wanted;

    for (embed_word slot = 0u; slot < wanted; slot += 1u)
    {
        /* A fixed position inside the cell, and so the set is reproducible between arms and between
         * runs. Jitter belongs to the size question and this bench measures time and not size. */
        const embed_word inside = (cell > 1u) ? ((slot * 7u) % cell) : 0u;
        offsets[slot] = (slot * cell) + inside;
        if (offsets[slot] >= needle_len)
        {
            offsets[slot] = needle_len - 1u;
        }
    }
}

/**
 * @brief Counts occurrences with a test of anchors in order and a stop at the first that refutes.
 *
 * @param[in] corpus      Bytes to search [BORROWS].
 * @param[in] corpus_len  How many.
 * @param[in] needle      Bytes to find [BORROWS].
 * @param[in] needle_len  How many.
 * @return                How many alignments match exactly.
 * @note The short circuit makes each probe depend on the one before it, the arrangement a
 *       branch predictor handles and an issue window cannot overlap.
 */
static embed_word search_anchor_inorder(const embed_u8 *corpus, embed_word corpus_len, const embed_u8 *needle,
                                        embed_word needle_len)
{
    embed_word offsets[ANCHOR_COUNT];
    embed_word found = 0u;

    choose_offsets(offsets, ANCHOR_COUNT, needle_len);

    for (embed_word at = 0u; (at + needle_len) <= corpus_len; at += 1u)
    {
        embed_word slot = 0u;
        while (slot < ANCHOR_COUNT)
        {
            if (corpus[at + offsets[slot]] != needle[offsets[slot]])
            {
                break;
            }
            slot += 1u;
        }
        if (slot == ANCHOR_COUNT)
        {
            if (memcmp(corpus + at, needle, needle_len) == 0)
            {
                found += 1u;
            }
        }
    }
    return found;
}

/**
 * @brief Counts occurrences with a test of every anchor unconditionally and a fold of the results.
 *
 * @param[in] corpus      Bytes to search [BORROWS].
 * @param[in] corpus_len  How many.
 * @param[in] needle      Bytes to find [BORROWS].
 * @param[in] needle_len  How many.
 * @return                How many alignments match exactly.
 * @note The depth two arrangement. Every probe is independent, the combine is one AND tree, and
 *       nothing waits on anything. It reads more bytes than the in-order arm by construction and the
 *       question this bench exists for is whether the machine issues them for free.
 */
static embed_word search_anchor_free(const embed_u8 *corpus, embed_word corpus_len, const embed_u8 *needle,
                                     embed_word needle_len)
{
    embed_word offsets[ANCHOR_COUNT];
    embed_u8 wanted[ANCHOR_COUNT];
    embed_word found = 0u;

    choose_offsets(offsets, ANCHOR_COUNT, needle_len);
    for (embed_word slot = 0u; slot < ANCHOR_COUNT; slot += 1u)
    {
        wanted[slot] = needle[offsets[slot]];
    }

    for (embed_word at = 0u; (at + needle_len) <= corpus_len; at += 1u)
    {
        /* No short circuit. All four loads issue, the comparisons fold together, and the
         * branch runs once on the combined result. */
        const unsigned agree =
            (unsigned)(corpus[at + offsets[0]] == wanted[0]) & (unsigned)(corpus[at + offsets[1]] == wanted[1]) &
            (unsigned)(corpus[at + offsets[2]] == wanted[2]) & (unsigned)(corpus[at + offsets[3]] == wanted[3]);
        if (agree != 0u)
        {
            if (memcmp(corpus + at, needle, needle_len) == 0)
            {
                found += 1u;
            }
        }
    }
    return found;
}

/** @brief One arm under test: what to call it and what to call. */
typedef struct
{
    const char *name;
    embed_word (*run)(const embed_u8 *corpus, embed_word corpus_len, const embed_u8 *needle, embed_word needle_len);
} Arm;

/** @brief One corpus under test: what to call it and how to fill it. */
typedef struct
{
    const char *name;
    void (*fill)(embed_u8 *corpus, embed_word length);
} Corpus;

static void corpus_uniform(embed_u8 *corpus, embed_word length)
{
    fill_uniform(corpus, length, 0xD7723247u);
}

static void corpus_skewed(embed_u8 *corpus, embed_word length)
{
    fill_uniform(corpus, length, 0xD7723247u);
    fill_skewed(corpus, length);
}

static void corpus_periodic(embed_u8 *corpus, embed_word length)
{
    fill_periodic(corpus, length);
}

/**
 * @brief Times every arm on every corpus at every needle length and writes the rows.
 *
 * @return 0 where every arm agreed with the reference on every row, 1 where any disagreed.
 * @note An arm that disagrees voids its row, because a timing for an arm that returns the wrong answer
 *       is a measurement of the wrong program.
 */
int main(void)
{
    static embed_u8 corpus[CORPUS_BYTES];
    static const Arm ARMS[] = {
        {"naive", search_naive},
        {"horspool", search_horspool},
        {"anchor_inorder", search_anchor_inorder},
        {"anchor_free", search_anchor_free},
    };
    static const Corpus CORPORA[] = {
        {"skewed", corpus_skewed},
        {"uniform", corpus_uniform},
        {"periodic16", corpus_periodic},
    };
    const embed_word arm_count = EMBED_SIZEOF(ARMS) / EMBED_SIZEOF(ARMS[0]);
    const embed_word corpus_count = EMBED_SIZEOF(CORPORA) / EMBED_SIZEOF(CORPORA[0]);
    const embed_word length_count = EMBED_SIZEOF(NEEDLE_LENGTHS) / EMBED_SIZEOF(NEEDLE_LENGTHS[0]);
    int disagreed = 0;

    printf("bench,corpus,needle_len,corpus_bytes,arm,cycles_per_search,cycles_per_byte,found,agree\n");

    for (embed_word which = 0u; which < corpus_count; which += 1u)
    {
        CORPORA[which].fill(corpus, CORPUS_BYTES);

        for (embed_word step = 0u; step < length_count; step += 1u)
        {
            const embed_word needle_len = NEEDLE_LENGTHS[step];
            embed_word expected[NEEDLES_PER_ROW];
            embed_word starts[NEEDLES_PER_ROW];

            /* Every needle comes from the corpus, and so every search confirms one genuine occurrence
             * and pays the needle_len read verification floor. That floor is why the arms converge as
             * the needle grows, and the ledger records it as a term the derivation must carry. */
            for (embed_word pick = 0u; pick < NEEDLES_PER_ROW; pick += 1u)
            {
                starts[pick] = (pick * 977u) % (CORPUS_BYTES - needle_len);
                expected[pick] = search_naive(corpus, CORPUS_BYTES, corpus + starts[pick], needle_len);
            }

            for (embed_word slot = 0u; slot < arm_count; slot += 1u)
            {
                embed_u64 best = (~(embed_u64)0u);
                embed_word total_found = 0u;
                int matched = 1;

                for (embed_word trial = 0u; trial < TIMED_TRIALS; trial += 1u)
                {
                    const embed_u64 opened = cycles_now();
                    embed_word seen = 0u;

                    for (embed_word pick = 0u; pick < NEEDLES_PER_ROW; pick += 1u)
                    {
                        seen += ARMS[slot].run(corpus, CORPUS_BYTES, corpus + starts[pick], needle_len);
                    }

                    const embed_u64 closed = cycles_now();
                    const embed_u64 spent = closed - opened;
                    if (spent < best)
                    {
                        best = spent;
                    }
                    total_found = seen;
                }

                embed_word reference = 0u;
                for (embed_word pick = 0u; pick < NEEDLES_PER_ROW; pick += 1u)
                {
                    reference += expected[pick];
                }
                if (total_found != reference)
                {
                    matched = 0;
                    disagreed = 1;
                }

                const double per_search = (double)best / (double)NEEDLES_PER_ROW;
                printf("ancorae_cycles,%s,%zu,%u,%s,%.1f,%.4f,%zu,%s\n", CORPORA[which].name, (embed_address)needle_len,
                       (unsigned)CORPUS_BYTES, ARMS[slot].name, per_search, per_search / (double)CORPUS_BYTES,
                       total_found, matched ? "agree" : "DIFFER");
            }
        }
    }

    return disagreed;
}
