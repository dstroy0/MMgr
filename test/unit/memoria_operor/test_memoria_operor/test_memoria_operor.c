#include "memoria_operor/memoria_operor.h"

#include "unity.h"

#include <stdio.h>
#include <string.h>

enum
{
    PAD = 8,
    BODY = 40,
    ROOM = PAD + BODY + PAD
};

static unsigned char got[ROOM];
static unsigned char want[ROOM];

static void pattern(unsigned char *p, embed_word n, unsigned seed)
{
    for (embed_word i = 0; i < n; i++)
    {
        p[i] = (unsigned char)((i * 31u) + (seed * 7u) + 1u);
    }
}

void setUp(void)
{
    pattern(got, EMBED_SIZEOF(got), 0u);
    memcpy(want, got, EMBED_SIZEOF(want));
}

void tearDown(void)
{
}

static void same(const char *what)
{
    for (embed_word i = 0; i < ROOM; i++)
    {
        if (got[i] != want[i])
        {
            char msg[96];
            (void)snprintf(msg, EMBED_SIZEOF(msg), "%s: byte %u", what, (unsigned)i);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(want[i], got[i], msg);
        }
    }
}

void test_memor_header_is_self_contained(void)
{
    TEST_PASS_MESSAGE("memoria_operor.h compiled with no header before it");
}

void test_memor_namespace_is_wired(void)
{
    const MemoriaOperorNs *ns = &memor;
    TEST_ASSERT_NOT_NULL(ns);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(EMBED_SIZEOF(MemoriaOperorNs), EMBED_SIZEOF(*ns),
                                   "the namespace instance is not its own type");
}

void test_cpy_matches_memcpy_at_every_length(void)
{
    static unsigned char src[BODY];
    pattern(src, EMBED_SIZEOF(src), 3u);

    for (embed_word n = 0; n <= BODY; n++)
    {
        setUp();
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = got + PAD, .src = src, .bytes = n);
        memcpy(want + PAD, src, n);
        same("cpy");
    }
}

void test_cpy_matches_memcpy_at_every_offset(void)
{
    static unsigned char src[BODY];
    pattern(src, EMBED_SIZEOF(src), 5u);

    for (embed_word off = 0; off < 9u; off++)
    {
        for (embed_word soff = 0; soff < 9u; soff++)
        {
            setUp();
            EMBED_CALL(memor.cpy, MemoriaCfg, .dst = got + PAD + off, .src = src + soff, .bytes = (embed_word)17);
            memcpy(want + PAD + off, src + soff, 17u);
            same("cpy at an offset");
        }
    }
}

void test_cpy_of_nothing_touches_nothing(void)
{
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = got + PAD, .src = "abc", .bytes = (embed_word)0);
    same("cpy of zero");
}

void test_move_matches_memmove_when_the_regions_do_not_touch(void)
{
    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = got + PAD, .src = got + PAD + BODY, .bytes = (embed_word)8);
    memmove(want + PAD, want + PAD + BODY, 8u);
    same("move, disjoint");
}

void test_move_matches_memmove_overlapping_forwards(void)
{
    for (embed_word n = 1; n <= 33u; n++)
    {
        for (embed_word gap = 1; gap < 9u; gap++)
        {
            setUp();
            EMBED_CALL(memor.move_up, MemoriaCfg, .dst = got + PAD + gap, .src = got + PAD, .bytes = n);
            memmove(want + PAD + gap, want + PAD, n);
            same("move, destination above source");
        }
    }
}

void test_move_matches_memmove_overlapping_backwards(void)
{
    for (embed_word n = 1; n <= 33u; n++)
    {
        for (embed_word gap = 1; gap < 9u; gap++)
        {
            setUp();
            EMBED_CALL(memor.move_down, MemoriaCfg, .dst = got + PAD, .src = got + PAD + gap, .bytes = n);
            memmove(want + PAD, want + PAD + gap, n);
            same("move, destination below source");
        }
    }
}

