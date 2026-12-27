/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file proximus_operor_fuzz.c
 * @brief A libFuzzer harness over the near loads and stores. Every width runs at every offset, aligned where the
 *        entry asks it, each against memcpy in the target's own order. The bytes around each store stay untouched,
 *        and the read with its target on a boundary runs against memcpy at every offset and length.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-06
 */
#include "proximus_operor/proximus_operor.h"

#include "fuzz_input.h"

#include <string.h>

#define FUZZ_BYTES 128u

static union {
    embed_u64 aligned;
    embed_u8 bytes[FUZZ_BYTES];
} s_area, s_source, s_expected;

int LLVMFuzzerTestOneInput(const embed_u8 *data, embed_address size)
{
    FuzzInput input = fuzz_input(data, size);
    while (fuzz_left(&input))
    {
        const embed_u8 op = fuzz_byte(&input);
        const embed_u64 val = fuzz_edge_word(&input);
        embed_word at = fuzz_below(&input, FUZZ_BYTES - 8u);

        for (embed_word step = 0u; step < FUZZ_BYTES; step += 1u)
        {
            s_area.bytes[step] = (embed_u8)(0x3Bu * step + 7u);
        }
        memcpy(s_expected.bytes, s_area.bytes, FUZZ_BYTES);

        switch (op % 13u)
        {
        case 0: {
            embed_u16 expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.load16, ProximusCfg, .at = s_area.bytes + at) == expected, "load16 is memcpy");
            break;
        }
        case 1: {
            embed_u32 expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.load32, ProximusCfg, .at = s_area.bytes + at) == expected, "load32 is memcpy");
            break;
        }
        case 2: {
            embed_u64 expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.load64, ProximusCfg, .at = s_area.bytes + at) == expected, "load64 is memcpy");
            break;
        }
        case 3: {
            const embed_u16 low = (embed_u16)val;
            EMBED_CALL(proxim.put16, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &low, EMBED_SIZEOF(low));
            break;
        }
        case 4: {
            const embed_u32 low = (embed_u32)val;
            EMBED_CALL(proxim.put32, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &low, EMBED_SIZEOF(low));
            break;
        }
        case 5:
            EMBED_CALL(proxim.put64, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &val, EMBED_SIZEOF(val));
            break;
        case 6: {
            embed_word expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.load, ProximusCfg, .at = s_area.bytes + at) == expected, "load is memcpy");
            break;
        }
        case 7: {
            const embed_word low = (embed_word)val;
            EMBED_CALL(proxim.put, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &low, EMBED_SIZEOF(low));
            break;
        }
        case 8: {
            at -= at % EMBED_SIZEOF(embed_word);
            embed_word expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.al_load, ProximusCfg, .at = s_area.bytes + at) == expected,
                       "al_load is memcpy at an aligned address");
            break;
        }
        case 9: {
            at -= at % EMBED_SIZEOF(embed_word);
            const embed_word low = (embed_word)val;
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &low, EMBED_SIZEOF(low));
            break;
        }
        case 10: {
            at -= at % 8u;
            embed_u64 expected;
            memcpy(&expected, s_area.bytes + at, EMBED_SIZEOF(expected));
            fuzz_check(EMBED_CALL(proxim.al_load64, ProximusCfg, .at = s_area.bytes + at) == expected,
                       "al_load64 is memcpy at an aligned address");
            break;
        }
        case 11:
            at -= at % 8u;
            EMBED_CALL(proxim.al_put64, ProximusCfg, .dst = s_area.bytes + at, .val = val);
            memcpy(s_expected.bytes + at, &val, EMBED_SIZEOF(val));
            break;
        default: {
            const embed_word from = fuzz_below(&input, FUZZ_BYTES);
            const embed_word bytes = fuzz_below(&input, FUZZ_BYTES - ((from > at) ? from : at) + 1u);
            for (embed_word step = 0u; step < FUZZ_BYTES; step += 1u)
            {
                s_source.bytes[step] = (embed_u8)(val >> (8u * (step % 8u))) ^ (embed_u8)step;
            }
            EMBED_CALL(proxim.read, ProximusCfg, .dst = s_area.bytes + at, .at = s_source.bytes + from, .size = bytes);
            memcpy(s_expected.bytes + at, s_source.bytes + from, bytes);
            break;
        }
        }
        fuzz_check(memcmp(s_area.bytes, s_expected.bytes, FUZZ_BYTES) == 0, "a store writes its bytes and only those");
    }
    return 0;
}
