/*
 * MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file test_anularis_two_words.c
 * @brief The loculi of a ring with two lock words: the second word answers where the first is full.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note Compiles the translation unit in with a loculus for each bit of two words, so the count is the suite's. The
 *       suite sets no MMGR_RING_WORDS, and so its build also holds the default to the room that the count needs.
 */
#define MMGR_RING_LOCULI (2u * EMBED_WORD_BITS)
#include "memoria_anularis/memoria_anularis.h"

#include "host_threads.h"
#include "unity.h"

#include "memoria_anularis/memoria_anularis.c"

#define CAPACITY 64u
#define WORD ((size_t)EMBED_WORD_BITS)
#define LOCULI ((size_t)MMGR_RING_LOCULI)
#define EVERY ((embed_word) ~(embed_word)0)
#define ROUNDS 2000u

static mmgr_ring s_ring;
static uint8_t s_buffer[CAPACITY];
static uint8_t s_regions[MMGR_RING_LOCULI];

void setUp(void)
{
    TEST_ASSERT_TRUE(EMBED_CALL(anularis.init, AnularisCfg, .ring = &s_ring, .buf = s_buffer, .capacity = CAPACITY,
                                .segment_count = 4u));
}

void tearDown(void)
{
}

static embed_bool held(size_t index)
{
    return EMBED_CALL(anularis.loculus_hold, AnularisCfg, .ring = &s_ring, .index = index, .src = &s_regions[index],
                      .bytes = index + 1u);
}

static void dropped(size_t index)
{
    EMBED_CALL(anularis.loculus_drop, AnularisCfg, .ring = &s_ring, .index = index);
}

/** The loculus that a caller takes next, found through the two entries alone, or -1 where each is held. */
static embed_iword picked(void)
{
    size_t first = 99u;
    const embed_word ready = EMBED_CALL(anularis.loculus_ready, AnularisCfg, .ring = &s_ring, .out_index = &first);
    return EMBED_CALL(anularis.loculus_next, AnularisCfg, .mask = ready, .index = first);
}

void test_the_first_word_answers_until_it_is_full_and_then_the_second(void)
{
    for (size_t index = 0u; index < LOCULI; index++)
    {
        size_t first = 99u;
        const embed_word ready = EMBED_CALL(anularis.loculus_ready, AnularisCfg, .ring = &s_ring, .out_index = &first);
        TEST_ASSERT_EQUAL_size_t((index < WORD) ? 0u : WORD, first);
        TEST_ASSERT_TRUE_MESSAGE(ready == (embed_word)(EVERY << (index % WORD)), "the ready mask of the word");
        TEST_ASSERT_EQUAL_INT((int)index, (int)picked());
        TEST_ASSERT_TRUE(held(index));
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(-1, (int)picked(), "each loculus of the two words is held");
}

void test_the_first_word_answers_again_after_a_drop_in_it(void)
{
    for (size_t index = 0u; index < LOCULI - 1u; index++)
    {
        TEST_ASSERT_TRUE(held(index));
    }
    TEST_ASSERT_EQUAL_INT((int)(LOCULI - 1u), (int)picked());
    dropped(3u);
    TEST_ASSERT_EQUAL_INT_MESSAGE(3, (int)picked(), "the first word has room, and so it answers");
    TEST_ASSERT_TRUE(held(3u));
    TEST_ASSERT_EQUAL_INT((int)(LOCULI - 1u), (int)picked());
}

void test_a_caller_with_no_out_index_reads_the_first_word_alone(void)
{
    TEST_ASSERT_TRUE(EMBED_CALL(anularis.loculus_ready, AnularisCfg, .ring = &s_ring) == EVERY);
    for (size_t index = 0u; index < WORD; index++)
    {
        TEST_ASSERT_TRUE(held(index));
    }
    TEST_ASSERT_TRUE(EMBED_CALL(anularis.loculus_ready, AnularisCfg, .ring = &s_ring) == (embed_word)0);
}

void test_a_hold_and_a_drop_touch_one_loculus_of_one_word(void)
{
    for (size_t index = 0u; index < LOCULI; index++)
    {
        const size_t other = (index + WORD) % LOCULI;
        TEST_ASSERT_TRUE(held(index));
        TEST_ASSERT_FALSE_MESSAGE(held(index), "a held loculus is refused");
        TEST_ASSERT_TRUE_MESSAGE(held(other), "the same bit of the other word is a loculus of its own");
        dropped(index);
        TEST_ASSERT_FALSE_MESSAGE(held(other), "a drop leaves the same bit of the other word");
        dropped(other);
    }
}

void test_each_keepout_is_the_region_of_its_own_loculus_in_any_order_of_drops(void)
{
    for (size_t index = 0u; index < LOCULI; index++)
    {
        TEST_ASSERT_TRUE(held(index));
    }
    // An odd step meets each index of a power of two once, in no order of the holds
    for (size_t turn = 0u; turn < LOCULI; turn++)
    {
        const size_t index = (turn * 5u + 3u) % LOCULI;
        const mmgr_ring_span *const span =
            EMBED_CALL(anularis.loculus_keepout, AnularisCfg, .ring = &s_ring, .index = index);
        TEST_ASSERT_NOT_NULL(span);
        TEST_ASSERT_EQUAL_PTR(&s_regions[index], span->buf);
        TEST_ASSERT_EQUAL_size_t(index + 1u, span->bytes);
        dropped(index);
        TEST_ASSERT_TRUE_MESSAGE(held(index), "the loculus is free after its drop");
        dropped(index);
    }
    TEST_ASSERT_EQUAL_INT(0, (int)picked());
}

static embed_atomic_word s_owned[MMGR_RING_LOCULI];
static embed_atomic_word s_shared;
static embed_atomic_word s_second;

static void taken_and_given(void)
{
    for (unsigned int round = 0u; round < ROUNDS; round++)
    {
        const embed_iword pick = picked();
        if ((pick < 0) || !held((size_t)pick))
        {
            mmgr_host_threads_yield();
            continue;
        }
        const size_t index = (size_t)pick;
        if (EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg, .word = &s_owned[index],
                       .value = 1u) != 0u)
        {
            (void)EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg, .word = &s_shared,
                             .value = 1u);
        }
        if (index >= WORD)
        {
            (void)EMBED_CALL(embed_atomic_word_table.fetch_or, EmbedAtomicWordFetchOrCfg, .word = &s_second,
                             .value = 1u);
        }
        mmgr_host_threads_yield();
        (void)EMBED_CALL(embed_atomic_word_table.fetch_and, EmbedAtomicWordFetchAndCfg, .word = &s_owned[index],
                         .value = 0u);
        dropped(index);
    }
}

