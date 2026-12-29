/*
 * MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file test_mmgr_string_shim_symbols.c
 * @brief memset, memcpy, memmove and memcmp of src/config/mmgr_string_shim.c, at each count that takes another path.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-23
 *
 * @note The suite calls each definition by EMBED_WEAK_NAME. Under gcc and clang that is the name itself, which the
 *       shim's target gives the link before the C library. Under MSVC it is the name with _default after it, the body
 *       of the shim, which a C runtime in the link does not hide.
 * @note The counts run from 0 past two lanes, four words and the odd bytes, and so each loop of each backend runs,
 *       and the straight tail stores each count of odd bytes.
 * @note A guard byte on each side of each region holds its value, and so a write past either end fails a case.
 */
#include "mmgr.h"

#include "embed_lane.h"
#include "unity.h"

#define COUNT_MAX ((2u * EMBED_LANE_BYTES) + (4u * EMBED_SIZEOF(embed_word)) + EMBED_SIZEOF(embed_word) + 3u)
#define GUARD_BYTE 0xA5u
#define SHIFT_MAX 9u
#define ROOM (COUNT_MAX + (2u * EMBED_LANE_BYTES) + SHIFT_MAX)

void *EMBED_WEAK_NAME(memset)(void *dest, int value, embed_address bytes);
void *EMBED_WEAK_NAME(memcpy)(void *dest, const void *source, embed_address bytes);
void *EMBED_WEAK_NAME(memmove)(void *dest, const void *source, embed_address bytes);
int EMBED_WEAK_NAME(memcmp)(const void *left, const void *right, embed_address bytes);
embed_address EMBED_WEAK_NAME(strlen)(const char *text);
embed_address EMBED_WEAK_NAME(strnlen)(const char *text, embed_address limit);
int EMBED_WEAK_NAME(strcmp)(const char *left, const char *right);
int EMBED_WEAK_NAME(strncmp)(const char *left, const char *right, embed_address limit);
char *EMBED_WEAK_NAME(strchr)(const char *text, int value);
char *EMBED_WEAK_NAME(strncpy)(char *dest, const char *source, embed_address limit);
embed_address EMBED_WEAK_NAME(strlcpy)(char *dest, const char *source, embed_address limit);
char *EMBED_WEAK_NAME(strcat)(char *dest, const char *source);
char *EMBED_WEAK_NAME(strcpy)(char *dest, const char *source);
char *EMBED_WEAK_NAME(strrchr)(const char *text, int value);
char *EMBED_WEAK_NAME(strstr)(const char *haystack, const char *needle);
void EMBED_WEAK_NAME(bzero)(void *dest, embed_address bytes);
void *EMBED_WEAK_NAME(memchr)(const void *region, int value, embed_address bytes);
embed_address EMBED_WEAK_NAME(strspn)(const char *text, const char *set);
embed_address EMBED_WEAK_NAME(strcspn)(const char *text, const char *set);
embed_address EMBED_WEAK_NAME(strlcat)(char *dest, const char *source, embed_address limit);
char *EMBED_WEAK_NAME(strcasestr)(const char *haystack, const char *needle);
int EMBED_WEAK_NAME(strcasecmp)(const char *left, const char *right);
int EMBED_WEAK_NAME(strncasecmp)(const char *left, const char *right, embed_address limit);

static EMBED_ALIGN(EMBED_LANE_BYTES) embed_u8 s_region[ROOM];
static EMBED_ALIGN(EMBED_LANE_BYTES) embed_u8 s_source[ROOM];
static EMBED_ALIGN(EMBED_LANE_BYTES) embed_u8 s_expected[ROOM];

// Each byte of a region at a value of its place, so a byte that lands at another place reads as another value. Each
// value is below 0x80, and so a byte one above it does not wrap
static void pattern(embed_u8 *region, embed_word bytes, embed_u8 seed)
{
    for (embed_word place = 0u; place < bytes; place++)
    {
        // Explicit cast keeps the low seven bits of the place and the seed
        region[place] = (embed_u8)(((place * 7u) + seed) & 0x7Fu);
    }
}

