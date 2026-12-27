#include "embed_types.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "device_bench.h"

#include "clz/clz.h"
#include "fractio/fractio.h"
#include "memoria_operor/memoria_operor.h"
#include "numeros_scribo/numeros_scribo.h"
#include "proximus_operor/proximus_operor.h"
#include "transformo/transformo.h"
#include "verba_scribo/verba_scribo.h"

static EMBED_ALIGN(MMGR_ALIGN_BYTES) char g_out[16];

static EMBED_ALIGN(MMGR_ALIGN_BYTES) char g_wide[64];

static volatile embed_word g_len = 30u;

static volatile embed_word g_len_whole = 32u;

static const char *volatile g_text = "the quick brown fox jumps over";

static volatile embed_u64 g_rec_u64 = 18446744073709551615ull;
static volatile embed_u32 g_rec_hex = 0xDEADBEEFu;
static volatile double g_rec_real = -2.5;

static volatile embed_u64 g_rec_bits = 0xC004000000000000ull;

static volatile embed_word g_zero_n = 6u;

static volatile double g_rec_real2 = 3.14159265358979;

static volatile double g_rec_small = 0.000123456789012345;
static volatile embed_u64 g_fix_ip = 3u;
static volatile embed_u64 g_fix_frac = 141593u;

static embed_u64 g_fix_rem = 0x121FB54442D18ull;

static embed_u64 g_fix_zero = 0u;

static embed_u32 g_pow_lo_only = 0u;

static volatile embed_u64 g_g_mant = 31415926535897932ull;

static volatile embed_u64 g_g_round = 20000000000000000ull;

static const embed_u32 POW10[10] = {1u,      10u,      100u,      1000u,      10000u,
                                    100000u, 1000000u, 10000000u, 100000000u, 1000000000u};

static const char PAIRS[201] = "00010203040506070809"
                               "10111213141516171819"
                               "20212223242526272829"
                               "30313233343536373839"
                               "40414243444546474849"
                               "50515253545556575859"
                               "60616263646566676869"
                               "70717273747576777879"
                               "80818283848586878889"
                               "90919293949596979899";

static unsigned dc_scan(embed_u32 v)
{
    unsigned digits = 1u;

    while ((digits <= 9u) && (v >= POW10[digits]))
    {
        digits++;
    }
    return digits;
}

static unsigned dc_clz(embed_u32 v)
{

    const unsigned lead = (unsigned)EMBED_CALL(clz.lead, ClzCfg, .val = (embed_u64)(v | 1u));
    const unsigned bits = 64u - lead;
    const unsigned est = ((bits * 1233u) >> 12u);

    return est + (((v | 1u) >= POW10[est]) ? 1u : 0u);
}

static void emit_one(char *out, embed_u32 v, unsigned digits)
{
    for (unsigned i = digits; i-- > 0u;)
    {
        out[i] = (char)('0' + (v % 10u));
        v /= 10u;
    }
}

static void emit_pair(char *out, embed_u32 v, unsigned digits)
{
    unsigned i = digits;

    while (i >= 2u)
    {
        const embed_u32 q = v / 100u;
        const embed_u32 r = v - (q * 100u);

        i -= 2u;
        out[i] = PAIRS[r * 2u];
        out[i + 1u] = PAIRS[(r * 2u) + 1u];
        v = q;
    }
    if (i != 0u)
    {
        out[0] = (char)('0' + v);
    }
}

static inline embed_u32 div100(embed_u32 v)
{

    return (embed_u32)(((embed_u64)v * 0x51EB851FULL) >> 37u);
}

static void emit_recip(char *out, embed_u32 v, unsigned digits)
{
    unsigned i = digits;

    while (i >= 2u)
    {
        const embed_u32 q = div100(v);
        const embed_u32 r = v - (q * 100u);

        i -= 2u;
        out[i] = PAIRS[r * 2u];
        out[i + 1u] = PAIRS[(r * 2u) + 1u];
        v = q;
    }
    if (i != 0u)
    {
        out[0] = (char)('0' + v);
    }
}

#define JEAIII_PAIR(out_, n_)                                                                                          \
    do                                                                                                                 \
    {                                                                                                                  \
        const embed_u32 d_ = (embed_u32)((n_) >> 32u);                                                                 \
        (out_)[0] = PAIRS[d_ * 2u];                                                                                    \
        (out_)[1] = PAIRS[(d_ * 2u) + 1u];                                                                             \
        (n_) = ((n_) & 0xFFFFFFFFULL) * 100ULL;                                                                        \
    } while (0)

static void emit_jeaiii(char *out, embed_u32 v, unsigned digits)
{
    char tmp[12];
    unsigned wide;
    embed_u64 n;

    if (digits <= 2u)
    {
        n = 0u;
        wide = 2u;
        tmp[0] = PAIRS[v * 2u];
        tmp[1] = PAIRS[(v * 2u) + 1u];
    }
    else if (digits <= 4u)
    {
        wide = 4u;
        n = (embed_u64)v * 42949673ULL;
        JEAIII_PAIR(&tmp[0], n);
        JEAIII_PAIR(&tmp[2], n);
    }
    else if (digits <= 6u)
    {
        wide = 6u;
        n = (embed_u64)v * 429497ULL;
        JEAIII_PAIR(&tmp[0], n);
        JEAIII_PAIR(&tmp[2], n);
        JEAIII_PAIR(&tmp[4], n);
    }
    else if (digits <= 8u)
    {
        wide = 8u;
        n = ((embed_u64)v * 281474978ULL) >> 16u;
        JEAIII_PAIR(&tmp[0], n);
        JEAIII_PAIR(&tmp[2], n);
        JEAIII_PAIR(&tmp[4], n);
        JEAIII_PAIR(&tmp[6], n);
    }
    else
    {
        wide = 10u;

        n = (digits == 9u) ? (((embed_u64)v * 1441151882ULL) >> 25u) : (((embed_u64)v * 1441151881ULL) >> 25u);
        JEAIII_PAIR(&tmp[0], n);
        JEAIII_PAIR(&tmp[2], n);
        JEAIII_PAIR(&tmp[4], n);
        JEAIII_PAIR(&tmp[6], n);
        JEAIII_PAIR(&tmp[8], n);
    }

    for (unsigned i = 0; i < digits; i++)
    {
        out[i] = tmp[(wide - digits) + i];
    }
}

static embed_word was(char *out, embed_u32 v)
{
    const unsigned d = dc_scan(v);

    emit_one(out, v, d);
    return d;
}

EMBED_FLATTEN static embed_word verba_uint_flat(char *out, embed_u32 v)
{
    return EMBED_CALL(verba_numerus.uint, VerbaNumerusCfg, .out = out, .cap = 16u, .at = 0u, .val = v, .base = 10u,
                      .min = 1u);
}

static const embed_u64 POW10_64[20] = {1ull,
                                       10ull,
                                       100ull,
                                       1000ull,
                                       10000ull,
                                       100000ull,
                                       1000000ull,
                                       10000000ull,
                                       100000000ull,
                                       1000000000ull,
                                       10000000000ull,
                                       100000000000ull,
                                       1000000000000ull,
                                       10000000000000ull,
                                       100000000000000ull,
                                       1000000000000000ull,
                                       10000000000000000ull,
                                       100000000000000000ull,
                                       1000000000000000000ull,
                                       10000000000000000000ull};

#define CUT 8u

static unsigned strip_loop(embed_u64 mant, unsigned digits)
{
    while ((digits > 1u) && ((mant % 10u) == 0u))
    {
        mant /= 10u;
        digits--;
    }
    return digits;
}

static unsigned strip_once(embed_u64 mant, unsigned digits)
{
    while (digits > 1u)
    {
        const embed_u64 q = mant / 10u;

        if ((mant - (q * 10u)) != 0u)
        {
            break;
        }
        mant = q;
        digits--;
    }
    return digits;
}

#define INV5 0xCCCCCCCCCCCCCCCDull

#define FIFTH_MAX 0x3333333333333333ull

static unsigned strip_recip(embed_u64 mant, unsigned digits)
{
    while (digits > 1u)
    {

        if ((mant & 1u) != 0u)
        {
            break;
        }

        const embed_u64 fifth = (mant >> 1) * INV5;

        if (fifth > FIFTH_MAX)
        {
            break;
        }
        mant = fifth;
        digits--;
    }
    return digits;
}

static unsigned strip_pow(embed_u64 mant, unsigned digits)
{
    unsigned low = 0u;
    unsigned high = digits - 1u;

    while (low < high)
    {

        const unsigned mid = low + ((high - low + 1u) / 2u);

        if ((mant % POW10_64[mid]) == 0u)
        {
            low = mid;
        }
        else
        {
            high = mid - 1u;
        }
    }
    return digits - low;
}

static void digits_descending(char *out, embed_u64 mant, unsigned digits)
{
    embed_u64 left = mant;
    embed_u64 divisor = POW10_64[digits - 1u];

    for (unsigned index = 0; index < digits; index++)
    {
        const embed_u64 digit = left / divisor;

        out[index] = (char)('0' + (embed_u32)digit);
        left -= digit * divisor;
        divisor /= 10u;
    }
}

