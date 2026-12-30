/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file proxim_join.h
 * @brief A run of words read from any address, with one aligned load a word.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-29
 *
 * @note A target with no unaligned load builds each unaligned word out of byte loads. A run of words needs no such
 *       load. Each word is the end of one aligned word and the start of the next, and the run holds the first part.
 * @note Internal to the library. The sources that walk words at any address include it.
 */
#ifndef MMGR_PROXIM_JOIN_H
#define MMGR_PROXIM_JOIN_H

/** @addtogroup mod_proxim
 *  @{ */

#include "mmgr.h"

EMBED_BEGIN_DECLS

/**
 * @brief 1 where a run at any address joins aligned words, and 0 where it loads each word as it lies.
 *
 * @note A target with a vector register, or with EMBED_FAST_UNALIGNED_LOAD, loads a word from any address in one
 *       instruction, and takes 0. Any other target takes 1.
 * @note A build that sets 1 runs the joined walks on any target. The build-words tree of test/harness.py does so.
 */
#ifndef MMGR_WORD_JOIN
#if EMBED_FAST_UNALIGNED_LOAD || (EMBED_VECTOR_REGISTER_BITS != 0)
#define MMGR_WORD_JOIN 0
#else
#define MMGR_WORD_JOIN 1
#endif
#endif

/** @brief The bytes of one word, at embed_word width. */
#define MMGR_JOIN_BYTES ((embed_word)EMBED_SIZEOF(embed_word))

/**
 * @brief The word access type that keeps the alignment of embed_word and permits access through an alias.
 *
 * @warning An access through this needs an address aligned for an embed_word.
 */
typedef embed_word mmgr_join_word_t EMBED_ALIAS;

/**
 * @brief A run of words that starts at any address.
 */
typedef struct
{
    const embed_u8 *next; /**< The next address the run loads from [BORROWS]. */
    embed_word held;      /**< The bytes loaded and not yet given, the lowest address in the first lane. */
    embed_word share;     /**< Bytes that each word takes from the aligned word at next, 1 to MMGR_JOIN_BYTES. */
} ProximJoin;