void test_move_onto_itself_changes_nothing(void)
{
    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = got + PAD, .src = got + PAD, .bytes = (embed_word)16);
    same("move onto itself");
}

void test_move_of_nothing_touches_nothing(void)
{
    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = got + PAD, .src = got + PAD + 1, .bytes = (embed_word)0);
    same("move of zero");
}

void test_move_of_regions_that_end_exactly_where_the_other_starts(void)
{
    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = got + PAD, .src = got + PAD + 16u, .bytes = (embed_word)16);
    memmove(want + PAD, want + PAD + 16u, 16u);
    same("move, adjacent");
}

void test_cmp_orders_a_whole_word_where_the_two_addresses_are_not_level(void)
{
    static EMBED_ALIGN(16) embed_u8 left[40];
    static EMBED_ALIGN(16) embed_u8 right[40];

    memset(left, 'a', EMBED_SIZEOF(left));
    memset(right, 'a', EMBED_SIZEOF(right));
    left[4] = 'b';
    TEST_ASSERT_GREATER_THAN_INT(0,
                                 EMBED_CALL(memor.cmp, MemoriaCfg, .src = left + 1, .other = right + 2, .bytes = 24u));
    TEST_ASSERT_LESS_THAN_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = right + 2, .other = left + 1, .bytes = 24u));

    // Past a whole vector, the difference is the word walk's to find and not the vector walk's
    left[4] = 'a';
    left[19] = 'b';
    TEST_ASSERT_GREATER_THAN_INT(0,
                                 EMBED_CALL(memor.cmp, MemoriaCfg, .src = left + 1, .other = right + 2, .bytes = 24u));
}

void test_chr_finds_a_byte_ahead_of_the_first_word_boundary(void)
{
    static EMBED_ALIGN(16) embed_u8 bytes[40];

    memset(bytes, 'a', EMBED_SIZEOF(bytes));
    bytes[1] = 'z';
    TEST_ASSERT_EQUAL_PTR(bytes + 1,
                          EMBED_CALL(memor.chr, MemoriaCfg, .src = bytes + 1, .val = (embed_u8)'z', .bytes = 24u));
}

void test_cmp_agrees_with_memcmp_on_the_sign(void)
{
    static const unsigned char a[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    static const unsigned char lo[8] = {1u, 2u, 3u, 0u, 5u, 6u, 7u, 8u};
    static const unsigned char hi[8] = {1u, 2u, 3u, 9u, 5u, 6u, 7u, 8u};

    TEST_ASSERT_EQUAL_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = a, .bytes = EMBED_SIZEOF(a)));
    TEST_ASSERT_GREATER_THAN_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = lo, .bytes = EMBED_SIZEOF(a)));
    TEST_ASSERT_LESS_THAN_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = hi, .bytes = EMBED_SIZEOF(a)));

    TEST_ASSERT_EQUAL_INT(memcmp(a, lo, EMBED_SIZEOF(a)) > 0,
                          EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = lo, .bytes = EMBED_SIZEOF(a)) > 0);
    TEST_ASSERT_EQUAL_INT(memcmp(a, hi, EMBED_SIZEOF(a)) < 0,
                          EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = hi, .bytes = EMBED_SIZEOF(a)) < 0);
}

void test_cmp_finds_a_difference_at_every_position(void)
{
    static unsigned char a[BODY];
    static unsigned char b[BODY];

    for (embed_word at = 0; at < BODY; at++)
    {
        pattern(a, EMBED_SIZEOF(a), 1u);
        pattern(b, EMBED_SIZEOF(b), 1u);
        b[at] = (unsigned char)(b[at] ^ 0x80u);

        const int mine = EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = b, .bytes = EMBED_SIZEOF(a));
        const int ref = memcmp(a, b, EMBED_SIZEOF(a));
        TEST_ASSERT_TRUE_MESSAGE((mine < 0) == (ref < 0) && (mine > 0) == (ref > 0), "the sign disagrees with memcmp");
    }
}

