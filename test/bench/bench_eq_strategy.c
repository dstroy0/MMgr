#include <stdio.h>
#include <string.h>

#include "bench_harness.h"

#include "memoria_operor/memoria_operor.h"
#include "verbum_scrutor/verbum_scrutor.h"

#define SPREAD 65536u
#define ITERS 500000ul

#define FILLER 0xA5u
#define TARGET 0x5Au

static embed_u8 g_buf[SPREAD + 128u];

static embed_word find_bytewise(const embed_u8 *p, embed_word n, embed_u8 c)
{
    for (embed_word i = 0; i < n; i++)
    {
        if (p[i] == c)
        {
            return i;
        }
    }
    return n;
}

static embed_word find_swar(const embed_u8 *p, embed_word n, embed_u8 c)
{
    const embed_word step = MMGR_SWAR_BYTES;
    embed_word i = 0;
    while (i + step <= n)
    {
        const embed_word w = EMBED_CALL(verbum.load, ScrutWordCfg, .at = p + i);
        const embed_word m = EMBED_CALL(lane.eq, ScrutLaneCfg, .word = w, .byte = c, .ci = EMBED_FALSE);
        if (m)
        {
            return i + EMBED_CALL(lane.first, ScrutLaneCfg, .mask = m);
        }
        i += step;
    }
    for (; i < n; i++)
    {
        if (p[i] == c)
        {
            return i;
        }
    }
    return n;
}

#define SWEEP(STRIDE)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        memset(g_buf, FILLER, EMBED_SIZEOF(g_buf));                                                                    \
        for (embed_word k = (STRIDE) - 1u; k < EMBED_SIZEOF(g_buf); k += (STRIDE))                                     \
        {                                                                                                              \
            g_buf[k] = TARGET;                                                                                         \
        }                                                                                                              \
        const double avg_ = (double)(STRIDE) / 2.0;                                                                    \
        double cb_ = 0.0;                                                                                              \
        double cs_ = 0.0;                                                                                              \
        double cm_ = 0.0;                                                                                              \
        BENCH_TIME_CYCLES(cb_, ITERS, {                                                                                \
            const embed_word r_ = (embed_word)(bench_i_ & (SPREAD - 1u));                                              \
            const embed_u64 v_ = (embed_u64)find_bytewise(g_buf + r_, (STRIDE) + 8u, TARGET);                          \
            BENCH_RETAIN(v_);                                                                                          \
        });                                                                                                            \
        BENCH_TIME_CYCLES(cs_, ITERS, {                                                                                \
            const embed_word r_ = (embed_word)(bench_i_ & (SPREAD - 1u));                                              \
            const embed_u64 v_ = (embed_u64)find_swar(g_buf + r_, (STRIDE) + 8u, TARGET);                              \
            BENCH_RETAIN(v_);                                                                                          \
        });                                                                                                            \
                                                                                                                       \
        BENCH_TIME_CYCLES(cm_, ITERS, {                                                                                \
            const embed_word r_ = (embed_word)(bench_i_ & (SPREAD - 1u));                                              \
            const void *q_ = EMBED_CALL(memor.chr, MemoriaCfg, .src = g_buf + r_,                                      \
                                        .bytes = (embed_word)((STRIDE) + 8u), .val = (embed_u8)TARGET);                \
            BENCH_RETAIN(q_);                                                                                          \
        });                                                                                                            \
        printf("eq_strategy,%u,%u,%.1f,%.4f,%.4f,%.4f,%.4f,%s\n", EMBED_WORD_BITS, (unsigned)(STRIDE), avg_, cb_, cs_, \
               cm_, cb_ / cm_, (cb_ < cm_) ? "bytewise" : "memor.chr");                                                \
        fflush(stdout);                                                                                                \
    } while (0)

int main(void)
{
    printf("bench,lane_bits,stride,avg_dist,cyc_bytewise,cyc_swar,cpb_bytewise,cpb_swar,winner\n");
    fflush(stdout);

    SWEEP(2u);
    SWEEP(4u);
    SWEEP(8u);
    SWEEP(16u);
    SWEEP(32u);
    SWEEP(64u);
    SWEEP(256u);
    SWEEP(1024u);

    return 0;
}
