#include "unity.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "verbum_scrutor/verbum_scrutor.h"

#include <stdio.h>
#include <string.h>

enum
{
    MAXLEN = 300,
    ROOM = MAXLEN + 64
};

static char pool_a[ROOM];
static char pool_b[ROOM];

void setUp(void)
{
}

void tearDown(void)
{
}

static embed_word ref_len(const char *s, embed_word cap)
{
    embed_word n = 0;
    while (n < cap && s[n] != '\0')
    {
        n++;
    }
    return n;
}

static const char *ref_chr(const char *s, embed_word cap, unsigned char c)
{
    for (embed_word i = 0; i < cap; i++)
    {
        if ((unsigned char)s[i] == c)
        {
            return s + i;
        }
        if (s[i] == '\0')
        {
            return EMBED_NULL;
        }
    }
    return EMBED_NULL;
}

static unsigned char fold(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c | 0x20u) : c;
}

static embed_word ref_diff(const char *a, const char *b, embed_word cap, int ci)
{
    for (embed_word i = 0; i < cap; i++)
    {
        const unsigned char x = (unsigned char)a[i];
        const unsigned char y = (unsigned char)b[i];

        if (ci ? (fold(x) != fold(y)) : (x != y))
        {
            return i;
        }
    }
    return cap;
}

static const char *ref_find(const char *hay, embed_word cap, const char *needle, embed_word nlen, int ci)
{
    if (nlen == 0u)
    {
        return hay;
    }
    if (nlen > cap)
    {
        return EMBED_NULL;
    }
    for (embed_word k = 0; k + nlen <= cap; k++)
    {
        if (hay[k] == '\0')
        {
            return EMBED_NULL;
        }
        embed_word i = 0;
        while (i < nlen)
        {
            const unsigned char h = (unsigned char)hay[k + i];
            const unsigned char n = (unsigned char)needle[i];

            if (h == 0u || (ci ? (fold(h) != fold(n)) : (h != n)))
            {
                break;
            }
            i++;
        }
        if (i == nlen)
        {
            return hay + k;
        }
    }
    return EMBED_NULL;
}

static embed_u64 seed = 0x243F6A8885A308D3ull;

static embed_u64 rnd(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
}

static void fill(char *p, embed_word len, unsigned which)
{
    static const char *sets[] = {"ab", "abc", "aA", "eE", "abcdefghijklmnop", "\x01\x7f\x80\xff"};
    const char *set = sets[which % 6u];
    const embed_word n = strlen(set);

    for (embed_word i = 0; i < len; i++)
    {
        p[i] = set[rnd() % n];
    }
    p[len] = '\0';
}

static embed_word nth_len(unsigned i)
{
    static const embed_word big[] = {63, 64, 65, 127, 128, 129, 255, 256, 257, 299};
    return (i < 48u) ? i : big[(i - 48u) % 10u];
}
#define LENS 58u

void test_the_answer_does_not_depend_on_where_the_buffer_starts(void)
{
    static const embed_word lens[] = {1, 7, 8, 9, 15, 16, 17, 31, 32, 33, 64, 65};

    for (unsigned li = 0; li < EMBED_SIZEOF(lens) / EMBED_SIZEOF(lens[0]); li++)
    {
        const embed_word len = lens[li];
        embed_word first_len = 0;
        embed_i64 first_chr = 0;
        embed_i64 first_find = 0;

        for (unsigned a = 0; a < 2u * MMGR_SWAR_BYTES; a++)
        {
            char *p = pool_a + a;

            seed = 0x9E3779B97F4A7C15ull + len;
            fill(p, len, 4u);
            if (len >= 3u)
            {
                memcpy(p + len - 3u, "xyz", 3u);
            }

            const embed_word l = EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = p, .cap = len + 1u);
            const char *c = EMBED_CALL(cellul.chr, CatenaFinitaCfg, .src = p, .cap = len + 1u, .byte = (embed_u8)'z');
            const char *f = EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = p, .cap = len, .other = "xyz",
                                       .other_cap = 3u, .ci = EMBED_FALSE);

            const embed_i64 co = c ? c - p : -1;
            const embed_i64 fo = f ? f - p : -1;

            if (a == 0u)
            {
                first_len = l;
                first_chr = co;
                first_find = fo;
            }
            else
            {
                char msg[112];
                (void)snprintf(msg, EMBED_SIZEOF(msg), "length %zu answered differently at offset %u",
                               (embed_address)len, a);
                TEST_ASSERT_EQUAL_UINT_MESSAGE(first_len, l, msg);
                TEST_ASSERT_EQUAL_INT_MESSAGE((int)first_chr, (int)co, msg);
                TEST_ASSERT_EQUAL_INT_MESSAGE((int)first_find, (int)fo, msg);
            }
        }
    }
}