static void digits_split(char *out, embed_u64 mant, unsigned digits)
{
    if (digits <= 9u)
    {
        emit_recip(out, (embed_u32)mant, digits);
        return;
    }

    const embed_u64 rest = mant / POW10_64[CUT];

    const embed_u32 low = (embed_u32)(mant - (rest * POW10_64[CUT]));

    if (digits <= 17u)
    {
        emit_recip(out, (embed_u32)rest, digits - CUT);
    }
    else
    {

        const embed_u64 top = rest / POW10_64[CUT];
        const embed_u32 mid = (embed_u32)(rest - (top * POW10_64[CUT]));

        emit_recip(out, (embed_u32)top, digits - (2u * CUT));
        emit_recip(out + (digits - (2u * CUT)), mid, CUT);
    }
    emit_recip(out + (digits - CUT), low, CUT);
}

EMBED_FLATTEN static embed_word verba_put_n_flat(char *out, const char *text, embed_word len)
{
    return EMBED_CALL(verba_textus.put_n, VerbaTextusCfg, .out = out, .cap = 64u, .at = 0u, .text = text,
                      .text_len = len);
}

EMBED_FLATTEN static void proxim_read_flat(embed_u8 *dst, const embed_u8 *src, embed_word bytes)
{
    EMBED_CALL(proxim.read, ProximusCfg, .dst = dst, .at = src, .size = bytes);
}

static unsigned dc_clz64(embed_u64 v)
{

    const unsigned lead = (unsigned)EMBED_CALL(clz.lead, ClzCfg, .val = (embed_u64)(v | 1u));
    const unsigned bits = 64u - lead;
    const unsigned est = (bits * 1233u) >> 12u;

    return est + (((v | 1u) >= POW10_64[est]) ? 1u : 0u);
}

static void emit20(char *out, embed_u64 value, unsigned digits)
{
    if (value <= 0xFFFFFFFFU)
    {

        emit_recip(out, (embed_u32)value, digits);
        return;
    }

    const embed_u64 rest = value / POW10_64[8];
    const embed_u32 low = (embed_u32)(value - (rest * POW10_64[8]));

    if (rest <= 0xFFFFFFFFU)
    {
        emit_recip(out, (embed_u32)rest, digits - 8u);
    }
    else
    {
        const embed_u64 top = rest / POW10_64[8];
        const embed_u32 mid = (embed_u32)(rest - (top * POW10_64[8]));

        emit_recip(out, (embed_u32)top, digits - 16u);
        emit_recip(out + (digits - 16u), mid, 8u);
    }
    emit_recip(out + (digits - 8u), low, 8u);
}

static embed_word uint_test_inside(char *out, embed_u64 val)
{
    const unsigned digits = dc_clz64(val);

    emit20(out, val, digits);
    return digits;
}

static embed_word uint_test_outside(char *out, embed_u64 val)
{
    const unsigned digits = dc_clz64(val);

    if (val <= 0xFFFFFFFFU)
    {

        emit_recip(out, (embed_u32)val, digits);
    }
    else
    {
        emit20(out, val, digits);
    }
    return digits;
}

typedef embed_word bench_aequus_word_t EMBED_ALIAS;

typedef embed_word bench_proxim_word_t EMBED_RAW;

typedef struct
{
    embed_u8 *dst;
    const embed_u8 *src;
    embed_word bytes;
} BenchCopyCtx;

static void copy_words_args(BenchCopyCtx *args)
{
    embed_word w = args->bytes & ~(embed_word)(EMBED_SIZEOF(embed_word) - 1u);

    if (w == 0u)
    {
        return;
    }
    args->bytes -= w;

    do
    {
        *(bench_aequus_word_t *)args->dst = *(const bench_aequus_word_t *)args->src;
        args->dst += EMBED_SIZEOF(embed_word);
        args->src += EMBED_SIZEOF(embed_word);
        w -= EMBED_SIZEOF(embed_word);
    } while (w);
}

static void copy_words_locals(BenchCopyCtx *args)
{
    embed_word w = args->bytes & ~(embed_word)(EMBED_SIZEOF(embed_word) - 1u);

    if (w == 0u)
    {
        return;
    }
    args->bytes -= w;

    embed_u8 *to = args->dst;
    const embed_u8 *from = args->src;

    do
    {
        *(bench_aequus_word_t *)to = *(const bench_aequus_word_t *)from;
        to += EMBED_SIZEOF(embed_word);
        from += EMBED_SIZEOF(embed_word);
        w -= EMBED_SIZEOF(embed_word);
    } while (w);

    args->dst = to;
    args->src = from;
}

static void copy_words_two(BenchCopyCtx *args)
{
    embed_word w = args->bytes & ~(embed_word)(EMBED_SIZEOF(embed_word) - 1u);

    if (w == 0u)
    {
        return;
    }
    args->bytes -= w;

    while (w >= (2u * EMBED_SIZEOF(embed_word)))
    {
        *(bench_aequus_word_t *)args->dst = *(const bench_aequus_word_t *)args->src;
        *(bench_aequus_word_t *)(args->dst + EMBED_SIZEOF(embed_word)) =
            *(const bench_aequus_word_t *)(args->src + EMBED_SIZEOF(embed_word));
        args->dst += 2u * EMBED_SIZEOF(embed_word);
        args->src += 2u * EMBED_SIZEOF(embed_word);
        w -= 2u * EMBED_SIZEOF(embed_word);
    }
    if (w != 0u)
    {
        *(bench_aequus_word_t *)args->dst = *(const bench_aequus_word_t *)args->src;
        args->dst += EMBED_SIZEOF(embed_word);
        args->src += EMBED_SIZEOF(embed_word);
    }
}

static void copy_words_counted(BenchCopyCtx *args)
{
    const embed_word words = args->bytes / EMBED_SIZEOF(embed_word);

    if (words == 0u)
    {
        return;
    }
    args->bytes -= words * EMBED_SIZEOF(embed_word);

    bench_aequus_word_t *const to = (bench_aequus_word_t *)args->dst;
    const bench_aequus_word_t *const from = (const bench_aequus_word_t *)args->src;

    for (embed_word index = 0; index < words; index++)
    {
        to[index] = from[index];
    }

    args->dst += words * EMBED_SIZEOF(embed_word);
    args->src += words * EMBED_SIZEOF(embed_word);
}

static void copy_read_flat(embed_u8 *dst, const embed_u8 *src, embed_word bytes)
{

    const embed_word skew = (embed_word)((0u - (embed_address)dst) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u));
    const embed_word head = (skew < bytes) ? skew : bytes;
    const embed_word left = bytes - head;
    const embed_word words = left / EMBED_SIZEOF(embed_word);
    const embed_word tail = left - (words * EMBED_SIZEOF(embed_word));

    for (embed_word index = 0; index < head; index++)
    {
        dst[index] = src[index];
    }
    dst += head;
    src += head;

    if ((((embed_address)src) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u)) == 0u)
    {
        bench_aequus_word_t *const to = (bench_aequus_word_t *)dst;
        const bench_aequus_word_t *const from = (const bench_aequus_word_t *)src;

        for (embed_word index = 0; index < words; index++)
        {
            to[index] = from[index];
        }
    }
    else
    {
        bench_aequus_word_t *const to = (bench_aequus_word_t *)dst;
        const bench_proxim_word_t *const from = (const bench_proxim_word_t *)src;

        for (embed_word index = 0; index < words; index++)
        {
            to[index] = from[index];
        }
    }
    dst += words * EMBED_SIZEOF(embed_word);
    src += words * EMBED_SIZEOF(embed_word);

    for (embed_word index = 0; index < tail; index++)
    {
        dst[index] = src[index];
    }
}

static void copy_read_overlap(embed_u8 *dst, const embed_u8 *src, embed_word bytes)
{
    if (bytes < EMBED_SIZEOF(embed_word))
    {
        for (embed_word index = 0; index < bytes; index++)
        {
            dst[index] = src[index];
        }
        return;
    }

    const embed_word skew = (embed_word)((0u - (embed_address)dst) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u));
    embed_u8 *const base = dst;
    const embed_u8 *const from_base = src;
    const embed_word total = bytes;

    for (embed_word index = 0; index < skew; index++)
    {
        dst[index] = src[index];
    }
    dst += skew;
    src += skew;

    const embed_word words = (total - skew) / EMBED_SIZEOF(embed_word);
    bench_aequus_word_t *const to = (bench_aequus_word_t *)dst;

    if ((((embed_address)src) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u)) == 0u)
    {
        const bench_aequus_word_t *const wfrom = (const bench_aequus_word_t *)src;

        for (embed_word index = 0; index < words; index++)
        {
            to[index] = wfrom[index];
        }
    }
    else
    {
        const bench_proxim_word_t *const wfrom = (const bench_proxim_word_t *)src;

        for (embed_word index = 0; index < words; index++)
        {
            to[index] = wfrom[index];
        }
    }

    *(bench_proxim_word_t *)(base + total - EMBED_SIZEOF(embed_word)) =
        *(const bench_proxim_word_t *)(from_base + total - EMBED_SIZEOF(embed_word));
}