void test_threads_across_the_two_words_never_share_a_loculus(void)
{
    // Two loculi stay free in the first word, so eight threads run over into the second
    for (size_t index = 2u; index < WORD; index++)
    {
        TEST_ASSERT_TRUE(held(index));
    }
    TEST_ASSERT_TRUE(mmgr_host_threads_run(taken_and_given, 8u));
    TEST_ASSERT_TRUE_MESSAGE(EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_shared) == 0u,
                             "one thread holds a loculus at a time");
    TEST_ASSERT_TRUE_MESSAGE(EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_second) != 0u,
                             "the threads reached the second word");
    for (size_t index = 2u; index < WORD; index++)
    {
        dropped(index);
    }
    for (size_t index = 0u; index < LOCULI; index++)
    {
        TEST_ASSERT_TRUE_MESSAGE(held(index), "each loculus came back");
    }
}

void test_an_index_past_the_two_words_names_no_loculus(void)
{
    static const size_t past[] = {(size_t)MMGR_RING_LOCULI, (size_t)MMGR_RING_LOCULI + 1u, SIZE_MAX};
    TEST_ASSERT_TRUE(held(0u));
    TEST_ASSERT_TRUE(held(1u));
    TEST_ASSERT_TRUE(held(WORD - 1u));
    TEST_ASSERT_TRUE(held(WORD));
    for (size_t at = 0u; at < sizeof past / sizeof past[0]; at++)
    {
        TEST_ASSERT_FALSE(EMBED_CALL(anularis.loculus_hold, AnularisCfg, .ring = &s_ring, .index = past[at],
                                     .src = s_regions, .bytes = 1u));
        TEST_ASSERT_NULL(EMBED_CALL(anularis.loculus_keepout, AnularisCfg, .ring = &s_ring, .index = past[at]));
        dropped(past[at]);
        EMBED_CALL(anularis.loculus_mark, AnularisCfg, .ring = &s_ring, .index = past[at]);
    }
    TEST_ASSERT_FALSE(held(0u));
    TEST_ASSERT_FALSE(held(1u));
    TEST_ASSERT_FALSE(held(WORD - 1u));
    TEST_ASSERT_FALSE(held(WORD));
    TEST_ASSERT_EQUAL_INT(2, (int)picked());
}