void test_len_matches_the_reference_at_every_length(void)
{
    for (unsigned li = 0; li < LENS; li++)
    {
        const embed_word len = nth_len(li);
        fill(pool_a, len, li);

        const embed_word cap = len + 1u;
        char msg[80];
        (void)snprintf(msg, EMBED_SIZEOF(msg), "len at length %zu", (embed_address)len);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(ref_len(pool_a, cap),
                                       EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = pool_a, .cap = cap), msg);
    }
}

void test_len_stops_at_the_cap_at_every_length(void)
{
    memset(pool_a, 'x', MAXLEN);
    pool_a[MAXLEN] = '\0';

    for (embed_word cap = 0; cap <= 72u; cap++)
    {
        char msg[80];
        (void)snprintf(msg, EMBED_SIZEOF(msg), "len with cap %zu", (embed_address)cap);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(cap, EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = pool_a, .cap = cap), msg);
    }
}

void test_chr_matches_the_reference_at_every_length(void)
{
    for (unsigned li = 0; li < LENS; li++)
    {
        const embed_word len = nth_len(li);
        fill(pool_a, len, li);

        static const unsigned char wanted[] = {'a', 'z', 'b'};
        for (unsigned w = 0; w < 3u; w++)
        {
            const embed_word cap = len + 1u;
            char msg[96];
            (void)snprintf(msg, EMBED_SIZEOF(msg), "chr 0x%02x at length %zu", wanted[w], (embed_address)len);
            TEST_ASSERT_EQUAL_PTR_MESSAGE(
                ref_chr(pool_a, cap, wanted[w]),
                EMBED_CALL(cellul.chr, CatenaFinitaCfg, .src = pool_a, .cap = cap, .byte = wanted[w]), msg);
        }
    }
}

void test_diff_matches_the_reference_at_every_length(void)
{
    for (unsigned li = 0; li < LENS; li++)
    {
        const embed_word len = nth_len(li);
        fill(pool_a, len, li);
        memcpy(pool_b, pool_a, len + 1u);
        if (len > 0u && (li & 1u) != 0u)
        {
            pool_b[rnd() % len] ^= 0x20u;
        }

        for (int ci = 0; ci <= 1; ci++)
        {
            char msg[96];
            (void)snprintf(msg, EMBED_SIZEOF(msg), "diff at length %zu ci %d", (embed_address)len, ci);
            TEST_ASSERT_EQUAL_UINT_MESSAGE(ref_diff(pool_a, pool_b, len, ci),
                                           EMBED_CALL(cellul.diff, CatenaFinitaCfg, .src = pool_a, .other = pool_b,
                                                      .cap = len, .ci = ci ? EMBED_TRUE : EMBED_FALSE),
                                           msg);
        }
    }
}

void test_find_matches_the_reference_at_every_needle_and_hay_length(void)
{
    for (embed_word nlen = 1u; nlen <= 2u * MMGR_SWAR_BYTES; nlen++)
    {
        for (unsigned li = 4u; li < 32u; li++)
        {
            const embed_word hlen = nth_len(li);
            if (nlen > hlen)
            {
                continue;
            }
            fill(pool_a, hlen, li);
            fill(pool_b, nlen, li + 3u);

            if ((li & 1u) != 0u)
            {
                memcpy(pool_a + (rnd() % (hlen - nlen + 1u)), pool_b, nlen);
            }

            for (int ci = 0; ci <= 1; ci++)
            {
                const embed_bool f = ci ? EMBED_TRUE : EMBED_FALSE;
                char msg[112];
                (void)snprintf(msg, EMBED_SIZEOF(msg), "find hay %zu needle %zu ci %d", (embed_address)hlen,
                               (embed_address)nlen, ci);
                TEST_ASSERT_EQUAL_PTR_MESSAGE(ref_find(pool_a, hlen, pool_b, nlen, ci),
                                              EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = pool_a, .cap = hlen,
                                                         .other = pool_b, .other_cap = nlen, .ci = f),
                                              msg);
            }
        }
    }
}

void test_find_matches_the_reference_with_the_match_at_every_position(void)
{
    const embed_word hlen = 96u;
    const embed_word nlen = 5u;

    for (embed_word at = 0; at + nlen <= hlen; at++)
    {
        memset(pool_a, '.', hlen);
        pool_a[hlen] = '\0';
        memcpy(pool_b, "xyzzy", nlen + 1u);
        memcpy(pool_a + at, pool_b, nlen);

        char msg[80];
        (void)snprintf(msg, EMBED_SIZEOF(msg), "find with the match at %zu", (embed_address)at);
        TEST_ASSERT_EQUAL_PTR_MESSAGE(ref_find(pool_a, hlen, pool_b, nlen, 0),
                                      EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = pool_a, .cap = hlen,
                                                 .other = pool_b, .other_cap = nlen, .ci = EMBED_FALSE),
                                      msg);
    }
}