// The guard bytes around the bytes at the start of s_region plus EMBED_LANE_BYTES
static void guards_held(embed_word count, const char *message)
{
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(GUARD_BYTE, s_region[EMBED_LANE_BYTES - 1u], message);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(GUARD_BYTE, s_region[EMBED_LANE_BYTES + count], message);
}

void setUp(void)
{
    for (embed_word place = 0u; place < ROOM; place++)
    {
        s_region[place] = GUARD_BYTE;
    }
    pattern(s_source, ROOM, 3u);
}

void tearDown(void)
{
}

void test_memset_fills_each_count_and_writes_no_byte_past_it(void)
{
    for (embed_word count = 0u; count <= COUNT_MAX; count++)
    {
        setUp();
        embed_u8 *const dest = &s_region[EMBED_LANE_BYTES];
        TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(memset)(dest, 0x5C, count));
        if (count != 0u)
        {
            TEST_ASSERT_EACH_EQUAL_HEX8_MESSAGE(0x5Cu, dest, count, "each byte of the count takes the fill");
        }
        guards_held(count, "the fill writes no byte past either end");
    }
}

void test_memset_keeps_the_low_byte_of_the_value(void)
{
    embed_u8 *const dest = &s_region[EMBED_LANE_BYTES];
    (void)EMBED_WEAK_NAME(memset)(dest, 0x1F3, 5u);
    TEST_ASSERT_EACH_EQUAL_HEX8(0xF3u, dest, 5u);
    guards_held(5u, "a value past one byte writes its low byte alone");
}

void test_memcpy_copies_each_count_and_writes_no_byte_past_it(void)
{
    for (embed_word count = 0u; count <= COUNT_MAX; count++)
    {
        setUp();
        embed_u8 *const dest = &s_region[EMBED_LANE_BYTES];
        TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(memcpy)(dest, s_source, count));
        if (count != 0u)
        {
            TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(s_source, dest, count, "each byte of the count is the source's");
        }
        guards_held(count, "the copy writes no byte past either end");
    }
}

// The bytes that a move of count bytes from from to to leaves, built from a copy of the region first
static void moved(embed_word from, embed_word to, embed_word count)
{
    for (embed_word place = 0u; place < ROOM; place++)
    {
        s_expected[place] = s_region[place];
    }
    for (embed_word place = 0u; place < count; place++)
    {
        s_expected[to + place] = s_source[from + place];
    }
}

void test_memmove_moves_each_count_down_over_its_own_source(void)
{
    for (embed_word shift = 1u; shift <= SHIFT_MAX; shift++)
    {
        for (embed_word count = 0u; count <= COUNT_MAX; count++)
        {
            setUp();
            pattern(s_region, ROOM, 11u);
            pattern(s_source, ROOM, 11u);
            moved(EMBED_LANE_BYTES + shift, EMBED_LANE_BYTES, count);
            embed_u8 *const dest = &s_region[EMBED_LANE_BYTES];
            TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(memmove)(dest, dest + shift, count));
            TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(s_expected, s_region, ROOM, "a move down over its source");
        }
    }
}

void test_memmove_moves_each_count_up_over_its_own_source(void)
{
    for (embed_word shift = 1u; shift <= SHIFT_MAX; shift++)
    {
        for (embed_word count = 0u; count <= COUNT_MAX; count++)
        {
            setUp();
            pattern(s_region, ROOM, 13u);
            pattern(s_source, ROOM, 13u);
            moved(EMBED_LANE_BYTES, EMBED_LANE_BYTES + shift, count);
            embed_u8 *const source = &s_region[EMBED_LANE_BYTES];
            TEST_ASSERT_EQUAL_PTR(source + shift, EMBED_WEAK_NAME(memmove)(source + shift, source, count));
            TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(s_expected, s_region, ROOM, "a move up over its source");
        }
    }
}