void test_cmp_of_nothing_is_equal(void)
{
    TEST_ASSERT_EQUAL_INT(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = "a", .other = "b", .bytes = (embed_word)0));
}

void test_cmp_reads_no_further_than_it_was_told(void)
{
    static const unsigned char a[8] = {1u, 1u, 1u, 1u, 9u, 9u, 9u, 9u};
    static const unsigned char b[8] = {1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u};

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, EMBED_CALL(memor.cmp, MemoriaCfg, .src = a, .other = b, .bytes = (embed_word)4),
                                  "the difference is past the count");
}

void test_chr_matches_memchr_at_every_position(void)
{
    static unsigned char hay[BODY];

    for (embed_word at = 0; at < BODY; at++)
    {
        pattern(hay, EMBED_SIZEOF(hay), 2u);
        hay[at] = 0xC7u;
        for (embed_word i = 0; i < at; i++)
        {
            if (hay[i] == 0xC7u)
            {
                hay[i] = 0x00u;
            }
        }

        TEST_ASSERT_EQUAL_PTR(
            memchr(hay, 0xC7, EMBED_SIZEOF(hay)),
            EMBED_CALL(memor.chr, MemoriaCfg, .src = hay, .bytes = EMBED_SIZEOF(hay), .val = (embed_u8)0xC7));
    }
}

void test_chr_of_a_byte_that_is_not_there(void)
{
    static unsigned char hay[BODY];
    pattern(hay, EMBED_SIZEOF(hay), 4u);
    for (embed_word i = 0; i < EMBED_SIZEOF(hay); i++)
    {
        if (hay[i] == 0xFEu)
        {
            hay[i] = 0x00u;
        }
    }

    TEST_ASSERT_NULL(EMBED_CALL(memor.chr, MemoriaCfg, .src = hay, .bytes = EMBED_SIZEOF(hay), .val = (embed_u8)0xFE));
    TEST_ASSERT_EQUAL_PTR(
        memchr(hay, 0xFE, EMBED_SIZEOF(hay)),
        EMBED_CALL(memor.chr, MemoriaCfg, .src = hay, .bytes = EMBED_SIZEOF(hay), .val = (embed_u8)0xFE));
}

void test_chr_of_nothing_finds_nothing(void)
{
    TEST_ASSERT_NULL(EMBED_CALL(memor.chr, MemoriaCfg, .src = "a", .bytes = (embed_word)0, .val = (embed_u8)'a'));
}

void test_chr_finds_a_zero_byte(void)
{
    static const unsigned char hay[4] = {1u, 2u, 0u, 3u};
    TEST_ASSERT_EQUAL_PTR(
        hay + 2, EMBED_CALL(memor.chr, MemoriaCfg, .src = hay, .bytes = EMBED_SIZEOF(hay), .val = (embed_u8)0));
}

void test_set_matches_memset_at_every_length(void)
{
    for (embed_word n = 0; n <= BODY; n++)
    {
        setUp();
        EMBED_CALL(memor.set, MemoriaCfg, .dst = got + PAD, .val = (embed_u8)0xA5, .bytes = n);
        memset(want + PAD, 0xA5, n);
        same("set");
    }
}

void test_set_matches_memset_at_every_offset(void)
{
    for (embed_word off = 0; off < 9u; off++)
    {
        setUp();
        EMBED_CALL(memor.set, MemoriaCfg, .dst = got + PAD + off, .val = (embed_u8)0x5A, .bytes = (embed_word)17);
        memset(want + PAD + off, 0x5A, 17u);
        same("set at an offset");
    }
}

void test_set_retains_only_the_low_byte_of_its_value(void)
{
    EMBED_CALL(memor.set, MemoriaCfg, .dst = got + PAD, .val = (embed_u8)(0x1234u & 0xFFu), .bytes = (embed_word)8);
    memset(want + PAD, 0x34, 8u);
    same("set of a wide value");
}