static void copy_read_fastpath(embed_u8 *dst, const embed_u8 *src, embed_word bytes)
{

    if (((((embed_address)dst) | ((embed_address)src)) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u)) == 0u)
    {
        const embed_word words = bytes / EMBED_SIZEOF(embed_word);
        bench_aequus_word_t *const to = (bench_aequus_word_t *)dst;
        const bench_aequus_word_t *const wfrom = (const bench_aequus_word_t *)src;

        for (embed_word index = 0; index < words; index++)
        {
            to[index] = wfrom[index];
        }

        for (embed_word index = words * EMBED_SIZEOF(embed_word); index < bytes; index++)
        {
            dst[index] = src[index];
        }
        return;
    }

    copy_read_flat(dst, src, bytes);
}

static void copy_read_dispatch(embed_u8 *dst, const embed_u8 *src, embed_word bytes)
{

    const embed_word skew = (embed_word)((0u - (embed_address)dst) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u));
    const embed_word head = (skew < bytes) ? skew : bytes;
    embed_word index = 0;

    while (index != head)
    {
        dst[index] = src[index];
        index++;
    }
    dst += head;
    src += head;

    const embed_word left = bytes - head;
    const embed_word words = left / EMBED_SIZEOF(embed_word);
    bench_aequus_word_t *const to = (bench_aequus_word_t *)dst;

    if ((((embed_address)src) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u)) != 0u)
    {
        copy_read_flat(dst, src, left);
        return;
    }

    const bench_aequus_word_t *const from = (const bench_aequus_word_t *)src;

    switch (words)
    {
    default: {
        embed_word at = 0;

        while (at != words)
        {
            to[at] = from[at];
            at++;
        }
        break;
    }
    case 8u:
        to[7] = from[7];

    case 7u:
        to[6] = from[6];

    case 6u:
        to[5] = from[5];

    case 5u:
        to[4] = from[4];

    case 4u:
        to[3] = from[3];

    case 3u:
        to[2] = from[2];

    case 2u:
        to[1] = from[1];

    case 1u:
        to[0] = from[0];

    case 0u:
        break;
    }

    const embed_word done = words * EMBED_SIZEOF(embed_word);

    for (embed_word at = done; at != left; at++)
    {
        dst[at] = src[at];
    }
}

typedef struct
{
    embed_u64 hi;
    embed_u64 lo;
} BenchProduct;

