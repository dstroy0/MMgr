#include "unity.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "endian/endian.h"
#include "memoria_operor/memoria_operor.h"
#include "octetus_introitus_exitus/octetus_introitus_exitus.h"
#include "spatium/spatium.h"

static embed_u64 store[4];
static embed_u8 *mem;

void setUp(void)
{
    for (unsigned i = 0; i < EMBED_SIZEOF(store) / EMBED_SIZEOF(store[0]); i++)
    {
        store[i] = 0u;
    }
    mem = (embed_u8 *)store;
}

void tearDown(void)
{
}

void test_a_byte_written_is_the_byte_read(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));
    embed_u64 got = 0;

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0xA5u, .bytes = (embed_word)1);
    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0x5Au, .bytes = (embed_word)1);

    TEST_ASSERT_EQUAL_UINT8(0xA5u, mem[0]);
    TEST_ASSERT_EQUAL_UINT8(0x5Au, mem[1]);
    TEST_ASSERT_EQUAL_UINT(2u, w.pos);
    TEST_ASSERT_TRUE(EMBED_CALL(spat.ok, SpatiumCfg, .span = w));

    mmgr_cspan r = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = mem, .cap = EMBED_SIZEOF(store));

    TEST_ASSERT_TRUE(EMBED_CALL(byteio.take_be, OctetusCfg, .read_span = &r, .out = &got, .bytes = (embed_word)1));
    TEST_ASSERT_EQUAL_HEX64(0xA5ull, got);
    TEST_ASSERT_TRUE(EMBED_CALL(byteio.take_be, OctetusCfg, .read_span = &r, .out = &got, .bytes = (embed_word)1));
    TEST_ASSERT_EQUAL_HEX64(0x5Aull, got);
}

void test_big_endian_fields_round_trip_at_every_width(void)
{
    static const struct
    {
        embed_u64 v;
        embed_word n;
    } cases[] = {
        {0x00u, 1u},
        {0xFFu, 1u},
        {0x1234u, 2u},
        {0xFFFFu, 2u},
        {0x123456u, 3u},
        {0x12345678u, 4u},
        {0xFFFFFFFFu, 4u},
        {0x123456789Au, 5u},
        {0x123456789ABCu, 6u},
        {0x123456789ABCDEu, 7u},
        {0x123456789ABCDEF0ull, 8u},
    };

    for (unsigned i = 0; i < EMBED_SIZEOF(cases) / EMBED_SIZEOF(cases[0]); i++)
    {
        setUp();

        mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));
        mmgr_cspan r = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = mem, .cap = EMBED_SIZEOF(store));
        embed_u64 got = 0;

        EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = cases[i].v, .bytes = cases[i].n);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(cases[i].n, w.pos, "the cursor moved by what was written");

        TEST_ASSERT_TRUE(EMBED_CALL(byteio.take_be, OctetusCfg, .read_span = &r, .out = &got, .bytes = cases[i].n));
        TEST_ASSERT_EQUAL_HEX64_MESSAGE(cases[i].v, got, "a field read back must be the field written");
        TEST_ASSERT_EQUAL_UINT(cases[i].n, r.pos);
    }
}

void test_the_writer_puts_the_high_byte_first(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0x11223344u, .bytes = (embed_word)4);

    TEST_ASSERT_EQUAL_UINT8(0x11u, mem[0]);
    TEST_ASSERT_EQUAL_UINT8(0x22u, mem[1]);
    TEST_ASSERT_EQUAL_UINT8(0x33u, mem[2]);
    TEST_ASSERT_EQUAL_UINT8(0x44u, mem[3]);
}

void test_an_odd_width_writes_only_its_own_bytes(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    mem[3] = 0xEEu;
    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0x112233u, .bytes = (embed_word)3);

    TEST_ASSERT_EQUAL_UINT8(0x11u, mem[0]);
    TEST_ASSERT_EQUAL_UINT8(0x22u, mem[1]);
    TEST_ASSERT_EQUAL_UINT8(0x33u, mem[2]);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xEEu, mem[3], "the byte past a three byte field was not touched");
}

void test_endian_entries_agree_with_the_wire_writer(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));
    embed_u8 viaendian[8];

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0xDEADBEEFu, .bytes = (embed_word)4);
    EMBED_CALL(magna_extremitas.wr, EndianCfg, viaendian, 0, 0xDEADBEEFu, MMGR_ENDIAN_32);

    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = mem, .other = viaendian, .bytes = (embed_word)4),
        "two ways of writing the same field must produce the same bytes");
    TEST_ASSERT_EQUAL_HEX32(0xDEADBEEFu,
                            (embed_u32)EMBED_CALL(magna_extremitas.rd, EndianCfg, 0, mem, 0, MMGR_ENDIAN_32));
}

void test_a_field_past_the_end_latches_rather_than_writing(void)
{
#if MMGR_DEBUG_CHECKS
    TEST_IGNORE_MESSAGE("an append past the end traps under checks; the latch is the shipping path");
#else
    embed_u8 small[4] = {0u, 0u, 0u, 0u};
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = small, .cap = EMBED_SIZEOF(small));

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)0x1122334455667788ull,
               .bytes = (embed_word)8);

    TEST_ASSERT_TRUE_MESSAGE(w.overflow, "eight bytes into four must latch");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, small[0], "and must not have written anything");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(8u, w.pos, "while still counting what it would have needed");
#endif
}