void test_zero_is_set_of_zero(void)
{
    for (embed_word n = 0; n <= 33u; n++)
    {
        setUp();
        EMBED_CALL(memor.set, MemoriaCfg, .dst = got + PAD, .val = (embed_u8)0, .bytes = n);
        memset(want + PAD, 0, n);
        same("zero");
    }
}

// The run of `value` at each offset, length and place of the byte that ends it, against the count a reference walk
// gives. A place at the length ends no run, and the whole region counts
static void runs_counted(embed_u8 value, embed_u8 other, embed_bool from_end)
{
    static EMBED_ALIGN(16) embed_u8 region[ROOM];

    for (embed_word off = 0; off < 9u; off++)
    {
        for (embed_word length = 0; length <= BODY; length++)
        {
            for (embed_word place = 0; place <= length; place++)
            {
                memset(region, other, EMBED_SIZEOF(region));
                memset(region + off, value, length);
                if (place < length)
                {
                    region[off + place] = other;
                }
                const embed_word want_count = (place == length) ? length : (from_end ? (length - place - 1u) : place);
                const embed_word got_count =
                    from_end
                        ? EMBED_CALL(memor.run_last, MemoriaCfg, .src = region + off, .bytes = length, .val = value)
                        : EMBED_CALL(memor.run, MemoriaCfg, .src = region + off, .bytes = length, .val = value);
                TEST_ASSERT_EQUAL_UINT(want_count, got_count);
            }
        }
    }
}

void test_run_counts_the_bytes_before_the_first_other_byte(void)
{
    runs_counted((embed_u8)0x5Au, (embed_u8)0xA5u, EMBED_FALSE);
}

void test_run_counts_zero_bytes(void)
{
    runs_counted((embed_u8)0u, (embed_u8)'a', EMBED_FALSE);
}

void test_run_last_counts_the_bytes_after_the_last_other_byte(void)
{
    runs_counted((embed_u8)0x5Au, (embed_u8)0xA5u, EMBED_TRUE);
}

void test_run_last_counts_zero_bytes(void)
{
    runs_counted((embed_u8)0u, (embed_u8)'a', EMBED_TRUE);
}

void test_run_of_nothing_counts_nothing(void)
{
    TEST_ASSERT_EQUAL_UINT(0u,
                           EMBED_CALL(memor.run, MemoriaCfg, .src = "a", .bytes = (embed_word)0, .val = (embed_u8)'a'));
    TEST_ASSERT_EQUAL_UINT(
        0u, EMBED_CALL(memor.run_last, MemoriaCfg, .src = "a", .bytes = (embed_word)0, .val = (embed_u8)'a'));
}

// the order of two unsigned words, as a compare of qsort answers it
static int words_order(const void *left, const void *right)
{
    const embed_u32 a = *(const embed_u32 *)left;
    const embed_u32 b = *(const embed_u32 *)right;
    return (a > b) - (a < b);
}

// the order of two pairs by their first word alone, and so pairs of equal first words show whether a sort is stable
static int pairs_order(const void *left, const void *right)
{
    return words_order(left, right);
}

// count elements of size bytes at base, in the order of order, through memor.sort with scratch as its room
static embed_bool sorted_by(void *base, embed_word count, embed_word size, int (*order)(const void *, const void *),
                            void *scratch)
{
    return EMBED_CALL(memor.sort, MemoriaCfg, .dst = base, .bytes = size, .scratch = scratch, .count = count,
                      .order = order);
}

void test_sort_puts_words_in_order(void)
{
    embed_u32 words[9] = {5u, 3u, 9u, 1u, 5u, 0u, 8u, 2u, 7u};
    embed_u32 scratch[9];
    const embed_u32 sorted[9] = {0u, 1u, 2u, 3u, 5u, 5u, 7u, 8u, 9u};
    TEST_ASSERT_TRUE(sorted_by(words, 9u, EMBED_SIZEOF(words[0]), words_order, scratch));
    TEST_ASSERT_EQUAL_UINT32_ARRAY(sorted, words, 9u);
}