static void bench_mul_wide(embed_u64 a, embed_u64 b, BenchProduct *out)
{
    const embed_u64 half = (embed_u64)0xFFFFFFFFu;
    const embed_u64 a0 = a & half;
    const embed_u64 a1 = a >> 32;
    const embed_u64 b0 = b & half;
    const embed_u64 b1 = b >> 32;

    const embed_u64 p00 = a0 * b0;
    const embed_u64 p01 = a0 * b1;
    const embed_u64 p10 = a1 * b0;
    const embed_u64 p11 = a1 * b1;
    const embed_u64 mid = (p00 >> 32) + (p01 & half) + (p10 & half);

    out->lo = (p00 & half) | (mid << 32);
    out->hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

static void bench_mul_narrow(embed_u64 a, embed_u64 b, BenchProduct *out)
{

    const embed_u32 a0 = (embed_u32)a;
    const embed_u32 a1 = (embed_u32)(a >> 32);
    const embed_u32 b0 = (embed_u32)b;
    const embed_u32 b1 = (embed_u32)(b >> 32);

    const embed_u64 p00 = (embed_u64)a0 * b0;
    const embed_u64 p01 = (embed_u64)a0 * b1;
    const embed_u64 p10 = (embed_u64)a1 * b0;
    const embed_u64 p11 = (embed_u64)a1 * b1;
    const embed_u64 mid = (p00 >> 32) + (embed_u32)p01 + (embed_u32)p10;

    out->lo = ((embed_u64)(embed_u32)p00) | (mid << 32);
    out->hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

typedef struct
{
    embed_u64 hi;
    embed_u64 lo;
    embed_i32 fe2;
    embed_u32 rest;
} BenchWide;

static void bench_norm(BenchWide *w)
{
    if (w->hi == 0u)
    {
        if (w->lo == 0u)
        {
            return;
        }
        w->hi = w->lo;
        w->lo = 0u;
        w->fe2 -= 64;
    }

    const embed_i32 n = (embed_i32)EMBED_CALL(clz.lead, ClzCfg, .val = (embed_u64)w->hi);
    if (n != 0)
    {
        w->hi = (w->hi << n) | (w->lo >> (64 - n));
        w->lo <<= n;
        w->fe2 -= n;
    }
}

static void bench_pow_128(BenchWide *w, embed_u64 ghi, embed_u64 glo, embed_i32 ge2)
{
    BenchProduct hh;
    BenchProduct hl;
    BenchProduct lh;
    BenchProduct ll;

    bench_mul_narrow(w->hi, ghi, &hh);
    bench_mul_narrow(w->hi, glo, &hl);
    bench_mul_narrow(w->lo, ghi, &lh);
    bench_mul_narrow(w->lo, glo, &ll);

    embed_u64 carry = 0u;
    embed_u64 col1 = ll.hi + hl.lo;
    carry += (col1 < ll.hi) ? 1u : 0u;
    const embed_u64 col1b = col1 + lh.lo;
    carry += (col1b < col1) ? 1u : 0u;
    col1 = col1b;

    embed_u64 col2 = hh.lo + hl.hi;
    embed_u64 carry2 = (col2 < hh.lo) ? 1u : 0u;
    const embed_u64 col2b = col2 + lh.hi;
    carry2 += (col2b < col2) ? 1u : 0u;
    col2 = col2b + carry;
    carry2 += (col2 < col2b) ? 1u : 0u;

    if ((ll.lo != 0u) || (col1 != 0u))
    {
        w->rest = 1u;
    }
    w->hi = hh.hi + carry2;
    w->lo = col2;
    w->fe2 = w->fe2 + ge2 + 128;
    bench_norm(w);
}

static void bench_pow_64(BenchWide *w, embed_u64 g)
{
    BenchProduct hh;
    BenchProduct lh;

    bench_mul_narrow(w->hi, g, &hh);
    bench_mul_narrow(w->lo, g, &lh);

    const embed_u64 col = hh.lo + lh.hi;
    const embed_u64 carry = (col < hh.lo) ? 1u : 0u;

    if (lh.lo != 0u)
    {
        w->rest = 1u;
    }
    w->hi = hh.hi + carry;
    w->lo = col;
    w->fe2 = w->fe2 + 64;
    bench_norm(w);
}

static void bench_walk_fixed(BenchWide *w, embed_i32 ex)
{
    const embed_i32 k = (ex < 0) ? -ex : ex;

    for (embed_i32 i = 0; i < MMGR_POW5_STEPS; ++i)
    {
        if (((k >> i) & 1) != 0)
        {
            const MmgrPow5 *const p = (ex < 0) ? &mmgr_pow5_down[i] : &mmgr_pow5_up[i];

            bench_pow_128(w, p->hi, p->lo, (embed_i32)p->e2);
        }
    }
    w->fe2 += ex;
}

static void bench_walk_early(BenchWide *w, embed_i32 ex)
{
    embed_i32 k = (ex < 0) ? -ex : ex;

    for (embed_i32 i = 0; (i < MMGR_POW5_STEPS) && (k != 0); ++i)
    {
        if ((k & 1) != 0)
        {
            const MmgrPow5 *const p = (ex < 0) ? &mmgr_pow5_down[i] : &mmgr_pow5_up[i];

            bench_pow_128(w, p->hi, p->lo, (embed_i32)p->e2);
        }
        k >>= 1;
    }
    w->fe2 += ex;
}

static const embed_u64 BENCH_POW10_U64[19] = {1ull,
                                              10ull,
                                              100ull,
                                              1000ull,
                                              10000ull,
                                              100000ull,
                                              1000000ull,
                                              10000000ull,
                                              100000000ull,
                                              1000000000ull,
                                              10000000000ull,
                                              100000000000ull,
                                              1000000000000ull,
                                              10000000000000ull,
                                              100000000000000ull,
                                              1000000000000000ull,
                                              10000000000000000ull,
                                              100000000000000000ull,
                                              1000000000000000000ull};

static void bench_walk_exact(BenchWide *w, embed_i32 ex)
{
    embed_i32 left = ex;

    while (left > 0)
    {
        const embed_i32 take = (left > 18) ? 18 : left;

        bench_pow_64(w, BENCH_POW10_U64[take]);
        left -= take;
    }
    w->fe2 += 0;
}

// muto_seat: the mantissa into the high word, the exponent down by 64, the caller's dropped bits
// into the sticky, then normalize.
static void bench_seat(BenchWide *w, embed_u64 mant, embed_i32 e2, embed_u32 dropped)
{
    w->hi = mant;
    w->lo = 0u;
    w->fe2 = e2 - 64;
    w->rest = dropped;
    bench_norm(w);
}

// muto_to_u64's tie test as it is. Round up on a half only when something remains below it or
// the low bit says so, with above exclusive-ored in. That is ties to even at above 0.
static embed_u64 bench_to_u64_even(const BenchWide *w, embed_u32 above)
{
    if ((w->hi | w->lo) == 0u)
    {
        return 0u;
    }

    const embed_i32 total_shift = -(w->fe2);

    if (total_shift > 128)
    {
        return 0u;
    }
    if (total_shift < 64)
    {
        return ~(embed_u64)0;
    }

    const embed_u32 word_shift = (embed_u32)(total_shift - 64);
    const embed_u64 low_mask = (word_shift == 0u) ? 0u : (((embed_u64)1 << (word_shift - 1u)) - 1u);
    embed_u64 whole;
    embed_u64 half;
    embed_u64 rest = (w->rest != 0u) ? 1u : 0u;

    if (word_shift == 0u)
    {
        whole = w->hi;
        half = (w->lo >> 63) & 1u;
        rest |= ((w->lo & (((embed_u64)1 << 63) - 1u)) != 0u) ? 1u : 0u;
    }
    else if (word_shift < 64u)
    {
        whole = w->hi >> word_shift;
        half = (w->hi >> (word_shift - 1u)) & 1u;
        rest |= ((w->hi & low_mask) != 0u) ? 1u : 0u;
        rest |= (w->lo != 0u) ? 1u : 0u;
    }
    else
    {
        whole = 0u;
        half = w->hi >> 63;
        rest |= ((w->hi & (((embed_u64)1 << 63) - 1u)) != 0u) ? 1u : 0u;
        rest |= (w->lo != 0u) ? 1u : 0u;
    }

    const embed_u32 odd = ((embed_u32)(whole & 1u)) ^ (above & 1u);

    if ((half != 0u) && ((rest != 0u) || (odd != 0u)))
    {
        whole += 1u;
    }
    return whole;
}

// The same, with the tie taken up. A half rounds up whatever lies below it and whatever the parity
// is, as leaves rest and above with nothing to say.
static embed_u64 bench_to_u64_up(const BenchWide *w)
{
    if ((w->hi | w->lo) == 0u)
    {
        return 0u;
    }

    const embed_i32 total_shift = -(w->fe2);

    if (total_shift > 128)
    {
        return 0u;
    }
    if (total_shift < 64)
    {
        return ~(embed_u64)0;
    }

    const embed_u32 word_shift = (embed_u32)(total_shift - 64);
    embed_u64 whole;
    embed_u64 half;

    if (word_shift == 0u)
    {
        whole = w->hi;
        half = (w->lo >> 63) & 1u;
    }
    else if (word_shift < 64u)
    {
        whole = w->hi >> word_shift;
        half = (w->hi >> (word_shift - 1u)) & 1u;
    }
    else
    {
        whole = 0u;
        half = w->hi >> 63;
    }

    if (half != 0u)
    {
        whole += 1u;
    }
    return whole;
}

// muto_scale_to_u64's own shape: seat, apply the power of ten, round. verba_fixed reaches the exact power path
// alone, since MMGR_FIXED_MAX_DECIMALS is eighteen.
static void bench_scale_parts(BenchWide *w, embed_u64 rem, embed_i32 e2, unsigned decimals)
{
    bench_seat(w, rem, e2, 0u);
    if (decimals > 0u)
    {
        bench_pow_64(w, BENCH_POW10_U64[decimals]);
    }
}

static embed_u32 pow_is_correct(void)
{
    static const embed_u64 seeds[5] = {0x8000000000000000ull, 0xFFFFFFFFFFFFFFFFull, 0x9E3779B97F4A7C15ull,
                                       0x0123456789ABCDEFull, 0xC000000000000000ull};
    embed_u32 bad = 0u;

    for (unsigned which = 0; which < 5u; which++)
    {
        for (embed_i32 ex = 1; ex <= 60; ex++)
        {
            BenchWide walked = {seeds[which], 0u, -51, 0u};
            BenchWide chunked = {seeds[which], 0u, -51, 0u};

            bench_walk_fixed(&walked, ex);
            bench_walk_exact(&chunked, ex);

            if ((walked.hi != chunked.hi) || (walked.fe2 != chunked.fe2))
            {
                bad++;
            }
            else if (walked.lo != chunked.lo)
            {
                g_pow_lo_only++;
            }
        }
    }
    return bad;
}

static volatile embed_u64 g_mul_a = 0x123456789ABCDEFull;
static volatile embed_u64 g_mul_b = 0xFEDCBA987654321ull;

static volatile embed_u64 g_pow_ten = 1000000ull;

static BenchWide g_wide_a;
static BenchWide g_wide_b;

static BenchProduct g_mul_out;

#define CUT_MAGIC 0xABCC77118461CEFDull

#define CUT_SHIFT 26u

static embed_u64 cut_magic(embed_u64 value)
{
    BenchProduct p;

    bench_mul_narrow(value, CUT_MAGIC, &p);
    return p.hi >> CUT_SHIFT;
}

static embed_u32 cut_is_correct(void)
{
    embed_u32 bad = 0u;
    embed_u64 probe = 1u;

    for (unsigned k = 0; k < 20u; k++)
    {
        const embed_u64 around[3] = {probe - 1u, probe, probe + 1u};

        for (unsigned which = 0; which < 3u; which++)
        {
            if (cut_magic(around[which]) != (around[which] / POW10_64[8]))
            {
                bad++;
            }
        }
        probe *= 10u;
    }

    embed_u64 walk = 7u;

    for (unsigned step = 0; step < 4000u; step++)
    {
        if (cut_magic(walk) != (walk / POW10_64[8]))
        {
            bad++;
        }

        walk = (walk * 6364136223846793005ull) + 1442695040888963407ull;
    }
    return bad;
}

static embed_u8 g_check_src[192];
static embed_u8 g_check_dst[192];

static embed_u32 copy_is_correct(void)
{
    embed_u32 bad = 0u;

    for (embed_u32 index = 0; index < EMBED_SIZEOF(g_check_src); index++)
    {

        g_check_src[index] = (embed_u8)(index + 1u);
    }

    for (embed_u32 soff = 0; soff < 8u; soff++)
    {
        for (embed_u32 doff = 0; doff < 8u; doff++)
        {
            for (embed_u32 len = 0; len <= 64u; len++)
            {
                memset(g_check_dst, 0xA5, EMBED_SIZEOF(g_check_dst));

                EMBED_CALL(proxim.read, ProximusCfg, .dst = g_check_dst + doff, .at = g_check_src + soff, .size = len);

                if (doff != 0u)
                {
                    bad += (g_check_dst[doff - 1u] != 0xA5u) ? 1u : 0u;
                }
                bad += (g_check_dst[doff + len] != 0xA5u) ? 1u : 0u;

                for (embed_u32 index = 0; index < len; index++)
                {
                    if (g_check_dst[doff + index] != g_check_src[soff + index])
                    {
                        bad++;
                        break;
                    }
                }
            }
        }
    }
    return bad;
}

static embed_word libc_put_n(char *out, embed_word cap, embed_word at, const char *src, embed_word len)
{
    if ((at >= cap) || (len > ((cap - at) - 1u)))
    {
        return cap;
    }
    memcpy(out + at, src, len);
    return at + len;
}

static embed_word zeros_per_byte(char *out, embed_word cap, embed_word at, embed_word n)
{
    while (n-- != 0u)
    {
        if ((at >= cap) || (1u > ((cap - at) - 1u)))
        {
            return cap;
        }
        out[at] = '0';
        at += 1u;
    }
    return at;
}

static embed_word zeros_one_test(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }
    for (embed_word k = 0; k < n; k++)
    {
        out[at + k] = '0';
    }
    return at + n;
}

static embed_word zeros_one_test_noopt(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }
    for (embed_word k = 0; k < n; k++)
    {

        *(volatile char *)(out + at + k) = '0';
    }
    return at + n;
}

static embed_word zeros_memor_set(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = out + at, .bytes = n, .val = (embed_u8)'0');
    return at + n;
}

static embed_word zeros_hybrid(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }
    if (n <= 8u)
    {
        for (embed_word k = 0; k < n; k++)
        {

            *(volatile char *)(out + at + k) = '0';
        }
        return at + n;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = out + at, .bytes = n, .val = (embed_u8)'0');
    return at + n;
}

static embed_word zeros_built(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }

    char *const to = out + at;

    switch (n)
    {
    default:
        EMBED_CALL(memor.set, MemoriaCfg, .dst = to, .bytes = n, .val = (embed_u8)'0');
        break;
    case 8u:
        to[7] = '0';

    case 7u:
        to[6] = '0';

    case 6u:
        to[5] = '0';

    case 5u:
        to[4] = '0';

    case 4u:
        to[3] = '0';

    case 3u:
        to[2] = '0';

    case 2u:
        to[1] = '0';

    case 1u:
        to[0] = '0';

    case 0u:
        break;
    }
    return at + n;
}

