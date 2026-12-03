/*
 * MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file test_locus_carcerum_banks_regions.c
 * @brief The closed word at rest of a cellblock of many banks whose regions hold more than two banks at its top.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-03
 *
 * @note Compiles the translation unit in, with regions and with a bank that each width of the closed word holds
 *       many of. A field of 9 bits or more takes banks of 64 bytes, and a field of 4 bits takes banks of 1024 bytes.
 *       So the pool spans more than two banks in every environment, and the top at rest lies two or more banks
 *       below the cap of the frames.
 */
#define MMGR_CARCER_REGIONS 2u
#define MMGR_CARCER_REGION_BYTES 1024u
#define MMGR_CARCER_LARGE_REGION_BYTES 2048u
#define MMGR_CARCER_BANK_SHIFT ((MMGR_CARCER_BANK_FIELD_BITS >= 9u) ? 6u : 10u)
#include "locus_carcerum/locus_carcerum.h"

#include "embed_atomic.h"
#include "unity.h"

// the owners and the misnamed hook have their definitions in this unit, below: the source leaves its table of none and
// its weak hook out
#define MMGR_OWNERS_IN_THIS_UNIT 1
#define MMGR_MISNAMED_IN_THIS_UNIT 1
#include "locus_carcerum/locus_carcerum.c"

#define BANKED_BYTES 8192u

ParsMemoriaeInternae(banked, BANKED_BYTES);
LocusCarcerum(cells, MMGR_MINIMUM_SECURITY(banked));

#define BLOCK (&cells_banked_ctx)

// The owner of the table, which no case takes for
#define BANKED_OWNERS(owner_) owner_(s_one, "one")
MMGR_OWNERS(BANKED_OWNERS)

void mmgr_carcer_owner_misnamed(const CellOwner *named, const CellOwner *cell_owner, size_t bytes)
{
    (void)named;
    (void)cell_owner;
    (void)bytes;
}

void setUp(void)
{
    mmgr_series_cellularum_emptied(BLOCK);
}

void tearDown(void)
{
}

// One field of the closed word, at the bit it starts at
static size_t field_of(size_t at)
{
    const embed_atomic_word_value closed =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &BLOCK->closed);

    // Explicit cast reads the field as the bank it names
    return (size_t)((closed >> at) & MMGR_CARCER_BANK_FIELD_MASK);
}

void test_the_top_at_rest_below_the_regions_takes_the_frame_below_its_bank(void)
{
    const size_t top = BANKED_BYTES - MMGR_CARCER_REGION_AREA;

    TEST_ASSERT_TRUE_MESSAGE(MMGR_CARCER_BANK_COUNT(BANKED_BYTES) > 2u, "the pool spans more than two banks");
    TEST_ASSERT_TRUE_MESSAGE(MMGR_CARCER_BANK_BELOW(top) < MMGR_CARCER_FRAME_CAP(BANKED_BYTES),
                             "the regions put the top two or more banks below the cap");
    TEST_ASSERT_EQUAL_size_t(MMGR_CARCER_BANK_COUNT(BANKED_BYTES), field_of(MMGR_CARCER_BANK_COUNT_AT));
    TEST_ASSERT_EQUAL_size_t(0u, field_of(MMGR_CARCER_BANK_END_AT));
    TEST_ASSERT_EQUAL_size_t(MMGR_CARCER_BANK_BELOW(top), field_of(MMGR_CARCER_BANK_TOP_AT));
    TEST_ASSERT_EQUAL_size_t(0u, mmgr_series_cellularum_persistent_end(BLOCK));
    TEST_ASSERT_EQUAL_size_t(top, mmgr_series_cellularum_temporary_top(BLOCK));
}