void test_sort_keeps_equal_elements_in_their_order(void)
{
    embed_u32 pairs[6][2] = {{2u, 0u}, {1u, 1u}, {2u, 2u}, {1u, 3u}, {0u, 4u}, {2u, 5u}};
    embed_u32 scratch[6][2];
    const embed_u32 sorted[12] = {0u, 4u, 1u, 1u, 1u, 3u, 2u, 0u, 2u, 2u, 2u, 5u};
    TEST_ASSERT_TRUE(sorted_by(pairs, 6u, EMBED_SIZEOF(pairs[0]), pairs_order, scratch));
    TEST_ASSERT_EQUAL_UINT32_ARRAY(sorted, &pairs[0][0], 12u);
}

void test_sort_of_many_words_leaves_them_in_order_with_each_one_kept(void)
{
    static embed_u32 words[1000];
    static embed_u32 scratch[1000];
    embed_u32 state = 12345u;
    embed_u64 sum = 0u;
    for (embed_word at = 0u; at < 1000u; at++)
    {
        state = (state * 1103515245u) + 12345u;
        words[at] = state % 257u;
        sum += words[at];
    }
    TEST_ASSERT_TRUE(sorted_by(words, 1000u, EMBED_SIZEOF(words[0]), words_order, scratch));
    embed_u64 after = 0u;
    for (embed_word at = 0u; at < 1000u; at++)
    {
        after += words[at];
        if (at > 0u)
        {
            TEST_ASSERT_TRUE(words[at - 1u] <= words[at]);
        }
    }
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(sum, after, "the sort keeps every word");
}

void test_sort_of_fewer_than_two_elements_and_its_refusals(void)
{
    embed_u32 words[3] = {3u, 2u, 1u};
    embed_u32 scratch[3];
    TEST_ASSERT_TRUE(sorted_by(words, 0u, EMBED_SIZEOF(words[0]), words_order, EMBED_NULL));
    TEST_ASSERT_TRUE(sorted_by(words, 1u, EMBED_SIZEOF(words[0]), words_order, EMBED_NULL));
    TEST_ASSERT_FALSE_MESSAGE(sorted_by(words, 3u, EMBED_SIZEOF(words[0]), words_order, EMBED_NULL),
                              "no room is refused");
    TEST_ASSERT_FALSE(sorted_by(words, 3u, 0u, words_order, scratch));
    TEST_ASSERT_FALSE(sorted_by(words, 3u, EMBED_SIZEOF(words[0]), EMBED_NULL, scratch));
    TEST_ASSERT_FALSE_MESSAGE(sorted_by(EMBED_NULL, 3u, EMBED_SIZEOF(words[0]), words_order, scratch),
                              "no base is refused");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3u, words[0], "a refusal leaves the elements as they were");
    TEST_ASSERT_TRUE(sorted_by(words, 2u, EMBED_SIZEOF(words[0]), words_order, scratch));
    TEST_ASSERT_EQUAL_UINT32(2u, words[0]);
    TEST_ASSERT_EQUAL_UINT32(3u, words[1]);
}

enum
{
    WALK_LONGEST = 67,
    WALK_SKEWS = 9,
    WALK_ROOM = WALK_LONGEST + (2 * WALK_SKEWS)
};

static EMBED_ALIGN(16) unsigned char walk_got[WALK_ROOM];
static EMBED_ALIGN(16) unsigned char walk_want[WALK_ROOM];
static EMBED_ALIGN(16) unsigned char walk_src[WALK_ROOM];

// Both rooms at one byte, by a loop and not by the call under test or its oracle
static void walk_cleared(void)
{
    for (embed_word at = 0u; at < WALK_ROOM; ++at)
    {
        walk_got[at] = 0xEEu;
        walk_want[at] = 0xEEu;
    }
}