static embed_word zeros_proxim(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }

    char *const to = out + at;

    switch (n)
    {
    default: {

        const embed_u64 lanes = ((~(embed_u64)0) / 0xFFu) * (embed_u64)'0';
        embed_word k = 0u;

        while ((n - k) >= EMBED_SIZEOF(embed_word))
        {
            EMBED_CALL(proxim.put, ProximusCfg, .dst = (embed_u8 *)to + k, .val = lanes);
            k += EMBED_SIZEOF(embed_word);
        }
        while (k != n)
        {
            to[k] = '0';
            k += 1u;
        }
        break;
    }
    case 8u:
        to[7] = '0';

    case 7u:
        to[6] = '0';

    case 6u:
        to[5] = '0';

    case 5u:
        to[4] = '0';

    case 4u:
        to[3] = '0';

    case 3u:
        to[2] = '0';

    case 2u:
        to[1] = '0';

    case 1u:
        to[0] = '0';

    case 0u:
        break;
    }
    return at + n;
}

static embed_word zeros_aligned_fill(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }

    char *const to = out + at;

    switch (n)
    {
    default: {

        const embed_u64 lanes = ((~(embed_u64)0) / 0xFFu) * (embed_u64)'0';

        const embed_word skew = (embed_word)((0u - (embed_address)to) & (embed_address)(EMBED_SIZEOF(embed_word) - 1u));
        const embed_word head = (skew < n) ? skew : n;
        embed_u8 *put = (embed_u8 *)to;
        embed_word left = n;

        for (embed_word k = 0; k < head; k++)
        {
            *put++ = (embed_u8)'0';
        }
        left -= head;

        embed_word words = left - (left & (EMBED_SIZEOF(embed_word) - 1u));

        while (words >= (4u * EMBED_SIZEOF(embed_word)))
        {
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = put, .val = lanes);
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = put + EMBED_SIZEOF(embed_word), .val = lanes);
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = put + (2u * EMBED_SIZEOF(embed_word)), .val = lanes);
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = put + (3u * EMBED_SIZEOF(embed_word)), .val = lanes);
            put += 4u * EMBED_SIZEOF(embed_word);
            words -= 4u * EMBED_SIZEOF(embed_word);
            left -= 4u * EMBED_SIZEOF(embed_word);
        }
        while (words != 0u)
        {
            EMBED_CALL(proxim.al_put, ProximusCfg, .dst = put, .val = lanes);
            put += EMBED_SIZEOF(embed_word);
            words -= EMBED_SIZEOF(embed_word);
            left -= EMBED_SIZEOF(embed_word);
        }
        while (left != 0u)
        {
            *put++ = (embed_u8)'0';
            left -= 1u;
        }
        break;
    }
    case 8u:
        to[7] = '0';

    case 7u:
        to[6] = '0';

    case 6u:
        to[5] = '0';

    case 5u:
        to[4] = '0';

    case 4u:
        to[3] = '0';

    case 3u:
        to[2] = '0';

    case 2u:
        to[1] = '0';

    case 1u:
        to[0] = '0';

    case 0u:
        break;
    }
    return at + n;
}

static embed_word zeros_plain(char *out, embed_word cap, embed_word at, embed_word n)
{
    if ((at >= cap) || (n > ((cap - at) - 1u)))
    {
        return cap;
    }
    for (embed_word k = 0; k < n; k++)
    {
        out[at + k] = '0';
    }
    return at + n;
}

static embed_word digits_per_char(char *out, embed_word cap, embed_word at, const char *src, embed_word n,
                                  embed_word point)
{
    for (embed_word index = 0; index < n; index++)
    {
        if ((index == point) && (index != 0u))
        {
            if ((at >= cap) || (1u > ((cap - at) - 1u)))
            {
                return cap;
            }
            out[at] = '.';
            at += 1u;
        }
        if ((at >= cap) || (1u > ((cap - at) - 1u)))
        {
            return cap;
        }
        out[at] = src[index];
        at += 1u;
    }
    return at;
}

static embed_word digits_one_test(char *out, embed_word cap, embed_word at, const char *src, embed_word n,
                                  embed_word point)
{
    const embed_word width = n + (((point != 0u) && (point < n)) ? 1u : 0u);

    if ((at >= cap) || (width > ((cap - at) - 1u)))
    {
        return cap;
    }

    embed_word put = at;

    for (embed_word index = 0; index < n; index++)
    {
        if ((index == point) && (index != 0u))
        {
            out[put] = '.';
            put += 1u;
        }
        out[put] = src[index];
        put += 1u;
    }
    return put;
}

static embed_word digits_two_runs(char *out, embed_word cap, embed_word at, const char *src, embed_word n,
                                  embed_word point)
{
    const embed_bool has_point = (embed_bool)((point != 0u) && (point < n));
    const embed_word width = n + (has_point ? 1u : 0u);

    if ((at >= cap) || (width > ((cap - at) - 1u)))
    {
        return cap;
    }

    const embed_word lead = has_point ? point : n;
    embed_word put = at;

    for (embed_word index = 0; index < lead; index++)
    {
        out[put + index] = src[index];
    }
    put += lead;

    if (has_point)
    {
        out[put] = '.';
        put += 1u;

        for (embed_word index = lead; index < n; index++)
        {
            out[put + (index - lead)] = src[index];
        }
        put += n - lead;
    }
    return put;
}

static embed_word digits_scratch(char *out, embed_word cap, embed_word at, embed_u64 mant, unsigned digits,
                                 embed_word point)
{
    char scratch[24];
    const embed_bool has_point = (embed_bool)((point != 0u) && (point < digits));
    const embed_word width = digits + (has_point ? 1u : 0u);

    if ((at >= cap) || (width > ((cap - at) - 1u)))
    {
        return cap;
    }

    emit20(scratch, mant, digits);

    const embed_word lead = has_point ? point : digits;
    embed_word put = at;

    for (embed_word index = 0; index < lead; index++)
    {
        out[put + index] = scratch[index];
    }
    put += lead;

    if (has_point)
    {
        out[put] = '.';
        put += 1u;

        for (embed_word index = lead; index < digits; index++)
        {
            out[put + (index - lead)] = scratch[index];
        }
        put += digits - lead;
    }
    return put;
}

static embed_word digits_inplace(char *out, embed_word cap, embed_word at, embed_u64 mant, unsigned digits,
                                 embed_word point)
{
    const embed_bool has_point = (embed_bool)((point != 0u) && (point < digits));
    const embed_word width = digits + (has_point ? 1u : 0u);

    if ((at >= cap) || (width > ((cap - at) - 1u)))
    {
        return cap;
    }

    if (!has_point)
    {
        emit20(out + at, mant, digits);
        return at + digits;
    }

    emit20(out + at + 1u, mant, digits);

    for (embed_word index = 0; index < point; index++)
    {
        out[at + index] = out[at + index + 1u];
    }
    out[at + point] = '.';
    return at + width;
}

static int frexp_exponent(double value)
{
    int found = 0;

    (void)frexp(value, &found);
    return found;
}

static embed_u64 bits_via_memcpy(double value)
{
    embed_u64 held = 0u;

    memcpy(&held, &value, EMBED_SIZEOF(held));
    return held;
}

typedef struct
{
    embed_u64 int_part;
    embed_u64 rem;
    embed_iword e2;
} BenchFixedParts;

static BenchFixedParts bench_fixed_parts(double value)
{
    const embed_u64 bits = EMBED_CALL(fract.to_bits, FractioCfg, .val = value);
    const embed_u64 biased_exp = EMBED_CALL(fract.exp, FractioCfg, .bits = bits);
    embed_u64 mant = EMBED_CALL(fract.mant, FractioCfg, .bits = bits);
    BenchFixedParts parts = {0u, 0u, 1 - MMGR_DBL_BIAS - (embed_iword)MMGR_DBL_MANT_BITS};

    if (biased_exp != 0u)
    {
        mant |= 1ULL << MMGR_DBL_MANT_BITS;
        parts.e2 = (embed_iword)(biased_exp - MMGR_DBL_BIAS - MMGR_DBL_MANT_BITS);
    }

    if (parts.e2 >= 0)
    {
        parts.int_part = mant << (embed_word)parts.e2;
    }
    else
    {
        const embed_word shift = (embed_word)(-parts.e2);

        if (shift < 64u)
        {
            parts.int_part = mant >> shift;
            parts.rem = mant - (parts.int_part << shift);
        }
        else
        {
            parts.rem = mant;
        }
    }
    return parts;
}

// What the shipped entry produces, which the report checks against.
static embed_u64 bench_fixed_frac(BenchFixedParts parts, embed_u8 decimals)
{
    embed_u64 rem = parts.rem;

    return EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &rem, .e2 = parts.e2, .ex = (embed_iword)decimals);
}

