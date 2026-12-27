/*
 * MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file test_mmgr_strdup_shim.c
 * @brief strdup and free of include/mmgr_strdup_shim.h over a cellblock of this suite.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note The suite gives the two definitions other names, because the C library of the host calls free by name on
 *       its own memory.
 */
#include "mmgr_strdup_shim.h"

#include "unity.h"

#define strdup shim_strdup
#define free shim_free

ParsMemoriaeInternae(work, 4096);
LocusCarcerum(prison, MMGR_MINIMUM_SECURITY(work));

#define SUITE_OWNERS(owner_) owner_(vendor, "vendor")
MMGR_OWNERS(SUITE_OWNERS)

MMGR_STRDUP_SYMBOLS(prison.work, vendor)

#define TEXT_MAX 40u

void setUp(void)
{
}

void tearDown(void)
{
}

void test_strdup_copies_each_length_and_its_terminator_and_free_gives_the_cell_back(void)
{
    char text[TEXT_MAX + 1u];
    for (embed_word length = 0u; length <= TEXT_MAX; length++)
    {
        for (embed_word place = 0u; place < length; place++)
        {
            // Explicit cast narrows a letter, which the remainder holds inside the alphabet
            text[place] = (char)('a' + (int)(place % 26u));
        }
        text[length] = '\0';
        char *const copy = EMBED_WEAK_NAME(strdup)(text);
        TEST_ASSERT_NOT_NULL(copy);
        TEST_ASSERT_TRUE_MESSAGE(copy != text, "the copy has a cell of its own");
        TEST_ASSERT_TRUE_MESSAGE(prison.work.buf_inside(copy), "the cell is of the cellblock");
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(text, copy, length + 1u, "the text and its terminator");
        TEST_ASSERT_TRUE_MESSAGE(mmgr_owner_in_use(vendor) > length, "the owner counts the copy");
        EMBED_WEAK_NAME(free)(copy);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, mmgr_owner_in_use(vendor), "free gives the cell back");
    }
}

void test_free_of_null_changes_nothing(void)
{
    char *const copy = EMBED_WEAK_NAME(strdup)("held");
    const embed_word held = mmgr_owner_in_use(vendor);
    EMBED_WEAK_NAME(free)(EMBED_NULL);
    TEST_ASSERT_EQUAL_UINT(held, mmgr_owner_in_use(vendor));
    TEST_ASSERT_EQUAL_STRING("held", copy);
    EMBED_WEAK_NAME(free)(copy);
}

void test_strdup_answers_null_where_the_cellblock_is_full(void)
{
    static char text[1024];
    for (embed_word place = 0u; place < (EMBED_SIZEOF(text) - 1u); place++)
    {
        text[place] = 'x';
    }
    char *copies[8];
    embed_word taken = 0u;
    for (char *copy = EMBED_WEAK_NAME(strdup)(text); (copy != EMBED_NULL) && (taken < 8u);
         copy = EMBED_WEAK_NAME(strdup)(text))
    {
        copies[taken] = copy;
        taken += 1u;
    }
    TEST_ASSERT_TRUE_MESSAGE((taken > 0u) && (taken < 4u), "4096 bytes hold fewer than four copies of 1024");
    for (embed_word copy = 0u; copy < taken; copy++)
    {
        EMBED_WEAK_NAME(free)(copies[copy]);
    }
    char *const again = EMBED_WEAK_NAME(strdup)(text);
    TEST_ASSERT_NOT_NULL_MESSAGE(again, "the room that free gave back meets a new take");
    EMBED_WEAK_NAME(free)(again);
}
