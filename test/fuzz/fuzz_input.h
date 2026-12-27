/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file fuzz_input.h
 * @brief The reader every fuzz harness takes its input through. Bytes, words and lengths drawn off the front of
 *        libFuzzer's input, and zeros once it runs out. Also the stop a harness calls when its oracle disagrees.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#ifndef MMGR_FUZZ_INPUT_H
#define MMGR_FUZZ_INPUT_H

#include "embed_types.h"
#include <stdio.h>
#include <stdlib.h>

/** @brief The input a harness reads: its bytes, how many there are and how many came out. */
typedef struct
{
    const embed_u8 *data;
    embed_word size;
    embed_word at;
} FuzzInput;

/** @brief The reader over libFuzzer's input. */
static inline FuzzInput fuzz_input(const embed_u8 *data, embed_word size)
{
    return (FuzzInput){data, size, 0u};
}

/** @brief Whether bytes remain to read. */
static inline int fuzz_left(const FuzzInput *input)
{
    return input->at < input->size;
}

/** @brief The next byte, or 0 once the input runs out. */
static inline embed_u8 fuzz_byte(FuzzInput *input)
{
    if (input->at >= input->size)
    {
        return 0u;
    }
    const embed_u8 byte = input->data[input->at];
    input->at += 1u;
    return byte;
}

/** @brief The next eight bytes as a little-endian word, zeros past the end. */
static inline embed_u64 fuzz_word(FuzzInput *input)
{
    embed_u64 gathered = 0u;
    for (unsigned int shift = 0u; shift < 64u; shift += 8u)
    {
        gathered |= (embed_u64)fuzz_byte(input) << shift;
    }
    return gathered;
}

/** @brief A count below @p max, drawn from two bytes. */
static inline embed_word fuzz_below(FuzzInput *input, embed_word max)
{
    const embed_word drawn = (embed_word)fuzz_byte(input) | ((embed_word)fuzz_byte(input) << 8);
    return (max == 0u) ? 0u : (drawn % max);
}

/** @brief A word skewed toward the edges: zero, all ones, a single bit, a byte, or any word. */
static inline embed_u64 fuzz_edge_word(FuzzInput *input)
{
    const embed_u8 type = fuzz_byte(input);
    switch (type & 7u)
    {
    case 0:
        return 0u;
    case 1:
        return ~(embed_u64)0;
    case 2:
        return (embed_u64)1 << (type >> 2);
    case 3:
        return ~((embed_u64)1 << (type >> 2));
    case 4:
        return (embed_u64)fuzz_byte(input);
    default:
        return fuzz_word(input);
    }
}

/** @brief The stop a harness calls where its module and its oracle disagree, with what disagreed. */
static inline void fuzz_failed(const char *what)
{
    fprintf(stderr, "fuzz: %s\n", what);
    abort();
}

/** @brief The check a harness makes of each answer: a false @p agrees stops the run with @p what. */
static inline void fuzz_check(int agrees, const char *what)
{
    if (!agrees)
    {
        fuzz_failed(what);
    }
}

#endif