// The local copy of the scale, rounded by whichever of the two tie rules the row names. The library
// entry is not on this path, and so both rules stay measurable whichever one the module carries.
static embed_u64 bench_local_frac(BenchFixedParts parts, embed_u8 decimals, embed_word above, int take_tie_up)
{
    BenchWide wide;

    bench_scale_parts(&wide, parts.rem, (embed_i32)parts.e2, decimals);
    return (take_tie_up != 0) ? bench_to_u64_up(&wide) : bench_to_u64_even(&wide, (embed_u32)above);
}

typedef struct
{
    double value;
    embed_u8 decimals;
    embed_u64 half_up;
} BenchTie;

static const BenchTie BENCH_TIES[] = {
    {0.5, 0u, 1ull},    {1.5, 0u, 1ull},    {2.5, 0u, 1ull},     {3.5, 0u, 1ull},
    {2.25, 1u, 3ull},   {2.75, 1u, 8ull},   {0.125, 2u, 13ull},  {0.375, 2u, 38ull},
    {0.625, 2u, 63ull}, {0.875, 2u, 88ull}, {0.0625, 3u, 63ull}, {0.1875, 3u, 188ull},
};

static BenchFixedParts g_tie_half;
static BenchFixedParts g_tie_eighth;
static BenchFixedParts g_tie_pi;

// The cost rows read every operand through these, and so neither arm can fold to a constant and
// both pay the same load. The only difference left between the arms is how `above` comes about,
// the change under measure.
static volatile embed_u64 g_tie_rem;
static volatile embed_i32 g_tie_e2;
static volatile embed_u8 g_tie_dec;
static volatile embed_u64 g_tie_int;
static volatile embed_u64 g_tie_one = 1u;

static void bench_tie_load(BenchFixedParts parts, embed_u8 decimals)
{
    g_tie_rem = parts.rem;
    g_tie_e2 = (embed_i32)parts.e2;
    g_tie_dec = decimals;
    g_tie_int = parts.int_part;
}

// Both cost arms walk the same local scale and differ only in the tie rule, and so the row reports
// the tie rule's cost alone.
static embed_u64 bench_tie_even(void)
{
    BenchWide wide;

    bench_scale_parts(&wide, g_tie_rem, g_tie_e2, g_tie_dec);
    return bench_to_u64_even(&wide, (embed_u32)(g_tie_int & 1u));
}

static embed_u64 bench_tie_up(void)
{
    BenchWide wide;

    bench_scale_parts(&wide, g_tie_rem, g_tie_e2, g_tie_dec);
    return bench_to_u64_up(&wide);
}

static void bench_round_report(void)
{
    g_tie_half = bench_fixed_parts(0.5);
    g_tie_eighth = bench_fixed_parts(0.125);
    g_tie_pi = bench_fixed_parts(3.14159265358979);

    unsigned live_wrong = 0u;
    unsigned even_wrong = 0u;
    unsigned copy_wrong = 0u;

    for (unsigned index = 0; index < (EMBED_SIZEOF(BENCH_TIES) / EMBED_SIZEOF(BENCH_TIES[0])); index++)
    {
        const BenchFixedParts parts = bench_fixed_parts(BENCH_TIES[index].value);
        const embed_u8 decimals = BENCH_TIES[index].decimals;
        const embed_word parity = (decimals == 0u) ? (embed_word)(parts.int_part & 1u) : 0u;
        const embed_u64 live = bench_fixed_frac(parts, decimals);
        const embed_u64 local_even = bench_local_frac(parts, decimals, parity, 0);
        const embed_u64 local_up = bench_local_frac(parts, decimals, 0u, 1);
        const embed_u64 half_up = BENCH_TIES[index].half_up;

        live_wrong += ((embed_u64)live != half_up) ? 1u : 0u;
        even_wrong += (local_even != half_up) ? 1u : 0u;
        copy_wrong += (local_up != (embed_u64)live) ? 1u : 0u;

        DBENCH_PRINTF("DB tie %-8.4f d=%u  live=%llu even=%llu up=%llu  half_up=%llu\n", BENCH_TIES[index].value,
                      (unsigned)decimals, (unsigned long long)live, (unsigned long long)local_even,
                      (unsigned long long)local_up, (unsigned long long)half_up);
    }
    // live_wrong is the shipped entry against the rule. even_wrong is the rule it replaced, retained as
    // the local copy so the two stay comparable. copy_disagrees is the up copy against the shipped
    // entry, and that leaves the cost rows below a comparison of the same two functions.
    DBENCH_PRINTF("DB round_check     live_wrong=%u even_wrong=%u copy_disagrees=%u\n", live_wrong, even_wrong,
                  copy_wrong);
}