void test_a_field_past_the_end_of_a_read_leaves_the_cursor(void)
{
    embed_u8 small[4] = {1u, 2u, 3u, 4u};
    mmgr_cspan r = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = small, .cap = EMBED_SIZEOF(small));
    embed_u64 got = 0xFFu;

    TEST_ASSERT_FALSE(EMBED_CALL(byteio.take_be, OctetusCfg, .read_span = &r, .out = &got, .bytes = (embed_word)8));
    TEST_ASSERT_TRUE(r.err);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, r.pos, "a failed read does not move the cursor");
    TEST_ASSERT_EQUAL_HEX64_MESSAGE(0xFFull, got, "and does not touch the output");
}

void test_a_run_of_bytes_appends_as_it_is(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)5u, .bytes = (embed_word)4);
    EMBED_CALL(byteio.raw, OctetusCfg, .write_span = &w, .src = (const embed_u8 *)"hello", .bytes = (embed_word)5);

    TEST_ASSERT_EQUAL_UINT(9u, w.pos);
    TEST_ASSERT_TRUE(EMBED_CALL(spat.ok, SpatiumCfg, .span = w));
    TEST_ASSERT_EQUAL_INT(0,
                          EMBED_CALL(memor.cmp, MemoriaCfg, .src = mem + 4, .other = "hello", .bytes = (embed_word)5));
}

void test_a_single_byte_append_counts_the_cursor(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    EMBED_CALL(byteio.put, OctetusCfg, .write_span = &w, .byte = 0x7Fu);
    EMBED_CALL(byteio.put, OctetusCfg, .write_span = &w, .byte = 0x80u);

    TEST_ASSERT_EQUAL_UINT8(0x7Fu, mem[0]);
    TEST_ASSERT_EQUAL_UINT8(0x80u, mem[1]);
    TEST_ASSERT_EQUAL_UINT(2u, w.pos);
}

void test_a_length_prefixed_string_round_trips(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)5u, .bytes = (embed_word)4);
    EMBED_CALL(byteio.raw, OctetusCfg, .write_span = &w, .src = (const embed_u8 *)"hello", .bytes = (embed_word)5);

    mmgr_cspan r = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = mem, .cap = 9u);
    const embed_u8 *s = EMBED_NULL;
    embed_word slen = 0;

    TEST_ASSERT_TRUE(EMBED_CALL(byteio.rd_str, OctetusCfg, .read_span = &r, .blob = &s, .blob_bytes = &slen));
    TEST_ASSERT_EQUAL_UINT(5u, slen);
    TEST_ASSERT_EQUAL_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = s, .other = "hello", .bytes = (embed_word)5));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(9u, (embed_word)(s - mem) + slen,
                                   "the address passed back is the position: base plus offset, plus the run");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(9u, r.pos, "the cursor moved past the length and its run together");
}

void test_a_length_prefix_promising_more_than_is_there_is_refused(void)
{
    mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = mem, .cap = EMBED_SIZEOF(store));

    EMBED_CALL(byteio.put_be, OctetusCfg, .write_span = &w, .value = (embed_u64)99u, .bytes = (embed_word)4);

    mmgr_cspan r = EMBED_CALL(spat.cfrom, SpatiumCfg, .cbuf = mem, .cap = 8u);
    const embed_u8 *s = (const embed_u8 *)"untouched";
    embed_word slen = 123u;

    TEST_ASSERT_FALSE(EMBED_CALL(byteio.rd_str, OctetusCfg, .read_span = &r, .blob = &s, .blob_bytes = &slen));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, r.pos, "the cursor went back to where it started");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(123u, slen, "and nothing was written through the outputs");
}

void test_an_integer_right_aligns_into_a_fixed_field(void)
{
    static const embed_u8 narrow[3] = {0x00u, 0x12u, 0x34u};
    embed_u8 field[8];
    mmgr_span f = EMBED_CALL(spat.from, SpatiumCfg, .buf = field, .cap = EMBED_SIZEOF(field));

    TEST_ASSERT_TRUE(
        EMBED_CALL(byteio.mpint_fixed, OctetusCfg, .write_span = &f, .src = narrow, .bytes = (embed_word)3));

    for (unsigned i = 0; i < 6u; i++)
    {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0u, field[i], "the front of the field is zero filled");
    }
    TEST_ASSERT_EQUAL_UINT8(0x12u, field[6]);
    TEST_ASSERT_EQUAL_UINT8(0x34u, field[7]);
}

void test_an_integer_wider_than_its_field_is_refused(void)
{
    static const embed_u8 wide[4] = {0x11u, 0x22u, 0x33u, 0x44u};
    embed_u8 field[2] = {0xAAu, 0xBBu};
    mmgr_span f = EMBED_CALL(spat.from, SpatiumCfg, .buf = field, .cap = EMBED_SIZEOF(field));

    TEST_ASSERT_FALSE(
        EMBED_CALL(byteio.mpint_fixed, OctetusCfg, .write_span = &f, .src = wide, .bytes = (embed_word)4));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xAAu, field[0], "a refused integer writes nothing");
    TEST_ASSERT_EQUAL_UINT8(0xBBu, field[1]);
}

void test_raw_bytes_survive_an_unaligned_start(void)
{
    for (unsigned skew = 0; skew < 8u; skew++)
    {
        embed_u8 buf[64];
        mmgr_span w = EMBED_CALL(spat.from, SpatiumCfg, .buf = buf + skew, .cap = 16u);

        EMBED_CALL(byteio.raw, OctetusCfg, .write_span = &w, .src = (const embed_u8 *)"0123456789abcdef",
                   .bytes = (embed_word)16);

        TEST_ASSERT_EQUAL_INT_MESSAGE(
            0,
            EMBED_CALL(memor.cmp, MemoriaCfg, .src = buf + skew, .other = "0123456789abcdef", .bytes = (embed_word)16),
            "a bulk write must survive whatever alignment it starts at");
    }
}
