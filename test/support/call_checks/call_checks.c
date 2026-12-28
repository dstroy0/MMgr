/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file call_checks.c
 * @brief The calls that mmgr_call_checks.h must stop, one a case, and the correct calls that it must let through.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-28
 *
 * @note CALL_CASE selects the wrong call, and 0 selects none. The correct calls compile in every case.
 */
#include "cellularum_laboro/cellularum_laboro.h"
#include "memoria_operor/memoria_operor.h"

embed_word correct_calls(char *room, const char *text, embed_word bytes)
{
    const char *some = EMBED_NULL;
    embed_word some_bytes = 0u;
    embed_word sum = 0u;

    if (bytes > 3u)
    {
        some = text;
        some_bytes = bytes;
    }
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = room, .src = text, .bytes = bytes);
    EMBED_CALL(memor.set, MemoriaCfg, .dst = room, .bytes = bytes, .val = 0);
    // a call over no bytes needs no pointer
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = EMBED_NULL, .src = EMBED_NULL, .bytes = 0u);
    sum += EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = EMBED_NULL, .cap = 0u);
    // a pointer and its count that are empty together
    sum += EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = some, .cap = some_bytes);
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = room, .src = some, .bytes = some_bytes);
    // an empty needle, and a cap that leaves room for the terminator alone
    sum += EMBED_CALL(cellul.has, CatenaFinitaCfg, .src = text, .cap = bytes);
    sum += EMBED_CALL(cellul.copy, CatenaFinitaCfg, .src = EMBED_NULL, .cap = 1u, .dst = room);
    sum += EMBED_CALL(cellul.digit, CatenaFinitaCfg, .src = text, .at = bytes - 1u);
    return sum;
}

embed_word wrong_call(char *room, const char *text, embed_word bytes)
{
#if CALL_CASE == 1
    return EMBED_CALL(cellul.digit, CatenaFinitaCfg, .byte = (embed_u8)text[bytes - 1u]);
#elif CALL_CASE == 2
    return EMBED_CALL(cellul.ws, CatenaFinitaCfg, .byte = (embed_u8)text[bytes - 1u]);
#elif CALL_CASE == 3
    return EMBED_CALL(cellul.eq, CatenaFinitaCfg, .src = text, .cap = 8u);
#elif CALL_CASE == 4
    return EMBED_CALL(cellul.copy, CatenaFinitaCfg, .src = text, .cap = 8u);
#elif CALL_CASE == 5
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = room, .bytes = 8u);
#elif CALL_CASE == 6
    EMBED_CALL(memor.set, MemoriaCfg, .bytes = 8u);
#elif CALL_CASE == 7
    return (embed_word)EMBED_CALL(memor.cmp, MemoriaCfg, .src = text, .bytes = 8u);
#elif CALL_CASE == 8
    return (embed_word)EMBED_CALL(cellul.to_long, TransfiguroCfg, .end = &text);
#elif CALL_CASE == 9
    return EMBED_CALL(cellul.span, CatenaFinitaCfg, .src = text, .cap = bytes);
#endif
    (void)room;
    (void)text;
    return bytes;
}
