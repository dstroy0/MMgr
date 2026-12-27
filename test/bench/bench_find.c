#include <stdio.h>
#include <string.h>

#include "bench_harness.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "verbum_scrutor/verbum_scrutor.h"

#define HAY_BYTES 16384u
#define ITERS 8000ul

static char g_hay[HAY_BYTES + 64u];
static char g_needle[64];
static embed_word g_nlen;

static int full_match(const char *p, const char *needle, embed_word nlen)
{
    for (embed_word i = 0; i < nlen; i++)
    {
        if (p[i] != needle[i])
        {
            return 0;
        }
    }
    return 1;
}

#define DEFINE_SIEVE(ROWS)                                                                                             \
    static const char *find_sieve##ROWS(const char *hay, embed_word n, const char *needle, embed_word nlen)            \
    {                                                                                                                  \
        if (nlen == 0u)                                                                                                \
        {                                                                                                              \
            return hay;                                                                                                \
        }                                                                                                              \
        const embed_word rows = (nlen < (ROWS)) ? nlen : (embed_word)(ROWS);                                           \
        const embed_word step = MMGR_SWAR_BYTES - rows + 1u;                                                           \
                                                                                                                       \
        embed_word bc[(ROWS)];                                                                                         \
        for (embed_word k = 0; k < rows; k++)                                                                          \
        {                                                                                                              \
            bc[k] = (embed_word)(MMGR_SWAR_ONES * (embed_word)(embed_u8)needle[k]);                                    \
        }                                                                                                              \
        embed_word i = 0;                                                                                              \
        while (i + MMGR_SWAR_BYTES <= n)                                                                               \
        {                                                                                                              \
            const embed_word w = EMBED_CALL(verbum.load, ScrutWordCfg, .at = hay + i);                                 \
            embed_word m = EMBED_CALL(lane.has_zero, ScrutLaneCfg, .word = w ^ bc[0]);                                 \
            for (embed_word k = 1; k < rows; k++)                                                                      \
            {                                                                                                          \
                m &= (embed_word)(EMBED_CALL(lane.has_zero, ScrutLaneCfg, .word = w ^ bc[k]) >> (k * 8u));             \
            }                                                                                                          \
            while (m != 0u)                                                                                            \
            {                                                                                                          \
                const embed_word at_lane = EMBED_CALL(lane.first, ScrutLaneCfg, .mask = m);                            \
                if (at_lane >= step)                                                                                   \
                {                                                                                                      \
                    break;                                                                                             \
                }                                                                                                      \
                if (i + at_lane + nlen <= n && full_match(hay + i + at_lane, needle, nlen))                            \
                {                                                                                                      \
                    return hay + i + at_lane;                                                                          \
                }                                                                                                      \
                m &= (embed_word)(m - 1u);                                                                             \
            }                                                                                                          \
            i += step;                                                                                                 \
        }                                                                                                              \
        for (; i + nlen <= n; i++)                                                                                     \
        {                                                                                                              \
            if (full_match(hay + i, needle, nlen))                                                                     \
            {                                                                                                          \
                return hay + i;                                                                                        \
            }                                                                                                          \
        }                                                                                                              \
        return EMBED_NULL;                                                                                             \
    }

DEFINE_SIEVE(1)
DEFINE_SIEVE(2)
DEFINE_SIEVE(3)
DEFINE_SIEVE(4)

static const char *CORPUS = "the quick brown fox jumps over the lazy dog while the rain in spain "
                            "falls mainly on the plain and the cat sat on the mat with a hat that "
                            "was rather flat but the dog did not care for hats at all it seems ";

static void plant(const char *needle, embed_word at)
{
    const embed_word clen = strlen(CORPUS);
    for (embed_word i = 0; i < EMBED_SIZEOF(g_hay); i++)
    {
        g_hay[i] = CORPUS[i % clen];
    }
    g_nlen = strlen(needle);
    memcpy(g_needle, needle, g_nlen + 1u);
    for (embed_word i = 0; i + g_nlen < at; i++)
    {
        if (memcmp(g_hay + i, g_needle, g_nlen) == 0)
        {
            g_hay[i] = '#';
        }
    }
    memcpy(g_hay + at, g_needle, g_nlen);
}

#define ROW(LABEL, EXPR)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        double cy_ = 0.0;                                                                                              \
        BENCH_TIME_CYCLES(cy_, ITERS, {                                                                                \
            const embed_word o_ = (embed_word)(bench_i_ & 7u);                                                         \
            const void *r_ = (EXPR);                                                                                   \
            BENCH_RETAIN(r_);                                                                                          \
        });                                                                                                            \
        printf("find,%s,%s,%u,%u,%.0f,%.3f\n", LABEL, g_needle, (unsigned)g_nlen, EMBED_WORD_BITS, cy_,                \
               cy_ / (double)HAY_BYTES);                                                                               \
        fflush(stdout);                                                                                                \
    } while (0)

static void sweep(const char *needle, embed_word at)
{
    plant(needle, at);
    const embed_word n = HAY_BYTES;

    ROW("libc_strstr", strstr(g_hay + o_, g_needle));
    ROW("cellul_find", EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = g_hay + o_, .cap = n - o_, .other = g_needle,
                                  .other_cap = g_nlen + 1u, .ci = EMBED_FALSE));
    ROW("sieve1", find_sieve1(g_hay + o_, n - o_, g_needle, g_nlen));
    ROW("sieve2", find_sieve2(g_hay + o_, n - o_, g_needle, g_nlen));
    ROW("sieve3", find_sieve3(g_hay + o_, n - o_, g_needle, g_nlen));
    ROW("sieve4", find_sieve4(g_hay + o_, n - o_, g_needle, g_nlen));
}

int main(void)
{
    printf("bench,impl,needle,needle_len,lane_bits,cycles,cycles_per_byte\n");
    fflush(stdout);

    sweep("zqx", 12000u);
    sweep("the", 12000u);
    sweep("plain", 12000u);
    sweep("mainly on the", 12000u);

    return 0;
}