void test_memcmp_answers_zero_for_equal_bytes_and_the_sign_of_the_first_difference(void)
{
    for (embed_word count = 0u; count <= COUNT_MAX; count++)
    {
        pattern(s_region, ROOM, 3u);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, EMBED_WEAK_NAME(memcmp)(s_region, s_source, count), "equal bytes give 0");
        for (embed_word differ = 0u; differ < count; differ++)
        {
            pattern(s_region, ROOM, 3u);
            // Explicit cast raises the byte by one in its type, so the region sorts after the source there
            s_region[differ] = (embed_u8)(s_source[differ] + 1u);
            TEST_ASSERT_TRUE_MESSAGE(EMBED_WEAK_NAME(memcmp)(s_region, s_source, count) > 0, "a larger byte first");
            TEST_ASSERT_TRUE_MESSAGE(EMBED_WEAK_NAME(memcmp)(s_source, s_region, count) < 0, "a smaller byte first");
        }
    }
}

// A string of length bytes at shift past a lane boundary in region, each byte nonzero, then the terminator. Explicit
// casts give the byte address the char type of the string functions
static char *text_at(embed_u8 *region, embed_word shift, embed_word length, embed_u8 seed)
{
    pattern(region + shift, length, seed);
    for (embed_word place = 0u; place < length; place++)
    {
        region[shift + place] = (embed_u8)(region[shift + place] | 0x01u);
    }
    region[shift + length] = 0u;
    return (char *)(region + shift);
}

void test_strlen_counts_each_length_at_each_start(void)
{
    for (embed_word shift = 0u; shift <= SHIFT_MAX; shift++)
    {
        for (embed_word length = 0u; length <= COUNT_MAX; length++)
        {
            const char *const text = text_at(s_source, shift, length, 5u);
            TEST_ASSERT_EQUAL_UINT_MESSAGE(length, EMBED_WEAK_NAME(strlen)(text), "the bytes before the terminator");
        }
    }
}

void test_strnlen_stops_at_the_limit_or_the_terminator(void)
{
    const char *const text = text_at(s_source, 1u, 20u, 5u);
    TEST_ASSERT_EQUAL_UINT(20u, EMBED_WEAK_NAME(strnlen)(text, 64u));
    TEST_ASSERT_EQUAL_UINT(20u, EMBED_WEAK_NAME(strnlen)(text, 20u));
    TEST_ASSERT_EQUAL_UINT(7u, EMBED_WEAK_NAME(strnlen)(text, 7u));
    TEST_ASSERT_EQUAL_UINT(0u, EMBED_WEAK_NAME(strnlen)(text, 0u));
}

void test_strcmp_orders_at_each_place_of_difference(void)
{
    for (embed_word length = 0u; length <= COUNT_MAX; length++)
    {
        const char *const right = text_at(s_source, 3u, length, 9u);
        char *const left = text_at(s_region, 5u, length, 9u);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, EMBED_WEAK_NAME(strcmp)(left, right), "equal strings give 0");
        for (embed_word differ = 0u; differ < length; differ++)
        {
            (void)text_at(s_region, 5u, length, 9u);
            // Explicit cast raises the byte by two in its type, and its low bit stays set, so the byte is not 0
            left[differ] = (char)(embed_u8)((embed_u8)right[differ] + 2u);
            TEST_ASSERT_TRUE_MESSAGE(EMBED_WEAK_NAME(strcmp)(left, right) > 0, "a larger byte first");
            TEST_ASSERT_TRUE_MESSAGE(EMBED_WEAK_NAME(strcmp)(right, left) < 0, "a smaller byte first");
        }
    }
}

void test_strcmp_orders_a_prefix_first_and_reads_bytes_unsigned(void)
{
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)("abc", "abcd") < 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)("abcd", "abc") > 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)("", "a") < 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)("\xC3", "a") > 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)("a", "\xC3") < 0);
}

