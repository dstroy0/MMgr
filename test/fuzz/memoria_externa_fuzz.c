/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file memoria_externa_fuzz.c
 * @brief A libFuzzer harness over external memory placement. Every request size, DMA requirement, pair of free
 *        figures, threshold and reserve runs against the placement the header states. The ping-pong pair runs
 *        through any sequence of swaps against one bit. Built with external memory on and the module compiled in.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#include "memoria_externa/memoria_externa.h"

#include "fuzz_input.h"

static embed_word drawn_size(FuzzInput *input)
{
    const embed_u8 type = fuzz_byte(input);
    switch (type & 3u)
    {
    case 0:
        return (embed_word)(type >> 2);
    case 1:
        return MMGR_WORD_MAX - (embed_word)(type >> 2);
    default:
        return (embed_word)fuzz_word(input);
    }
}

static mmgr_place stated(embed_word size, int dma, embed_word free_dram, embed_word free_psram, embed_word threshold,
                         embed_word reserve)
{
    const int dram_fits = (size <= free_dram) && ((free_dram - size) >= reserve);
    const int psram_fits = size <= free_psram;
    if (size == 0u)
    {
        return PLACE_FAIL;
    }
    if (dma)
    {
        return dram_fits ? PLACE_DRAM : PLACE_FAIL;
    }
    if (size >= threshold)
    {
        return psram_fits ? PLACE_PSRAM : (dram_fits ? PLACE_DRAM : PLACE_FAIL);
    }
    return dram_fits ? PLACE_DRAM : (psram_fits ? PLACE_PSRAM : PLACE_FAIL);
}

int LLVMFuzzerTestOneInput(const embed_u8 *data, embed_address size)
{
    FuzzInput input = fuzz_input(data, size);
    PingPong pair;
    embed_u8 fill = 0u;

    EMBED_CALL(exter.pingpong_init, ExternaCfg, .pingpong = &pair);
    while (fuzz_left(&input))
    {
        const embed_u8 op = fuzz_byte(&input);
        if ((op & 1u) == 0u)
        {
            const embed_word request = drawn_size(&input);
            const int dma = (op & 2u) != 0u;
            const embed_word free_dram = drawn_size(&input);
            const embed_word free_psram = drawn_size(&input);
            const embed_word threshold = drawn_size(&input);
            const embed_word reserve = drawn_size(&input);
            const mmgr_place placed = EMBED_CALL(
                exter.place, ExternaCfg, .size = request, .dma_required = (embed_bool)dma, .free_dram = free_dram,
                .free_psram = free_psram, .psram_threshold = threshold, .dram_reserve = reserve);
            fuzz_check(placed == stated(request, dma, free_dram, free_psram, threshold, reserve),
                       "a request is placed where the header states");
        }
        else if ((op & 2u) == 0u)
        {
            fill = (embed_u8)(fill ^ 1u);
            fuzz_check(EMBED_CALL(exter.pingpong_swap, ExternaCfg, .pingpong = &pair) == fill,
                       "a swap answers the index now filled");
        }
        else
        {
            EMBED_CALL(exter.pingpong_init, ExternaCfg, .pingpong = &pair);
            fill = 0u;
        }
        fuzz_check(EMBED_CALL(exter.pingpong_fill, ExternaCfg, .pingpong = &pair) == fill,
                   "the fill index is the model's");
        fuzz_check(EMBED_CALL(exter.pingpong_drain, ExternaCfg, .pingpong = &pair) == (embed_u8)(fill ^ 1u),
                   "the drain index is the other one");
    }
    return 0;
}
