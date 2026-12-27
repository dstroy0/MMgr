/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file mmgr_strdup_shim.h
 * @brief strdup and free as symbols over a cellblock of the program.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note For a program with no C library that links code which calls the two names, as a vendor library does.
 * @note A cellblock is static in the source that declares it. So the program states MMGR_STRDUP_SYMBOLS in that
 *       source, and src/ holds no definition of the two names.
 */
#ifndef MMGR_STRDUP_SHIM_H
#define MMGR_STRDUP_SHIM_H

#include "mmgr.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "locus_carcerum/locus_carcerum.h"
#include "memoria_operor/memoria_operor.h"

/**
 * @brief Defines strdup and free over one cellblock and one owner.
 *
 * @param[in] cellblock_ The cellblock, named through its site, as prison.work.
 * @param[in] owner_     The owner that counts each copy, one that MMGR_OWNERS declares.
 * @note strdup takes a cell of the persistent tier, because the copy stays until its holder gives it to free. It
 *       copies the text and its terminator, and gives EMBED_NULL where the cellblock cannot meet the take.
 * @note free releases the cell, and an EMBED_NULL changes nothing.
 * @note State it once in a program, at file scope, after LocusCarcerum and MMGR_OWNERS.
 * @warning free takes only a cell of cellblock_. An address outside it stops the program with MMGR_FATAL.
 */
#define MMGR_STRDUP_SYMBOLS(cellblock_, owner_)                                                                        \
    EMBED_BEGIN_DECLS                                                                                                  \
    EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strdup)(const char *text);                                                 \
    EMBED_HOST_DEVICE void EMBED_WEAK_NAME(free)(void *prisoner);                                                      \
    EMBED_WEAK_DEFAULT(strdup)                                                                                         \
    EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strdup)(const char *text)                                                  \
    {                                                                                                                  \
        const embed_word bytes = EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text, .cap = MMGR_WORD_MAX) + 1u;               \
        void *const copy = (cellblock_).persistent_buf_alloc(bytes, (owner_));                                         \
        if (copy != EMBED_NULL)                                                                                              \
        {                                                                                                              \
            EMBED_CALL(memor.cpy, MemoriaCfg, .dst = copy, .src = text, .bytes = bytes);                               \
        }                                                                                                              \
        return (char *)copy;                                                                                           \
    }                                                                                                                  \
    EMBED_WEAK_DEFAULT(free)                                                                                           \
    EMBED_HOST_DEVICE void EMBED_WEAK_NAME(free)(void *prisoner)                                                       \
    {                                                                                                                  \
        (cellblock_).buf_release(prisoner, (owner_));                                                                  \
    }                                                                                                                  \
    EMBED_END_DECLS

#endif
