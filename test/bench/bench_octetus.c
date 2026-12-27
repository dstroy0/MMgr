#include <stdio.h>

#include "bench_harness.h"

#include "memoria_operor/memoria_operor.h"
#include "octetus_introitus_exitus/octetus_introitus_exitus.h"
#include "spatium/spatium.h"

#define ITERS 5000000ul
#define SPREAD 256u
#define ROOM (SPREAD + 64u)

static embed_u64 g_store[ROOM / 8u];
static embed_u64 g_srcstore[8];

#define PUT(WIDTH)                                                                                                     \
    do                                                                                                                 \
    {                                                                                                                  \
        embed_u8 *const mem_ = (embed_u8 *)g_store;                                                                    \
        double cy_ = 0.0;                                                                                              \
        BENCH_TIME_CYCLES(cy_, ITERS, {                                                                                \
            const embed_word off_ = (embed_word)(bench_i_ & (SPREAD - 1u)) & ~(embed_word)7u;                          \
            mmgr_span w_ = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem_ + off_, .cap = 8u);                           \
            EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w_, .value = (embed_u64)bench_i_,                     \
                       .bytes = (embed_word)(WIDTH));                                                                  \
            BENCH_RETAIN(mem_[off_]);                                                                                  \
        });                                                                                                            \
        printf("octetus,put,%u,%.4f\n", (unsigned)(WIDTH), cy_);                                                       \
        fflush(stdout);                                                                                                \
    } while (0)

#define TAKE(WIDTH)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        const embed_u8 *const mem_ = (const embed_u8 *)g_store;                                                        \
        double cy_ = 0.0;                                                                                              \
        BENCH_TIME_CYCLES(cy_, ITERS, {                                                                                \
            const embed_word off_ = (embed_word)(bench_i_ & (SPREAD - 1u)) & ~(embed_word)7u;                          \
            embed_u64 out_ = 0;                                                                                        \
            mmgr_cspan r_ = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = mem_ + off_, .cap = 8u);                        \
            BENCH_RETAIN(                                                                                              \
                EMBED_CALL(byteio.take_be, OctetusCfg, .read_span = &r_, .out = &out_, .bytes = (embed_word)(WIDTH))); \
            BENCH_RETAIN(out_);                                                                                        \
        });                                                                                                            \
        printf("octetus,take,%u,%.4f\n", (unsigned)(WIDTH), cy_);                                                      \
        fflush(stdout);                                                                                                \
    } while (0)

int main(void)
{
    embed_u8 *const mem = (embed_u8 *)g_store;
    embed_u8 *const src = (embed_u8 *)g_srcstore;

    for (unsigned i = 0; i < ROOM; i++)
    {
        mem[i] = (embed_u8)(i * 7u + 1u);
    }
    for (unsigned i = 0; i < EMBED_SIZEOF(g_srcstore); i++)
    {
        src[i] = (embed_u8)i;
    }

    PUT(1);
    PUT(2);
    PUT(4);
    PUT(8);

    TAKE(1);
    TAKE(2);
    TAKE(4);
    TAKE(8);

    {
        double cy_ = 0.0;
        BENCH_TIME_CYCLES(cy_, ITERS, {
            const embed_word off_ = (embed_word)(bench_i_ & (SPREAD - 1u)) & ~(embed_word)7u;
            EMBED_CALL(memor.cpy, MemoriaCfg, .dst = mem + off_, .src = src, .bytes = (embed_word)16);
            BENCH_RETAIN(mem[off_]);
        });
        printf("octetus,cpy,16,%.4f\n", cy_);
        fflush(stdout);
    }
    return 0;
}
