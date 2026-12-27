/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file archive_program.c
 * @brief A freestanding program that links src/ as an archive, for the archive stage of harness.py nolibc.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note The three builtins have a length that the code reads at run time. So the code generator writes a call for
 *       them, and it writes the call after LTO chose what to keep.
 * @note gcc at -Os writes memcpy and memset in line for x86. The two regions of memmove can overlap, and so gcc
 *       writes a call for it at each level.
 * @note The call to memor.cpy lets LTO put memor in line and drop its functions. The string shim still needs them.
 */
#include "memoria_operor/memoria_operor.h"

static embed_u8 s_to[256];
static embed_u8 s_from[256];
void *volatile g_archive_to = s_to;
void *volatile g_archive_from = s_from;
volatile embed_word g_archive_bytes = 100u;

void archive_entry(void);

__attribute__((used)) void archive_entry(void)
{
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = g_archive_to, .src = g_archive_from, .bytes = g_archive_bytes);
    __builtin_memcpy(g_archive_to, g_archive_from, g_archive_bytes);
    __builtin_memmove(g_archive_to, g_archive_from, g_archive_bytes);
    __builtin_memset(g_archive_to, 0, g_archive_bytes);
}