// Every pair of distances past a boundary, at every length, and so each walk runs with each share of a word
void test_cpy_matches_memcpy_at_every_pair_of_offsets(void)
{
    pattern(walk_src, WALK_ROOM, 3u);
    for (embed_word to = 0u; to < WALK_SKEWS; ++to)
    {
        for (embed_word from = 0u; from < WALK_SKEWS; ++from)
        {
            for (embed_word bytes = 0u; bytes <= WALK_LONGEST; ++bytes)
            {
                walk_cleared();
                EMBED_CALL(memor.cpy, MemoriaCfg, .dst = walk_got + to, .src = walk_src + from, .bytes = bytes);
                memcpy(walk_want + to, walk_src + from, bytes);
                TEST_ASSERT_EQUAL_MEMORY(walk_want, walk_got, WALK_ROOM);
            }
        }
    }
}

// Both directions over one region. The distance between the two runs from nothing to more than a word
void test_move_matches_memmove_at_every_pair_of_offsets(void)
{
    for (embed_word to = 0u; to < WALK_SKEWS; ++to)
    {
        for (embed_word from = 0u; from < WALK_SKEWS; ++from)
        {
            for (embed_word bytes = 0u; bytes <= WALK_LONGEST; ++bytes)
            {
                pattern(walk_got, WALK_ROOM, 5u);
                pattern(walk_want, WALK_ROOM, 5u);
                if (to >= from)
                {
                    EMBED_CALL(memor.move_up, MemoriaCfg, .dst = walk_got + to, .src = walk_got + from, .bytes = bytes);
                }
                if (to < from)
                {
                    EMBED_CALL(memor.move_down, MemoriaCfg, .dst = walk_got + to, .src = walk_got + from,
                               .bytes = bytes);
                }
                memmove(walk_want + to, walk_want + from, bytes);
                TEST_ASSERT_EQUAL_MEMORY(walk_want, walk_got, WALK_ROOM);
            }
        }
    }
}

void test_set_matches_memset_at_every_offset_and_length(void)
{
    for (embed_word to = 0u; to < WALK_SKEWS; ++to)
    {
        for (embed_word bytes = 0u; bytes <= WALK_LONGEST; ++bytes)
        {
            walk_cleared();
            EMBED_CALL(memor.set, MemoriaCfg, .dst = walk_got + to, .bytes = bytes, .val = 0x5Au);
            memset(walk_want + to, 0x5A, bytes);
            TEST_ASSERT_EQUAL_MEMORY(walk_want, walk_got, WALK_ROOM);
        }
    }
}

void test_cmp_finds_each_difference_at_every_pair_of_offsets(void)
{
    for (embed_word left = 0u; left < WALK_SKEWS; ++left)
    {
        for (embed_word right = 0u; right < WALK_SKEWS; ++right)
        {
            pattern(walk_src + left, WALK_LONGEST, 9u);
            pattern(walk_got + right, WALK_LONGEST, 9u);
            TEST_ASSERT_TRUE(EMBED_CALL(memor.cmp, MemoriaCfg, .src = walk_src + left, .other = walk_got + right,
                                        .bytes = WALK_LONGEST) == 0);
            for (embed_word place = 0u; place < WALK_LONGEST; ++place)
            {
                const unsigned char kept = walk_got[right + place];

                walk_got[right + place] = (unsigned char)(kept ^ 0x80u);
                const embed_iword order = EMBED_CALL(memor.cmp, MemoriaCfg, .src = walk_src + left,
                                                     .other = walk_got + right, .bytes = WALK_LONGEST);
                const int wanted = memcmp(walk_src + left, walk_got + right, WALK_LONGEST);

                TEST_ASSERT_TRUE((order < 0) == (wanted < 0));
                TEST_ASSERT_TRUE((order > 0) == (wanted > 0));
                walk_got[right + place] = kept;
            }
        }
    }
}