// A copy of text at place in s_region. The compiler does not know the bytes of the copy at a call. So the call goes
// to the shim, and the compiler does not fold it to a constant
static char *text_held(embed_word place, const char *text)
{
    // Explicit cast gives the byte address the char type of the string functions
    char *const held = (char *)&s_region[place];
    (void)EMBED_WEAK_NAME(strcpy)(held, text);
    return held;
}

void test_strncmp_compares_inside_the_limit_alone(void)
{
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncmp)(text_held(0u, "abcX"), text_held(8u, "abcY"), 3u));
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strncmp)(text_held(0u, "abcX"), text_held(8u, "abcY"), 4u) < 0);
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncmp)(text_held(0u, "abc"), text_held(8u, "abc"), 10u));
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strncmp)(text_held(0u, "ab"), text_held(8u, "abc"), 10u) < 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strncmp)(text_held(0u, "abc"), text_held(8u, "ab"), 10u) > 0);
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncmp)(text_held(0u, "x"), text_held(8u, "y"), 0u));
}

void test_strchr_finds_the_first_byte_before_the_terminator(void)
{
    static const char text[] = "a,b,c";
    TEST_ASSERT_EQUAL_PTR(&text[1], EMBED_WEAK_NAME(strchr)(text, ','));
    TEST_ASSERT_EQUAL_PTR(&text[0], EMBED_WEAK_NAME(strchr)(text, 'a'));
    TEST_ASSERT_EQUAL_PTR(&text[5], EMBED_WEAK_NAME(strchr)(text, 0));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strchr)(text, 'z'));
    TEST_ASSERT_EQUAL_PTR(&text[4], EMBED_WEAK_NAME(strchr)(text, 0x100 + 'c'));
}

void test_strchr_finds_no_byte_past_the_terminator(void)
{
    static const char text[] = "ab\0cd";
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strchr)(text, 'c'));
}

void test_strncpy_fills_with_zeros_to_the_limit(void)
{
    char *const dest = (char *)&s_region[EMBED_LANE_BYTES];
    TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(strncpy)(dest, "abc", 8u));
    TEST_ASSERT_EQUAL_MEMORY("abc\0\0\0\0\0", dest, 8u);
    guards_held(8u, "the copy writes no byte past the limit");
}

void test_strncpy_writes_no_terminator_when_the_source_fills_the_limit(void)
{
    char *const dest = (char *)&s_region[EMBED_LANE_BYTES];
    (void)EMBED_WEAK_NAME(strncpy)(dest, "abcdef", 4u);
    TEST_ASSERT_EQUAL_MEMORY("abcd", dest, 4u);
    guards_held(4u, "the copy writes no byte past the limit");
}

void test_strlcpy_answers_the_length_of_the_source(void)
{
    char *const dest = (char *)&s_region[EMBED_LANE_BYTES];
    TEST_ASSERT_EQUAL_UINT(3u, EMBED_WEAK_NAME(strlcpy)(dest, "abc", 8u));
    TEST_ASSERT_EQUAL_STRING("abc", dest);
    setUp();
    TEST_ASSERT_EQUAL_UINT(6u, EMBED_WEAK_NAME(strlcpy)(dest, "abcdef", 4u));
    TEST_ASSERT_EQUAL_STRING("abc", dest);
    guards_held(4u, "the copy writes no byte past the limit");
    setUp();
    TEST_ASSERT_EQUAL_UINT(6u, EMBED_WEAK_NAME(strlcpy)(dest, "abcdef", 0u));
    guards_held(0u, "a limit of 0 writes nothing");
}

void test_strcat_adds_the_source_and_its_terminator(void)
{
    char *const dest = (char *)&s_region[EMBED_LANE_BYTES];
    (void)EMBED_WEAK_NAME(strlcpy)(dest, "abc", 4u);
    TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(strcat)(dest, "de"));
    TEST_ASSERT_EQUAL_STRING("abcde", dest);
    guards_held(6u, "the add writes no byte past its terminator");
}

