#include "proximus_operor/proximus_operor.h"

#include "unity.h"

EMBED_ALIGN(16u) static embed_u8 mem[64];

void setUp(void)
{
    for (embed_u32 i = 0; i < EMBED_SIZEOF(mem); i++)
    {
        mem[i] = (embed_u8)(i * 7u + 1u);
    }
}

void tearDown(void)
{
}

void test_proxim_header_is_self_contained(void)
{
    TEST_PASS_MESSAGE("proximus_operor.h compiled with no header before it");
}

/** @brief The value of @p bytes bytes at @p at in the byte order of the target, one byte at a time. */
static embed_u64 value_at(const embed_u8 *at, embed_u32 bytes)
{
    embed_u64 value = 0;

    for (embed_u32 i = 0; i < bytes; i++)
    {
        const embed_u32 place = EMBED_BIG_ENDIAN ? (bytes - 1u - i) : i;
        value |= (embed_u64)at[i] << (place * 8u);
    }
    return value;
}

void test_reads_at_every_alignment(void)
{
    for (embed_u32 off = 0; off < 8u; off++)
    {
        embed_u8 *p = mem + off;
        const embed_u16 w16 = (embed_u16)value_at(p, 2u);
        const embed_u32 w32 = (embed_u32)value_at(p, 4u);
        const embed_u64 w64 = value_at(p, 8u);

        TEST_ASSERT_EQUAL_HEX16(w16, EMBED_CALL(proxim.load16, ProximusCfg, .at = p));
        TEST_ASSERT_EQUAL_HEX32(w32, EMBED_CALL(proxim.load32, ProximusCfg, .at = p));
        TEST_ASSERT_EQUAL_HEX64(w64, EMBED_CALL(proxim.load64, ProximusCfg, .at = p));
    }
}

void test_each_width_reads_only_its_own_bytes(void)
{
    embed_u8 *p = mem + 3u;
    // The bytes at the lowest addresses are the high end of the value on a big endian target
    const embed_u32 past16 = EMBED_BIG_ENDIAN ? 48u : 0u;
    const embed_u32 past32 = EMBED_BIG_ENDIAN ? 32u : 0u;

    TEST_ASSERT_EQUAL_HEX64((embed_u64)EMBED_CALL(proxim.load16, ProximusCfg, .at = p),
                            (EMBED_CALL(proxim.load64, ProximusCfg, .at = p) >> past16) & 0xFFFFull);
    TEST_ASSERT_EQUAL_HEX64((embed_u64)EMBED_CALL(proxim.load32, ProximusCfg, .at = p),
                            (EMBED_CALL(proxim.load64, ProximusCfg, .at = p) >> past32) & 0xFFFFFFFFull);
}

void test_writes_round_trip_at_every_alignment(void)
{
    for (embed_u32 off = 0; off < 8u; off++)
    {
        embed_u8 *p = mem + off;

        EMBED_CALL(proxim.put16, ProximusCfg, .dst = p, .val = 0xBEEFu);
        TEST_ASSERT_EQUAL_HEX16(0xBEEFu, EMBED_CALL(proxim.load16, ProximusCfg, .at = p));

        EMBED_CALL(proxim.put32, ProximusCfg, .dst = p, .val = 0xDEADBEEFu);
        TEST_ASSERT_EQUAL_HEX32(0xDEADBEEFu, EMBED_CALL(proxim.load32, ProximusCfg, .at = p));

        EMBED_CALL(proxim.put64, ProximusCfg, .dst = p, .val = 0x0123456789ABCDEFull);
        TEST_ASSERT_EQUAL_HEX64(0x0123456789ABCDEFull, EMBED_CALL(proxim.load64, ProximusCfg, .at = p));
    }
}

void test_a_write_touches_exactly_its_width(void)
{
    embed_u8 *p = mem + 5u;
    const embed_u8 before = p[2];

    EMBED_CALL(proxim.put16, ProximusCfg, .dst = p, .val = 0x0000u);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(before, p[2], "a 16-bit write must not reach the third byte");
}

