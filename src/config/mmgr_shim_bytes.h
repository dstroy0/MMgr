/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file mmgr_shim_bytes.h
 * @brief The byte operations that the string shim's symbols and its macros share, each with a count as wide as a
 *        pointer.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-27
 *
 * @note A caller of the C standard's names passes a count of embed_address's width, and MMgr's modules count in
 *       embed_word. A build can set the word narrower than the pointer. Each operation here then runs in pieces that
 *       the word counts, and so no count is cut.
 * @note Where the word is as wide as the pointer, each loop over pieces folds away and one call is left.
 * @note This header defines no name of the C standard, and so the source of the symbols can include it.
 */
#ifndef MMGR_SHIM_BYTES_H
#define MMGR_SHIM_BYTES_H

#include "mmgr.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "memoria_operor/memoria_operor.h"

EMBED_BEGIN_DECLS

/** @brief Whether a count can pass what embed_word holds. */
#define MMGR_SHIM_IN_PIECES (EMBED_SIZEOF(embed_word) < EMBED_SIZEOF(embed_address))

/** @brief The bytes of one piece: the most that embed_word counts, in whole runs of 64. */
#define MMGR_SHIM_PIECE ((embed_address)(MMGR_WORD_MAX - 63u))

/**
 * @brief The bytes of the next piece of a count.
 *
 * @param[in] left The bytes left.
 * @return         left, or one piece where left passes it.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_word mmgr_shim_piece(embed_address left)
{
    // Explicit cast narrows a count that the piece bounds
    return (embed_word)((MMGR_SHIM_IN_PIECES && (left > MMGR_SHIM_PIECE)) ? MMGR_SHIM_PIECE : left);
}

/**
 * @brief Copies bytes from source to dest and returns dest.
 *
 * @param[out] dest   Destination to write [BORROWS].
 * @param[in]  source Bytes to read [BORROWS].
 * @param[in]  bytes  Number of bytes to copy.
 * @return            dest [BORROWS].
 * @warning The two regions must not overlap. Use mmgr_shim_move when they might.
 * @warning dest must be writable for bytes and source readable for the same.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *mmgr_shim_cpy(void *dest, const void *source, embed_address bytes)
{
    embed_address at = 0u;

    do
    {
        const embed_word piece = mmgr_shim_piece(bytes - at);

        // Explicit casts step both addresses in bytes
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = (embed_u8 *)dest + at, .src = (const embed_u8 *)source + at,
                   .bytes = piece);
        at += piece;
    } while (MMGR_SHIM_IN_PIECES && (at < bytes));
    return dest;
}

/**
 * @brief Copies bytes from source to dest, with overlap allowed, and returns dest.
 *
 * @param[out] dest   Destination to write [BORROWS].
 * @param[in]  source Bytes to read [BORROWS].
 * @param[in]  bytes  Number of bytes to copy.
 * @return            dest [BORROWS].
 * @note Compares the two addresses and walks upwards or downwards so a read of each shared byte
 *       comes before the write to it. The pieces go the same way.
 * @warning dest must be writable for bytes and source readable for the same.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *mmgr_shim_move(void *dest, const void *source, embed_address bytes)
{
    // Explicit casts to a byte address, because a relational test wants both sides to point at a
    // complete object type and void is not one. The comparison picks which way the copy walks
    embed_u8 *const to = (embed_u8 *)dest;
    const embed_u8 *const from = (const embed_u8 *)source;

    if ((const embed_u8 *)to <= from)
    {
        embed_address at = 0u;

        do
        {
            const embed_word piece = mmgr_shim_piece(bytes - at);

            EMBED_CALL(memor.move_down, MemoriaCfg, .dst = to + at, .src = from + at, .bytes = piece);
            at += piece;
        } while (MMGR_SHIM_IN_PIECES && (at < bytes));
    }
    else
    {
        embed_address left = bytes;

        do
        {
            const embed_word piece = mmgr_shim_piece(left);

            left -= piece;
            EMBED_CALL(memor.move_up, MemoriaCfg, .dst = to + left, .src = from + left, .bytes = piece);
        } while (MMGR_SHIM_IN_PIECES && (left != 0u));
    }
    return dest;
}

/**
 * @brief Fills bytes of dest with the low byte of value and returns dest.
 *
 * @param[out] dest  Destination to write [BORROWS].
 * @param[in]  value Fill value, of which only the low eight bits count.
 * @param[in]  bytes Number of bytes to write.
 * @return           dest [BORROWS].
 * @warning dest must be writable for bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *mmgr_shim_set(void *dest, embed_iword value, embed_address bytes)
{
    embed_address at = 0u;

    do
    {
        const embed_word piece = mmgr_shim_piece(bytes - at);

        // Explicit casts step the address in bytes and narrow the fill to the byte that each write takes
        EMBED_CALL(memor.set, MemoriaCfg, .dst = (embed_u8 *)dest + at, .bytes = piece, .val = (embed_u8)value);
        at += piece;
    } while (MMGR_SHIM_IN_PIECES && (at < bytes));
    return dest;
}

/**
 * @brief Compares bytes of left against right.
 *
 * @param[in] left  First region [BORROWS].
 * @param[in] right Second region [BORROWS].
 * @param[in] bytes Number of bytes to compare.
 * @return          Difference of the first unequal byte pair, or 0 when all bytes match.
 * @note Unlike the strcmp macro, this one does order: the sign follows the bytes that differ.
 * @warning Both left and right must be readable for bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_iword mmgr_shim_cmp(const void *left, const void *right, embed_address bytes)
{
    embed_address at = 0u;
    embed_iword order = 0;

    do
    {
        const embed_word piece = mmgr_shim_piece(bytes - at);

        // Explicit casts step both addresses in bytes
        order = EMBED_CALL(memor.cmp, MemoriaCfg, .src = (const embed_u8 *)left + at,
                           .other = (const embed_u8 *)right + at, .bytes = piece);
        at += piece;
    } while (MMGR_SHIM_IN_PIECES && (order == 0) && (at < bytes));
    return order;
}

/**
 * @brief Finds the first byte in region equal to the low byte of value.
 *
 * @param[in] region Bytes to search [BORROWS].
 * @param[in] value  Byte sought, of which only the low eight bits count.
 * @param[in] bytes  Number of bytes to search.
 * @return           Address of the match, or EMBED_NULL when the byte does not occur [BORROWS].
 * @warning region must be readable for bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE void *mmgr_shim_chr(const void *region, embed_iword value, embed_address bytes)
{
    embed_address at = 0u;
    const void *found = EMBED_NULL;

    do
    {
        const embed_word piece = mmgr_shim_piece(bytes - at);

        // Explicit casts step the address in bytes and narrow the value to the byte that the search compares
        found = EMBED_CALL(memor.chr, MemoriaCfg, .src = (const embed_u8 *)region + at, .bytes = piece,
                           .val = (embed_u8)value);
        at += piece;
    } while (MMGR_SHIM_IN_PIECES && (found == EMBED_NULL) && (at < bytes));
    // Explicit cast drops the const, as the signature of memchr requires
    return (void *)(embed_address)found;
}

/**
 * @brief Counts the bytes of text before its terminator, at most limit.
 *
 * @param[in] text  The string [BORROWS].
 * @param[in] limit The most bytes to count.
 * @return          The bytes before the terminator, or limit where no terminator comes first.
 * @warning text must be readable until its terminator, or for limit bytes when it has none, with the
 *          tail word read whole as mmgr_cellul_len describes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address mmgr_shim_len(const char *text, embed_address limit)
{
    embed_address at = 0u;
    embed_word piece = 0u;
    embed_word taken = 0u;

    do
    {
        piece = mmgr_shim_piece(limit - at);
        taken = EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text + at, .cap = piece);
        at += taken;
    } while (MMGR_SHIM_IN_PIECES && (taken == piece) && (at < limit));
    return at;
}

/**
 * @brief Counts the bytes that two regions share at their start, at most limit.
 *
 * @param[in] left  First region [BORROWS].
 * @param[in] right Second region [BORROWS].
 * @param[in] limit The most bytes to count.
 * @param[in] ci    EMBED_TRUE to fold the ASCII letters.
 * @return          The place of the first byte that differs, or limit where none does.
 * @warning Both must be readable for limit bytes, with the tail word read whole as mmgr_cellul_diff describes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address mmgr_shim_diff(const char *left, const char *right, embed_address limit,
                                                            embed_bool ci)
{
    embed_address at = 0u;
    embed_word piece = 0u;
    embed_word taken = 0u;

    do
    {
        piece = mmgr_shim_piece(limit - at);
        taken = EMBED_CALL(cellul.diff, CatenaFinitaCfg, .src = left + at, .other = right + at, .cap = piece, .ci = ci);
        at += taken;
    } while (MMGR_SHIM_IN_PIECES && (taken == piece) && (at < limit));
    return at;
}

/**
 * @brief Copies source to dest in at most limit bytes with a terminator, which a limit of 0 leaves out.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source The string to copy [BORROWS].
 * @param[in]  limit  The bytes that dest holds.
 * @return            Bytes copied, with the terminator not in the count.
 * @warning dest must be writable for limit bytes and source readable for limit minus one.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address mmgr_shim_lcpy(char *dest, const char *source, embed_address limit)
{
    if (!MMGR_SHIM_IN_PIECES || (limit <= MMGR_SHIM_PIECE))
    {
        return EMBED_CALL(cellul.copy, CatenaFinitaCfg, .src = source, .cap = mmgr_shim_piece(limit), .dst = dest);
    }
    const embed_address taken = mmgr_shim_len(source, limit - 1u);

    (void)mmgr_shim_cpy(dest, source, taken);
    dest[taken] = '\0';
    return taken;
}

EMBED_END_DECLS

#endif