void test_strcpy_copies_each_length_and_its_terminator(void)
{
    for (embed_word length = 0u; length <= COUNT_MAX; length++)
    {
        setUp();
        const char *const source = text_at(s_source, 3u, length, 7u);
        char *const dest = (char *)&s_region[EMBED_LANE_BYTES];
        TEST_ASSERT_EQUAL_PTR(dest, EMBED_WEAK_NAME(strcpy)(dest, source));
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(source, dest, length + 1u, "the bytes and the terminator of the source");
        guards_held(length + 1u, "the copy writes no byte past the terminator");
    }
}

void test_strrchr_finds_the_last_byte_before_the_terminator(void)
{
    static const char text[] = "a,b,c";
    TEST_ASSERT_EQUAL_PTR(&text[3], EMBED_WEAK_NAME(strrchr)(text, ','));
    TEST_ASSERT_EQUAL_PTR(&text[5], EMBED_WEAK_NAME(strrchr)(text, 0));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strrchr)(text, 'z'));
    static const char cut[] = "ab\0ab";
    TEST_ASSERT_EQUAL_PTR(&cut[1], EMBED_WEAK_NAME(strrchr)(cut, 'b'));
}

void test_strstr_finds_the_first_place_of_the_needle(void)
{
    static const char text[] = "abcabcd";
    TEST_ASSERT_EQUAL_PTR(&text[0], EMBED_WEAK_NAME(strstr)(text, "abc"));
    TEST_ASSERT_EQUAL_PTR(&text[3], EMBED_WEAK_NAME(strstr)(text, "abcd"));
    TEST_ASSERT_EQUAL_PTR(&text[0], EMBED_WEAK_NAME(strstr)(text, text_held(0u, "")));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(text, "abcde"));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(text, "x"));
    static const char cut[] = "ab\0cd";
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(cut, "cd"));
}

void test_memchr_finds_the_first_byte_inside_the_count_alone(void)
{
    char *const text = text_held(3u, "abcabc");
    TEST_ASSERT_EQUAL_PTR(&text[2], EMBED_WEAK_NAME(memchr)(text, 'c', 7u));
    TEST_ASSERT_EQUAL_PTR(&text[6], EMBED_WEAK_NAME(memchr)(text, 0, 7u));
    TEST_ASSERT_EQUAL_PTR(&text[1], EMBED_WEAK_NAME(memchr)(text, 0x100 + 'b', 7u));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(memchr)(text, 'c', 2u));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(memchr)(text, 'a', 0u));
}

void test_strspn_and_strcspn_count_to_the_first_byte_the_other_way(void)
{
    for (embed_word shift = 0u; shift <= SHIFT_MAX; shift++)
    {
        setUp();
        const char *const text = text_held(shift, "aabbccddeeff/x");
        TEST_ASSERT_EQUAL_UINT(12u, EMBED_WEAK_NAME(strspn)(text, "fedcba"));
        TEST_ASSERT_EQUAL_UINT(4u, EMBED_WEAK_NAME(strspn)(text, "ab"));
        TEST_ASSERT_EQUAL_UINT(0u, EMBED_WEAK_NAME(strspn)(text, "z"));
        TEST_ASSERT_EQUAL_UINT(0u, EMBED_WEAK_NAME(strspn)(text, ""));
        TEST_ASSERT_EQUAL_UINT(14u, EMBED_WEAK_NAME(strspn)(text, "/abcdefx"));
        TEST_ASSERT_EQUAL_UINT(12u, EMBED_WEAK_NAME(strcspn)(text, "/"));
        TEST_ASSERT_EQUAL_UINT(0u, EMBED_WEAK_NAME(strcspn)(text, "za"));
        TEST_ASSERT_EQUAL_UINT(14u, EMBED_WEAK_NAME(strcspn)(text, "z"));
        TEST_ASSERT_EQUAL_UINT(14u, EMBED_WEAK_NAME(strcspn)(text, ""));
    }
}