/**
 * @brief Moves the bytes of a word toward the lowest address, and fills the rest with zero.
 *
 * @param[in] word  The word.
 * @param[in] lanes Lanes to move, 0 to MMGR_JOIN_BYTES - 1.
 * @return          The word with the byte of lane `lanes` in lane 0.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word proxim_lanes_down(embed_word word, embed_word lanes)
{
#if EMBED_BIG_ENDIAN
    // Explicit cast brings the shifted word back to embed_word, which an int holds at 16 bits
    return (embed_word)(word << (8u * lanes));
#else
    // Explicit cast brings the shifted word back to embed_word, which an int holds at 16 bits
    return (embed_word)(word >> (8u * lanes));
#endif
}

/**
 * @brief Moves the bytes of a word toward the highest address, and fills the rest with zero.
 *
 * @param[in] word  The word.
 * @param[in] lanes Lanes to move, 0 to MMGR_JOIN_BYTES - 1.
 * @return          The word with the byte of lane 0 in lane `lanes`.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word proxim_lanes_up(embed_word word, embed_word lanes)
{
#if EMBED_BIG_ENDIAN
    // Explicit cast brings the shifted word back to embed_word, which an int holds at 16 bits
    return (embed_word)(word >> (8u * lanes));
#else
    // Explicit cast brings the shifted word back to embed_word, which an int holds at 16 bits
    return (embed_word)(word << (8u * lanes));
#endif
}

/**
 * @brief Gathers a few bytes into the first lanes of a word.
 *
 * @param[in] at    The bytes [BORROWS].
 * @param[in] count Bytes to read, 0 to MMGR_JOIN_BYTES.
 * @return          The bytes from lane 0 up, and zero in the lanes past them.
 * @note Reads count bytes and no more, for the ends of a run where a whole word would pass the region.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word proxim_join_bytes(const embed_u8 *at, embed_word count)
{
    embed_word gathered = 0u;

    for (embed_word place = 0u; place < count; ++place)
    {
        // Explicit cast widens the byte to the word whose lane it takes
        const embed_word byte = (embed_word)at[place];

#if EMBED_BIG_ENDIAN
        // Explicit cast brings the shifted byte back to embed_word, which an int holds at 16 bits
        gathered |= (embed_word)(byte << (8u * ((MMGR_JOIN_BYTES - 1u) - place)));
#else
        // Explicit cast brings the shifted byte back to embed_word, which an int holds at 16 bits
        gathered |= (embed_word)(byte << (8u * place));
#endif
    }
    return gathered;
}

/**
 * @brief Starts a run of words at any address.
 *
 * @param[in] at   The first byte of the run [BORROWS].
 * @param[in] left The bytes of the run, whole words. At 0 this reads nothing.
 * @return         The run, for proxim_join_word.
 * @warning at must be readable for left bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE ProximJoin proxim_join_begin(const void *at, embed_word left)
{
    // Explicit cast steps the address in bytes
    ProximJoin run = {.next = (const embed_u8 *)at, .held = 0u, .share = MMGR_JOIN_BYTES};

#if MMGR_WORD_JOIN
    // Explicit casts read the address as an integer for its distance up to a boundary, which embed_word holds
    const embed_word ahead = (embed_word)((0u - (embed_address)run.next) & (embed_address)(MMGR_JOIN_BYTES - 1u));

    run.held = proxim_join_bytes(run.next, (left != 0u) ? ahead : 0u);
    run.share = (embed_word)(MMGR_JOIN_BYTES - ahead);
    run.next += ahead;
#else
    (void)left;
#endif
    return run;
}

/**
 * @brief Gives the next word of a run and advances it.
 *
 * @param[in,out] run  The run [BORROWS].
 * @param[in]     left The bytes of the run that no call has given yet, whole words and one at least.
 * @return             The word, as a load from its own address gives it.
 * @note Every load stays in the aligned words that hold the bytes of the run. The last word takes its end by bytes
 *       where the aligned word would pass the run.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word proxim_join_word(ProximJoin *run, embed_word left)
{
#if MMGR_WORD_JOIN
    const embed_word ahead = (embed_word)(MMGR_JOIN_BYTES - run->share);
    // Explicit cast reads the aligned word at next, which begin put on a boundary
    const embed_word loaded = (left >= (embed_word)(ahead + MMGR_JOIN_BYTES))
                                  ? *(const mmgr_join_word_t *)run->next
                                  : proxim_join_bytes(run->next, run->share);
    const embed_word word = run->held | proxim_lanes_up(loaded, ahead);

    // Two shifts and not one. A share of a whole word would shift by the width of the word, which C leaves undefined
    run->held = proxim_lanes_down(proxim_lanes_down(loaded, (embed_word)(run->share - 1u)), 1u);
#else
    // Explicit cast reads the word through the type that takes any address
    const embed_word word = *(const embed_raw_word *)run->next;

    (void)left;
#endif
    run->next += MMGR_JOIN_BYTES;
    return word;
}

/**
 * @brief Two runs that a compare walks together, and the word that each gave last.
 */
typedef struct
{
    ProximJoin src_run;    /**< The run of the first region. */
    ProximJoin other_run;  /**< The run of the second region. */
    embed_word src_word;   /**< The last word of the first region. */
    embed_word other_word; /**< The last word of the second region. */
} ProximPair;

/**
 * @brief Starts the runs of two regions at one length.
 *
 * @param[in] src   The first byte of the first region [BORROWS].
 * @param[in] other The first byte of the second region [BORROWS].
 * @param[in] left  The bytes of each run, whole words. At 0 this reads nothing.
 * @return          The pair, for proxim_pair_next.
 * @warning src and other must each be readable for left bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE ProximPair proxim_pair_begin(const void *src, const void *other, embed_word left)
{
    const ProximPair pair = {.src_run = proxim_join_begin(src, left),
                             .other_run = proxim_join_begin(other, left),
                             .src_word = 0u,
                             .other_word = 0u};

    return pair;
}

/**
 * @brief Loads the next word of each region into the pair.
 *
 * @param[in,out] pair The pair [BORROWS].
 * @param[in]     left The bytes of each run that no call has given yet, whole words and one at least.
 */
EMBED_HOST_DEVICE EMBED_INLINE void proxim_pair_next(ProximPair *pair, embed_word left)
{
    pair->src_word = proxim_join_word(&pair->src_run, left);
    pair->other_word = proxim_join_word(&pair->other_run, left);
}

EMBED_END_DECLS

/** @} */

#endif
