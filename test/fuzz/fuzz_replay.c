/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file fuzz_replay.c
 * @brief The main a fuzz harness links with where there is no libFuzzer: on gcc, on MSVC, on any toolchain.
 *        It passes the harness every file named after the count and the seed. Then it passes the count of inputs
 *        drawn from the seed, the same inputs on every toolchain. A harness's oracle judges each toolchain's
 *        build of the module on the same bytes. A disagreement stops in the harness, which names it.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#include "embed_types.h"
#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const embed_u8 *data, embed_address size);

#define REPLAY_BYTES_MAX 4096u

static embed_u8 s_input[REPLAY_BYTES_MAX];

/** @brief The next word of a xorshift64 stream, the same on every toolchain. */
static embed_u64 replay_next(embed_u64 *state)
{
    embed_u64 word = *state;
    word ^= word << 13;
    word ^= word >> 7;
    word ^= word << 17;
    *state = word;
    return word;
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        fprintf(stderr, "usage: %s <runs> <seed> [input files...]\n", argv[0]);
        return 2;
    }
    const unsigned long runs = strtoul(argv[1], EMBED_NULL, 10);
    embed_u64 state = (embed_u64)strtoull(argv[2], EMBED_NULL, 10) | 1u;
    unsigned long files = 0u;

    for (int at = 3; at < argc; at += 1)
    {
        FILE *const file = fopen(argv[at], "rb");
        if (file == EMBED_NULL)
        {
            fprintf(stderr, "replay: %s cannot be read\n", argv[at]);
            return 2;
        }
        const embed_word size = fread(s_input, 1u, EMBED_SIZEOF(s_input), file);
        fclose(file);
        LLVMFuzzerTestOneInput(s_input, size);
        files += 1u;
    }
    for (unsigned long run = 0u; run < runs; run += 1u)
    {
        const embed_word size = (embed_word)(replay_next(&state) % 1025u);
        for (embed_word at = 0u; at < size; at += 8u)
        {
            const embed_u64 word = replay_next(&state);
            for (embed_word byte = 0u; (byte < 8u) && (at + byte < size); byte += 1u)
            {
                s_input[at + byte] = (embed_u8)(word >> (8u * byte));
            }
        }
        LLVMFuzzerTestOneInput(s_input, size);
    }
    printf("replay: %lu files and %lu drawn inputs passed\n", files, runs);
    return 0;
}