void test_strlcat_answers_the_length_of_the_full_result(void)
{
    char *const dest = text_held(EMBED_LANE_BYTES, "abc");
    TEST_ASSERT_EQUAL_UINT(5u, EMBED_WEAK_NAME(strlcat)(dest, "de", 6u));
    TEST_ASSERT_EQUAL_STRING("abcde", dest);
    guards_held(6u, "the add writes no byte past its terminator");
    setUp();
    (void)text_held(EMBED_LANE_BYTES, "abc");
    TEST_ASSERT_EQUAL_UINT(7u, EMBED_WEAK_NAME(strlcat)(dest, "defg", 6u));
    TEST_ASSERT_EQUAL_STRING("abcde", dest);
    guards_held(6u, "a cut add writes no byte past the limit");
    TEST_ASSERT_EQUAL_UINT(5u, EMBED_WEAK_NAME(strlcat)(dest, "xy", 3u));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("abcde", dest, "no terminator inside the limit, and so no write");
    TEST_ASSERT_EQUAL_UINT(2u, EMBED_WEAK_NAME(strlcat)(dest, "xy", 0u));
    TEST_ASSERT_EQUAL_STRING("abcde", dest);
}

void test_strcasestr_finds_the_first_place_in_any_case(void)
{
    static const char text[] = "xyAbCabcD";
    TEST_ASSERT_EQUAL_PTR(&text[2], EMBED_WEAK_NAME(strcasestr)(text, "aBc"));
    TEST_ASSERT_EQUAL_PTR(&text[5], EMBED_WEAK_NAME(strcasestr)(text, "ABCD"));
    TEST_ASSERT_EQUAL_PTR(&text[8], EMBED_WEAK_NAME(strcasestr)(text, "d"));
    TEST_ASSERT_EQUAL_PTR(&text[0], EMBED_WEAK_NAME(strcasestr)(text, ""));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strcasestr)(text, "abd"));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strcasestr)("ab", "abc"));
}

// The byte with 'A' to 'Z' folded, written here apart from the library's own fold
static int folded(int byte)
{
    return ((byte >= 'A') && (byte <= 'Z')) ? (byte + ('a' - 'A')) : byte;
}

// The sign of an order: -1, 0 or 1
static int sign_of(int order)
{
    return (order > 0) - (order < 0);
}

// Each pair of bytes, once in a whole word and once in the bytes after the last whole word
void test_strcasecmp_orders_each_pair_of_bytes_as_their_lower_case(void)
{
    const embed_word places[2] = {1u, EMBED_SIZEOF(embed_word) + 1u};
    for (embed_word which = 0u; which < 2u; which++)
    {
        const embed_word place = places[which];
        for (int left_byte = 1; left_byte < 256; left_byte++)
        {
            for (int right_byte = 1; right_byte < 256; right_byte++)
            {
                char *const left = text_at(s_region, 1u, EMBED_SIZEOF(embed_word) + 2u, 5u);
                char *const right = text_at(s_source, 2u, EMBED_SIZEOF(embed_word) + 2u, 5u);
                // Explicit casts narrow each value, which lies from 1 to 255, to its byte
                left[place] = (char)(embed_u8)left_byte;
                right[place] = (char)(embed_u8)right_byte;
                const int want = sign_of(folded(left_byte) - folded(right_byte));
                TEST_ASSERT_EQUAL_INT(want, sign_of(EMBED_WEAK_NAME(strcasecmp)(left, right)));
                TEST_ASSERT_EQUAL_INT(want, sign_of(EMBED_WEAK_NAME(strncasecmp)(left, right, place + 1u)));
                TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncasecmp)(left, right, place));
            }
        }
    }
}

