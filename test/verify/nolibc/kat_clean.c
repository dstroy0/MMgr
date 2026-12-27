/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file kat_clean.c
 * @brief The known answer of harness.py nolibc that holds no symbol of a C library.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-23
 *
 * @note Every stage of the check must pass this file, and its image must link with no default library. A toolchain
 *       that fails it gives no verdict that counts.
 * @note The code is arithmetic on its arguments alone. It has no aggregate, no copy and no loop that a compiler can
 *       lower to a call.
 */
#include "embed_types.h"

embed_u32 kat_clean_mix(embed_u32 left, embed_u32 right);

embed_u32 kat_clean_mix(embed_u32 left, embed_u32 right)
{
    const embed_u32 turned = (left << 7u) | (left >> 25u);
    return (turned ^ right) + 0x9E3779B9u;
}