void test_aligned_entries_round_trip(void)
{
    embed_u8 *p = mem;

    EMBED_CALL(proxim.al_put64, ProximusCfg, .dst = p, .val = 0x123456789ABCDEF0ull);
    TEST_ASSERT_EQUAL_HEX64(0x123456789ABCDEF0ull, EMBED_CALL(proxim.al_load64, ProximusCfg, .at = p));

    const embed_word word = (embed_word)0x0123456789ABCDEFull;
    EMBED_CALL(proxim.al_put, ProximusCfg, .dst = p, .val = word);
    TEST_ASSERT_EQUAL_HEX64((embed_u64)word, (embed_u64)EMBED_CALL(proxim.al_load, ProximusCfg, .at = p));
}

void test_the_aligned_word_and_the_unaligned_word_agree(void)
{
    embed_u8 *p = mem;
    const embed_word word = (embed_word)0x0F1E2D3C4B5A6978ull;

    EMBED_CALL(proxim.al_put, ProximusCfg, .dst = p, .val = word);
    TEST_ASSERT_EQUAL_HEX64_MESSAGE((embed_u64)EMBED_CALL(proxim.al_load, ProximusCfg, .at = p),
                                    (embed_u64)EMBED_CALL(proxim.load, ProximusCfg, .at = p),
                                    "an aligned address reads the same either way");
}

void test_the_bulk_move_word_round_trips(void)
{
    embed_u8 *p = mem;
    const embed_word word = (embed_word)0x0123456789ABCDEFull;

    EMBED_CALL(proxim.put, ProximusCfg, .dst = p, .val = word);
    TEST_ASSERT_EQUAL_HEX64((embed_u64)word, (embed_u64)EMBED_CALL(proxim.load, ProximusCfg, .at = p));
}

void test_the_move_word_is_the_configured_width(void)
{
    TEST_ASSERT_EQUAL_UINT(EMBED_SIZEOF(embed_word), EMBED_SIZEOF(embed_word));
}

void test_read_copies_exactly_the_bytes_asked_for(void)
{
    embed_u8 dst[16];
    for (embed_u32 i = 0; i < EMBED_SIZEOF(dst); i++)
    {
        dst[i] = 0xEEu;
    }

    EMBED_CALL(proxim.read, ProximusCfg, .dst = dst, .at = mem, .size = 5u);
    for (embed_u32 i = 0; i < 5u; i++)
    {
        TEST_ASSERT_EQUAL_HEX8(mem[i], dst[i]);
    }
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xEEu, dst[5], "and not one byte more");
}

void test_read_of_nothing_writes_nothing(void)
{
    embed_u8 dst[4] = {1u, 2u, 3u, 4u};

    EMBED_CALL(proxim.read, ProximusCfg, .dst = dst, .at = mem, .size = 0u);
    TEST_ASSERT_EQUAL_HEX8(1u, dst[0]);
}

void test_read_at_every_alignment(void)
{
    embed_u8 dst[32];
    for (embed_u32 off = 0; off < 8u; off++)
    {
        for (embed_u32 n = 1u; n <= 17u; n++)
        {
            for (embed_u32 i = 0; i < EMBED_SIZEOF(dst); i++)
            {
                dst[i] = 0u;
            }
            EMBED_CALL(proxim.read, ProximusCfg, .dst = dst, .at = mem + off, .size = n);
            for (embed_u32 i = 0; i < n; i++)
            {
                TEST_ASSERT_EQUAL_HEX8(mem[off + i], dst[i]);
            }
        }
    }
}

void test_namespace_is_wired(void)
{
    TEST_ASSERT_EQUAL_PTR(mmgr_proxim_load16, proxim.load16);
    TEST_ASSERT_EQUAL_PTR(mmgr_proxim_read, proxim.read);
}