void test_strcasecmp_orders_a_prefix_first_and_stops_at_the_terminator(void)
{
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strcasecmp)(text_held(0u, "HeLLo WoRLD"), text_held(16u, "hEllO wOrld")));
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcasecmp)(text_held(0u, "ABC"), text_held(16u, "abcd")) < 0);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcasecmp)(text_held(0u, "abcd"), text_held(16u, "ABC")) > 0);
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strcasecmp)(text_held(0u, ""), text_held(16u, "")));
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncasecmp)(text_held(0u, "AB\0x"), text_held(16u, "ab\0y"), 4u));
    TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncasecmp)(text_held(0u, "a"), text_held(16u, "b"), 0u));
}

void test_bzero_clears_each_count_and_writes_no_byte_past_it(void)
{
    for (embed_word count = 0u; count <= COUNT_MAX; count++)
    {
        setUp();
        embed_u8 *const dest = &s_region[EMBED_LANE_BYTES];
        EMBED_WEAK_NAME(bzero)(dest, count);
        if (count != 0u)
        {
            TEST_ASSERT_EACH_EQUAL_HEX8_MESSAGE(0u, dest, count, "each byte of the count is 0");
        }
        guards_held(count, "the clear writes no byte past either end");
    }
}

// Lengths past what a 16-bit word counts. In a build with a 16-bit word each call runs in pieces, and the places below
// lie in the first piece, across the seam of two and past the second
#define LONG_BYTES 150000u
#define LONG_SEAM 65472u
static char s_long[LONG_BYTES + 64u];
static char s_long_other[LONG_BYTES + 64u];

// The letters a to w by place, so that two neighbors of a seam differ, and a terminator at `length`
static void long_filled(char *text, embed_address length)
{
    for (embed_address at = 0u; at < length; at += 1u)
    {
        text[at] = (char)('a' + (char)(at % 23u));
    }
    text[length] = '\0';
}

void test_a_length_past_a_16_bit_count_is_whole(void)
{
    long_filled(s_long, LONG_BYTES);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strlen)(s_long) == LONG_BYTES);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strnlen)(s_long, LONG_BYTES - 1u) == (LONG_BYTES - 1u));
    s_long[LONG_SEAM] = '\0';
    TEST_ASSERT_TRUE_MESSAGE(EMBED_WEAK_NAME(strlen)(s_long) == LONG_SEAM, "a terminator on the seam ends the count");
}

void test_a_copy_and_a_fill_past_a_16_bit_count_reach_every_byte(void)
{
    long_filled(s_long, LONG_BYTES);
    (void)EMBED_WEAK_NAME(memset)(s_long_other, '#', EMBED_SIZEOF(s_long_other));
    for (embed_address at = 0u; at < EMBED_SIZEOF(s_long_other); at += 1u)
    {
        TEST_ASSERT_TRUE(s_long_other[at] == '#');
    }
    (void)EMBED_WEAK_NAME(memcpy)(s_long_other, s_long, LONG_BYTES);
    for (embed_address at = 0u; at < LONG_BYTES; at += 1u)
    {
        TEST_ASSERT_TRUE(s_long_other[at] == s_long[at]);
    }
    TEST_ASSERT_TRUE_MESSAGE(s_long_other[LONG_BYTES] == '#', "the copy stops at its count");
}

void test_a_move_past_a_16_bit_count_keeps_the_bytes_that_overlap(void)
{
    long_filled(s_long, LONG_BYTES);
    (void)EMBED_WEAK_NAME(memmove)(s_long + 7, s_long, LONG_BYTES);
    for (embed_address at = 0u; at < LONG_BYTES; at += 1u)
    {
        TEST_ASSERT_TRUE(s_long[at + 7u] == (char)('a' + (char)(at % 23u)));
    }
    (void)EMBED_WEAK_NAME(memmove)(s_long, s_long + 7, LONG_BYTES);
    for (embed_address at = 0u; at < LONG_BYTES; at += 1u)
    {
        TEST_ASSERT_TRUE(s_long[at] == (char)('a' + (char)(at % 23u)));
    }
}