void dbench_run(void)
{
    static const embed_u32 vals[] = {7u, 314u, 65535u, 4294967295u};
    static const unsigned wid[] = {1u, 3u, 5u, 10u};

    for (;;)
    {
        DBENCH_BANNER("verba itoa emitters and digit counters");

        printf("DB copy_check      disagreements=%u\n", (unsigned)copy_is_correct());
        printf("DB cut_check       disagreements=%u\n", (unsigned)cut_is_correct());
        g_pow_lo_only = 0u;
        printf("DB pow_check       hi_or_exp=%u lo_only=%u\n", (unsigned)pow_is_correct(), (unsigned)g_pow_lo_only);
        bench_round_report();

        for (unsigned vi = 0; vi < (EMBED_SIZEOF(vals) / EMBED_SIZEOF(vals[0])); vi++)
        {
            const embed_u32 v = vals[vi];
            const unsigned d = wid[vi];
            const embed_u32 iters = 20000u;

            DBENCH_AB("count", iters, d, DBENCH_RETAIN(dc_scan(v)), DBENCH_RETAIN(dc_clz(v)));

            DBENCH_AB("pair", iters, d, (emit_one(g_out, v, d), DBENCH_RETAIN(g_out)),
                      (emit_pair(g_out, v, d), DBENCH_RETAIN(g_out)));

            DBENCH_AB("recip", iters, d, (emit_one(g_out, v, d), DBENCH_RETAIN(g_out)),
                      (emit_recip(g_out, v, d), DBENCH_RETAIN(g_out)));

            DBENCH_AB("jeaiii", iters, d, (emit_one(g_out, v, d), DBENCH_RETAIN(g_out)),
                      (emit_jeaiii(g_out, v, d), DBENCH_RETAIN(g_out)));

            DBENCH_AB("call", iters, d,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.uint, VerbaNumerusCfg, .out = g_out,
                                               .cap = EMBED_SIZEOF(g_out), .at = 0u, .val = v, .base = 10u, .min = 1u)),
                      DBENCH_RETAIN(verba_uint_flat(g_out, v)));

            DBENCH_AB("arith", iters, d, DBENCH_RETAIN(was(g_out, v)), DBENCH_RETAIN(verba_uint_flat(g_out, v)));
        }

        {
            static const embed_u64 mantissas[] = {123456ull, 1234567890ull, 12345678901234567ull,
                                                  123456789012345678ull};
            static const unsigned widths[] = {6u, 10u, 17u, 18u};

            for (unsigned which = 0; which < 4u; which++)
            {
                DBENCH_AB("digits", 20000u, widths[which],
                          (digits_descending(g_out, mantissas[which], widths[which]), DBENCH_RETAIN(g_out)),
                          (digits_split(g_out, mantissas[which], widths[which]), DBENCH_RETAIN(g_out)));
            }
        }

        {
            static const char text[] = "the quick brown fox jumps over";
            const embed_u32 iters = 5000u;

            DBENCH_AB("s:put", iters, EMBED_SIZEOF(text) - 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_textus.put, VerbaTextusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .text = text)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%s", text)));

            DBENCH_AB(
                "s:put_n", iters, EMBED_SIZEOF(text) - 1u,
                DBENCH_RETAIN(EMBED_CALL(verba_textus.put_n, VerbaTextusCfg, .out = g_wide, .cap = EMBED_SIZEOF(g_wide),
                                         .at = 0u, .text = text, .text_len = EMBED_SIZEOF(text) - 1u)),
                (memcpy(g_wide, text, EMBED_SIZEOF(text) - 1u), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:uint32", iters, 10u, DBENCH_RETAIN(uint_test_inside(g_wide, 4294967295ull)),
                      DBENCH_RETAIN(uint_test_outside(g_wide, 4294967295ull)));

            DBENCH_AB("s:uint64", iters, 20u, DBENCH_RETAIN(uint_test_inside(g_wide, 18446744073709551615ull)),
                      DBENCH_RETAIN(uint_test_outside(g_wide, 18446744073709551615ull)));

            {
                BenchCopyCtx one = {.dst = (embed_u8 *)g_wide, .src = (const embed_u8 *)text, .bytes = g_len};
                BenchCopyCtx two = {.dst = (embed_u8 *)g_wide, .src = (const embed_u8 *)text, .bytes = g_len};

                DBENCH_AB("s:words", iters, EMBED_SIZEOF(text) - 1u,
                          (one.dst = g_check_dst, one.src = g_check_src, one.bytes = g_len, copy_words_args(&one),
                           DBENCH_RETAIN(g_check_dst)),
                          (two.dst = g_check_dst + 64u, two.src = g_check_src + 64u, two.bytes = g_len,
                           copy_words_locals(&two), DBENCH_RETAIN(g_check_dst)));

                DBENCH_AB("s:counted", iters, EMBED_SIZEOF(text) - 1u,
                          (one.dst = (embed_u8 *)g_wide, one.src = (const embed_u8 *)text, one.bytes = g_len,
                           copy_words_args(&one), DBENCH_RETAIN(g_wide)),
                          (two.dst = (embed_u8 *)g_wide, two.src = (const embed_u8 *)text, two.bytes = g_len,
                           copy_words_counted(&two), DBENCH_RETAIN(g_wide)));

                DBENCH_AB("s:wordsvlibc", iters, EMBED_SIZEOF(text) - 1u,
                          (one.dst = g_check_dst, one.src = g_check_src, one.bytes = g_len, copy_words_args(&one),
                           DBENCH_RETAIN(g_check_dst)),
                          (memcpy(g_check_dst + 64u, g_check_src + 64u, g_len), DBENCH_RETAIN(g_check_dst)));

                DBENCH_AB("s:words2", iters, EMBED_SIZEOF(text) - 1u,
                          (one.dst = g_check_dst, one.src = g_check_src, one.bytes = g_len, copy_words_args(&one),
                           DBENCH_RETAIN(g_check_dst)),
                          (two.dst = g_check_dst + 64u, two.src = g_check_src + 64u, two.bytes = g_len,
                           copy_words_two(&two), DBENCH_RETAIN(g_check_dst)));
            }

            DBENCH_AB(
                "s:dispatch", iters, EMBED_SIZEOF(text) - 1u,
                (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = (const char *)g_check_src, .size = g_len),
                 DBENCH_RETAIN(g_wide)),
                (copy_read_dispatch((embed_u8 *)g_wide, g_check_src, g_len), DBENCH_RETAIN(g_wide)));

            DBENCH_AB(
                "s:overlap", iters, EMBED_SIZEOF(text) - 1u,
                (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = g_len), DBENCH_RETAIN(g_wide)),
                (copy_read_overlap((embed_u8 *)g_wide, (const embed_u8 *)text, g_len), DBENCH_RETAIN(g_wide)));

            DBENCH_AB(
                "s:fastpath", iters, EMBED_SIZEOF(text) - 1u,
                (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = g_len), DBENCH_RETAIN(g_wide)),
                (copy_read_fastpath((embed_u8 *)g_wide, (const embed_u8 *)text, g_len), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:flat", iters, EMBED_SIZEOF(text) - 1u,
                      (copy_read_flat((embed_u8 *)g_wide, (const embed_u8 *)text, g_len), DBENCH_RETAIN(g_wide)),
                      (memcpy(g_wide, text, g_len), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:copy32", iters, 32u,
                      (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = g_len_whole),
                       DBENCH_RETAIN(g_wide)),
                      (memcpy(g_wide, text, g_len_whole), DBENCH_RETAIN(g_wide)));

            DBENCH_AB(
                "s:copy_call", iters, 32u,
                (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = g_len_whole),
                 DBENCH_RETAIN(g_wide)),
                (proxim_read_flat((embed_u8 *)g_wide, (const embed_u8 *)text, g_len_whole), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:copy", iters, EMBED_SIZEOF(text) - 1u,
                      (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = EMBED_SIZEOF(text) - 1u),
                       DBENCH_RETAIN(g_wide)),
                      (memcpy(g_wide, text, EMBED_SIZEOF(text) - 1u), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:put_flat", iters, EMBED_SIZEOF(text) - 1u,
                      DBENCH_RETAIN(verba_put_n_flat(g_wide, text, EMBED_SIZEOF(text) - 1u)),
                      (memcpy(g_wide, text, EMBED_SIZEOF(text) - 1u), DBENCH_RETAIN(g_wide)));

            DBENCH_AB(
                "s:copy1", iters, 1u,
                (EMBED_CALL(proxim.read, ProximusCfg, .dst = g_wide, .at = text, .size = 1u), DBENCH_RETAIN(g_wide)),
                (memcpy(g_wide, text, 1u), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:put_n1", iters, 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_textus.put_n, VerbaTextusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .text = text, .text_len = 1u)),
                      (memcpy(g_wide, text, 1u), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:put_safe", iters, EMBED_SIZEOF(text) - 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_textus.put_n, VerbaTextusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .text = text, .text_len = g_len)),
                      DBENCH_RETAIN(libc_put_n(g_wide, EMBED_SIZEOF(g_wide), 0u, text, g_len)));

            DBENCH_AB("s:put_meas", iters, EMBED_SIZEOF(text) - 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_textus.put, VerbaTextusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .text = g_text)),
                      (memcpy(g_wide, g_text, strlen(g_text)), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:put_run", iters, EMBED_SIZEOF(text) - 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_textus.put_n, VerbaTextusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .text = text, .text_len = g_len)),
                      (memcpy(g_wide, text, g_len), DBENCH_RETAIN(g_wide)));

            DBENCH_AB("s:ch", iters, 1u,
                      DBENCH_RETAIN(EMBED_CALL(verba_littera.ch, VerbaLitteraCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .ch = 'x')),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%c", 'x')));

            DBENCH_AB("s:u32", iters, 10u,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.u32, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = 4294967295u)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%u", 4294967295u)));

            DBENCH_AB("s:u64clip", iters, 20u,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.u64_clip, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = 18446744073709551615ull,
                                               .columns = 24u)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%24llu", 18446744073709551615ull)));

            DBENCH_AB("s:u64", iters, 20u,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.u64, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = 18446744073709551615ull)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%llu", 18446744073709551615ull)));

            DBENCH_AB("s:i64", iters, 19u,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.i64, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .sval = -9223372036854775807ll)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%lld", -9223372036854775807ll)));

            DBENCH_AB("s:hex", iters, 8u,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.hex, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = 0xDEADBEEFu)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%x", 0xDEADBEEFu)));

            DBENCH_AB(
                "s:g", iters, 17u,
                DBENCH_RETAIN(EMBED_CALL(verba_fractio.g, VerbaFractioCfg, .out = g_wide, .cap = EMBED_SIZEOF(g_wide),
                                         .at = 0u, .real = 3.14159265358979, .sig = 17u)),
                DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%.*g", 17, 3.14159265358979)));

            DBENCH_AB("s:fixed", iters, 6u,
                      DBENCH_RETAIN(EMBED_CALL(verba_fractio.fixed, VerbaFractioCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .real = 3.14159265358979,
                                               .decimals = 6u)),
                      DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "%.*f", 6, 3.14159265358979)));

            DBENCH_OP(
                "f:whole", iters,
                DBENCH_RETAIN(EMBED_CALL(verba_fractio.fixed, VerbaFractioCfg, .out = g_wide,
                                         .cap = EMBED_SIZEOF(g_wide), .at = 0u, .real = g_rec_real2, .decimals = 6u)));

            DBENCH_OP("f:ip", iters,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.uint, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = g_fix_ip, .base = 10u,
                                               .min = 1u)));

            DBENCH_OP("f:frac", iters,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.uint, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = g_fix_frac, .base = 10u,
                                               .min = 6u)));

            DBENCH_OP("f:point", iters,
                      DBENCH_RETAIN(EMBED_CALL(verba_littera.ch, VerbaLitteraCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .ch = '.')));

            DBENCH_OP(
                "f:scale", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 6)));

            DBENCH_OP(
                "g:whole", iters,
                DBENCH_RETAIN(EMBED_CALL(verba_fractio.g, VerbaFractioCfg, .out = g_wide, .cap = EMBED_SIZEOF(g_wide),
                                         .at = 0u, .real = g_rec_real2, .sig = 17u)));

            DBENCH_OP("g:strip", iters, DBENCH_RETAIN((g_g_mant % 10u) == 0u));

            DBENCH_AB("g:strip_pi", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_mant, 17u)),
                      DBENCH_RETAIN(strip_pow(g_g_mant, 17u)));

            DBENCH_AB("g:strip_rnd", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_round, 17u)),
                      DBENCH_RETAIN(strip_pow(g_g_round, 17u)));

            DBENCH_AB("g:strip_one_pi", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_mant, 17u)),
                      DBENCH_RETAIN(strip_once(g_g_mant, 17u)));

            DBENCH_AB("g:strip_one_rnd", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_round, 17u)),
                      DBENCH_RETAIN(strip_once(g_g_round, 17u)));

            DBENCH_AB("g:strip_rec_pi", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_mant, 17u)),
                      DBENCH_RETAIN(strip_recip(g_g_mant, 17u)));

            DBENCH_AB("g:strip_rec_rnd", iters, 17u, DBENCH_RETAIN(strip_loop(g_g_round, 17u)),
                      DBENCH_RETAIN(strip_recip(g_g_round, 17u)));

            DBENCH_OP(
                "g:small", iters,
                DBENCH_RETAIN(EMBED_CALL(verba_fractio.g, VerbaFractioCfg, .out = g_wide, .cap = EMBED_SIZEOF(g_wide),
                                         .at = 0u, .real = g_rec_small, .sig = 17u)));

            DBENCH_OP("g:digits", iters,
                      DBENCH_RETAIN(EMBED_CALL(verba_numerus.uint, VerbaNumerusCfg, .out = g_wide,
                                               .cap = EMBED_SIZEOF(g_wide), .at = 0u, .val = g_g_mant, .base = 10u,
                                               .min = 17u)));

            DBENCH_OP("g:emit", iters, (emit20(g_wide, g_g_mant, 17u), DBENCH_RETAIN(g_wide)));

            DBENCH_OP("g:cut", iters, DBENCH_RETAIN(g_g_mant / POW10_64[8]));

            DBENCH_AB("g:cut_magic", iters, 8u, DBENCH_RETAIN(g_g_mant / POW10_64[8]),
                      DBENCH_RETAIN(cut_magic(g_g_mant)));

            DBENCH_OP(
                "f:pow_zero", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_zero, .e2 = -51, .ex = 6)));

            DBENCH_OP(
                "f:pow0", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 0)));

            DBENCH_OP(
                "f:pow1", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 1)));

            DBENCH_OP(
                "f:pow3", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 3)));

            DBENCH_OP(
                "f:pow7", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 7)));

            DBENCH_OP(
                "f:scale_neg", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = -4)));

            DBENCH_OP(
                "f:scale20", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = 20)));

            DBENCH_OP(
                "f:scale_neg13", iters,
                DBENCH_RETAIN(EMBED_CALL(muto.scale_to_u64, TransformoCfg, .mant = &g_fix_rem, .e2 = -51, .ex = -13)));

            bench_tie_load(g_tie_half, 0u);
            DBENCH_AB("f:tie0", iters, 8u, DBENCH_RETAIN(bench_tie_even()), DBENCH_RETAIN(bench_tie_up()));

            bench_tie_load(g_tie_eighth, 2u);
            DBENCH_AB("f:tie2", iters, 8u, DBENCH_RETAIN(bench_tie_even()), DBENCH_RETAIN(bench_tie_up()));

            bench_tie_load(g_tie_pi, 6u);
            DBENCH_AB("f:tie6", iters, 8u, DBENCH_RETAIN(bench_tie_even()), DBENCH_RETAIN(bench_tie_up()));

            DBENCH_AB("f:mul", iters, 8u, (bench_mul_wide(g_mul_a, g_mul_b, &g_mul_out), DBENCH_RETAIN(g_mul_out.hi)),
                      (bench_mul_narrow(g_mul_a, g_mul_b, &g_mul_out), DBENCH_RETAIN(g_mul_out.hi)));

            DBENCH_AB("f:walk20", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_walk_fixed(&g_wide_a, 20), DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_walk_exact(&g_wide_b, 20), DBENCH_RETAIN(g_wide_b.hi)));

            DBENCH_AB("f:walk40", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_walk_fixed(&g_wide_a, 40), DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_walk_exact(&g_wide_b, 40), DBENCH_RETAIN(g_wide_b.hi)));

            DBENCH_AB("f:walk0", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_walk_fixed(&g_wide_a, 0), DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_walk_early(&g_wide_b, 0), DBENCH_RETAIN(g_wide_b.hi)));

            DBENCH_AB("f:walkneg1", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_walk_fixed(&g_wide_a, -1), DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_walk_early(&g_wide_b, -1), DBENCH_RETAIN(g_wide_b.hi)));

            DBENCH_AB("f:walkneg7", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_walk_fixed(&g_wide_a, -7), DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_walk_early(&g_wide_b, -7), DBENCH_RETAIN(g_wide_b.hi)));

            DBENCH_AB("f:pow_shape", iters, 8u,
                      (g_wide_a.hi = g_mul_a, g_wide_a.lo = 0u, g_wide_a.fe2 = -51, g_wide_a.rest = 0u,
                       bench_pow_128(&g_wide_a, mmgr_pow5_up[1].hi, mmgr_pow5_up[1].lo, (embed_i32)mmgr_pow5_up[1].e2),
                       bench_pow_128(&g_wide_a, mmgr_pow5_up[2].hi, mmgr_pow5_up[2].lo, (embed_i32)mmgr_pow5_up[2].e2),
                       DBENCH_RETAIN(g_wide_a.hi)),
                      (g_wide_b.hi = g_mul_a, g_wide_b.lo = 0u, g_wide_b.fe2 = -51, g_wide_b.rest = 0u,
                       bench_pow_64(&g_wide_b, g_pow_ten), DBENCH_RETAIN(g_wide_b.hi)));
        }

        {
            const mmgr_fval fields[] = {MMGR_VSTR("id="),         MMGR_VU64(g_rec_u64), MMGR_VSTR(" x="),
                                        MMGR_VHEXW(g_rec_hex, 8), MMGR_VSTR(" f="),     MMGR_VFIXW(g_rec_real, 4)};

            DBENCH_AB(
                "s:record", 2000u, 34u,
                DBENCH_RETAIN(EMBED_CALL(numer.emit, NumerosCfg, .out = g_wide, .cap = EMBED_SIZEOF(g_wide),
                                         .vals = fields, .nvals = EMBED_SIZEOF(fields) / EMBED_SIZEOF(fields[0]))),
                DBENCH_RETAIN(snprintf(g_wide, EMBED_SIZEOF(g_wide), "id=%llu x=%08lx f=%.4f",
                                       (unsigned long long)g_rec_u64, (unsigned long)g_rec_hex, g_rec_real)));
        }

        {
            const embed_u32 iters = 5000u;

            for (unsigned which = 0; which < 3u; which++)
            {
                static const embed_word runs[] = {2u, 6u, 18u};

                g_zero_n = runs[which];

                DBENCH_AB("s:z_fill", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_one_test(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_test", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_one_test_noopt(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_memor", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_memor_set(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_hybrid", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_hybrid(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_built", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_built(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_proxim", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_proxim(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_align", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_aligned_fill(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));

                DBENCH_AB("s:z_plain", iters, (unsigned)runs[which],
                          DBENCH_RETAIN(zeros_per_byte(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)),
                          DBENCH_RETAIN(zeros_plain(g_wide, EMBED_SIZEOF(g_wide), 0u, g_zero_n)));
            }

            {
                static const char positioned[24] = "31415926535897932384";

                DBENCH_AB("s:d_point", iters, 17u,
                          DBENCH_RETAIN(digits_per_char(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 17u, 1u)),
                          DBENCH_RETAIN(digits_one_test(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 17u, 1u)));

                DBENCH_AB("s:d_plain", iters, 6u,
                          DBENCH_RETAIN(digits_per_char(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 6u, 0u)),
                          DBENCH_RETAIN(digits_one_test(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 6u, 0u)));

                DBENCH_AB("s:d_runs", iters, 17u,
                          DBENCH_RETAIN(digits_one_test(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 17u, 1u)),
                          DBENCH_RETAIN(digits_two_runs(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 17u, 1u)));

                DBENCH_AB("s:d_runs6", iters, 6u,
                          DBENCH_RETAIN(digits_one_test(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 6u, 0u)),
                          DBENCH_RETAIN(digits_two_runs(g_wide, EMBED_SIZEOF(g_wide), 0u, positioned, 6u, 0u)));

                DBENCH_AB("s:d_ip_exp", iters, 17u,
                          DBENCH_RETAIN(digits_scratch(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 1u)),
                          DBENCH_RETAIN(digits_inplace(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 1u)));

                DBENCH_AB("s:d_ip_mid", iters, 17u,
                          DBENCH_RETAIN(digits_scratch(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 9u)),
                          DBENCH_RETAIN(digits_inplace(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 9u)));

                DBENCH_AB("s:d_ip_none", iters, 17u,
                          DBENCH_RETAIN(digits_scratch(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 0u)),
                          DBENCH_RETAIN(digits_inplace(g_wide, EMBED_SIZEOF(g_wide), 0u, g_g_mant, 17u, 0u)));
            }

            DBENCH_AB("s:sign", iters, 8u,
                      DBENCH_RETAIN(EMBED_CALL(fract.sign, FractioCfg, .bits = (embed_u64)g_rec_bits)),
                      DBENCH_RETAIN(signbit(g_rec_real) ? 1 : 0));

            DBENCH_AB("s:exp", iters, 8u,
                      DBENCH_RETAIN(EMBED_CALL(fract.exp, FractioCfg, .bits = (embed_u64)g_rec_bits)),
                      DBENCH_RETAIN(frexp_exponent(g_rec_real)));

            DBENCH_AB("s:to_bits", iters, 8u, DBENCH_RETAIN(EMBED_CALL(fract.to_bits, FractioCfg, .val = g_rec_real)),
                      DBENCH_RETAIN(bits_via_memcpy(g_rec_real)));
        }

        DBENCH_OP("floor_loop", 20000u, DBENCH_RETAIN(g_out));

        DBENCH_DONE();
    }
}

DBENCH_MAIN("verba")