void test_an_order_and_a_search_past_a_16_bit_count_find_their_byte(void)
{
    static const embed_address places[] = {5u, LONG_SEAM - 1u, LONG_SEAM, (2u * LONG_SEAM) + 3u, LONG_BYTES - 1u};

    for (embed_word which = 0u; which < (EMBED_SIZEOF(places) / EMBED_SIZEOF(places[0])); which += 1u)
    {
        const embed_address at = places[which];

        long_filled(s_long, LONG_BYTES);
        long_filled(s_long_other, LONG_BYTES);
        TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(memcmp)(s_long, s_long_other, LONG_BYTES));
        TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strcasecmp)(s_long, s_long_other));
        s_long[at] = 'z';
        TEST_ASSERT_TRUE(EMBED_WEAK_NAME(memcmp)(s_long, s_long_other, LONG_BYTES) > 0);
        TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcmp)(s_long_other, s_long) < 0);
        TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcasecmp)(s_long, s_long_other) > 0);
        TEST_ASSERT_EQUAL_INT(0, EMBED_WEAK_NAME(strncmp)(s_long, s_long_other, at));
        TEST_ASSERT_EQUAL_PTR(s_long + at, EMBED_WEAK_NAME(memchr)(s_long, 'z', LONG_BYTES));
        TEST_ASSERT_EQUAL_PTR(s_long + at, EMBED_WEAK_NAME(strchr)(s_long, 'z'));
        TEST_ASSERT_EQUAL_PTR(s_long + at, EMBED_WEAK_NAME(strrchr)(s_long, 'z'));
        TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strcspn)(s_long, "zy") == at);
        TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strspn)(s_long, "abcdefghijklmnopqrstuvw") == at);
        TEST_ASSERT_NULL(EMBED_WEAK_NAME(strchr)(s_long_other, 'z'));
    }
}

void test_a_needle_across_a_seam_and_one_longer_than_a_piece_are_found(void)
{
    long_filled(s_long, LONG_BYTES);
    (void)EMBED_WEAK_NAME(memcpy)(s_long + LONG_SEAM - 3u, "XYZXYQ", 6u);
    TEST_ASSERT_EQUAL_PTR(s_long + LONG_SEAM - 3u, EMBED_WEAK_NAME(strstr)(s_long, "XYZXYQ"));
    TEST_ASSERT_EQUAL_PTR(s_long + LONG_SEAM - 3u, EMBED_WEAK_NAME(strcasestr)(s_long, "xyzxyq"));
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(s_long, "XYZXYZ"));
    // a needle of 70000 bytes. A head of it occurs at each 23 bytes, and the mark in it at one place alone
    long_filled(s_long, LONG_BYTES);
    long_filled(s_long_other, 70000u);
    s_long[23u * 1000u + 69999u] = '!';
    s_long_other[69999u] = '!';
    TEST_ASSERT_EQUAL_PTR(s_long + (23u * 1000u), EMBED_WEAK_NAME(strstr)(s_long, s_long_other));
    s_long_other[69998u] = '!';
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(s_long, s_long_other));
}

// The head of the needle occurs at each 23 bytes to the end of the text, and the mark at its end occurs nowhere. The
// last heads leave fewer bytes than the needle has
void test_a_long_needle_whose_head_alone_occurs_near_the_end_is_not_found(void)
{
    long_filled(s_long, LONG_BYTES);
    long_filled(s_long_other, 70000u);
    s_long_other[69999u] = '!';
    TEST_ASSERT_NULL(EMBED_WEAK_NAME(strstr)(s_long, s_long_other));
}

void test_the_bounded_copies_past_a_16_bit_count_end_where_their_limit_says(void)
{
    long_filled(s_long, LONG_BYTES);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strlcpy)(s_long_other, s_long, 100000u) == LONG_BYTES);
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strlen)(s_long_other) == 99999u);
    s_long[90000u] = '\0';
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strlcat)(s_long_other, s_long, 120000u) == (99999u + 90000u));
    TEST_ASSERT_TRUE(EMBED_WEAK_NAME(strlen)(s_long_other) == 119999u);
}
