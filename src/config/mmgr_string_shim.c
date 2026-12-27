/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file mmgr_string_shim.c
 * @brief memset, memcpy, memmove and memcmp as symbols over memor, and the string functions of the C standard over
 *        cellul.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-11-23
 *
 * @note A compiler writes a call to memset, memcpy, memmove or memcmp where no source names one: for a copy of a
 *       struct, for the zero members of a literal, and for a loop that it recognizes. The macros of
 *       mmgr_string_shim.h do not reach such a call. These definitions do, and so a program with no C library links.
 * @note Each memory definition is one call of memor, as each mmgr_shim_ function of mmgr_string_shim.h is.
 * @note A program can link code that another compiler built against the C standard, as a vendor library is. That code
 *       calls strlen, strcmp and the rest by name. So the string definitions here keep each contract of the standard,
 *       the order of strcmp and the return of strlcpy among them. The macros of mmgr_string_shim.h keep their own
 *       contracts for a source that includes them.
 * @note Each string definition finds the length with cellul.len, which reads a word at a time. A bound of SHIM_NO_LIMIT
 *       counts as no bound, because cellul.len adds the bound to no address.
 * @note Under gcc and clang each definition is strong. GNU ld for PE-COFF leaves a call from another object to a
 *       weak definition of these names unresolved. Under MSVC each body has the name with _default after it, and the
 *       linker's alternate name points the name at it, as EMBED_WEAK_DEFAULT says.
 * @note The target of this file is opt in: mmgr_<env> does not link it. A suite that checks MMgr against the C
 *       library links the C library's names, and these definitions would take them first.
 * @note The target of this file has no LTO. The code generator writes its calls to these names after LTO chose
 *       what to keep, and an LTO that saw no call to them drops them from the image.
 * @note harness.py nolibc holds that the code of each definition calls none of the four names again.
 * @warning This file includes no <string.h> and not mmgr_string_shim.h. The macros of that header would rename
 *          the definitions here.
 */
#include "ascii_persona_bitorum/ascii_persona_bitorum.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "config/mmgr_shim_bytes.h"
#include "memoria_operor/memoria_operor.h"

EMBED_BEGIN_DECLS

/**
 * @brief Asserts that the count which sizeof gives is as wide as a pointer.
 *
 * @note A compiler calls these names with a count of that width. A target where the two differ gets no shim from this
 *       file, and no count is read at the wrong width.
 */
EMBED_STATIC_ASSERT(EMBED_SIZEOF(EMBED_SIZEOF(0)) == EMBED_SIZEOF(embed_address),
                    "the counts of the C standard's names are not as wide as embed_address on this target");

/** @brief A limit that bounds nothing, for a string whose terminator is its bound. */
#define SHIM_NO_LIMIT ((embed_address) ~(embed_address)0u)

/**
 * @brief Fills bytes of dest with the low byte of value, as the C standard's memset does.
 *
 * @param[out] dest  Destination [BORROWS].
 * @param[in]  value The fill, of which the low eight bits count.
 * @param[in]  bytes Bytes to write.
 * @return           dest [BORROWS].
 * @note The types are the C standard's, and not the project's, since a compiler calls this name with them.
 * @warning dest must be writable for bytes.
 */
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memset)(void *dest, int value, embed_address bytes);

/**
 * @brief Copies bytes from source to dest, as the C standard's memcpy does.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source Source [BORROWS].
 * @param[in]  bytes  Bytes to copy.
 * @return            dest [BORROWS].
 * @warning The two regions must not overlap.
 */
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memcpy)(void *dest, const void *source, embed_address bytes);

/**
 * @brief Copies bytes from source to dest, the regions free to overlap, as the C standard's memmove does.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source Source [BORROWS].
 * @param[in]  bytes  Bytes to copy.
 * @return            dest [BORROWS].
 * @note A destination at or below the source takes memor.move_down, and one above it takes memor.move_up, as
 *       mmgr_shim_move does.
 */
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memmove)(void *dest, const void *source, embed_address bytes);

/**
 * @brief Orders bytes of left against right, as the C standard's memcmp does.
 *
 * @param[in] left  First region [BORROWS].
 * @param[in] right Second region [BORROWS].
 * @param[in] bytes Bytes to compare.
 * @return          The difference of the first byte pair that differs, 0 where every byte matches.
 * @warning Both regions must be readable for bytes rounded up to a whole word, as memor.cmp reads them.
 */
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(memcmp)(const void *left, const void *right, embed_address bytes);

/**
 * @brief Counts the bytes of text before its terminator, as the C standard's strlen does.
 *
 * @param[in] text The string [BORROWS].
 * @return         The bytes before the terminator.
 * @warning text must have a terminator. The read of the last word reaches past it, inside the same aligned word.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlen)(const char *text);

/**
 * @brief Counts the bytes of text before its terminator, at most limit, as the C standard's strnlen does.
 *
 * @param[in] text  The string [BORROWS].
 * @param[in] limit The most bytes to count.
 * @return          The bytes before the terminator, or limit where no terminator comes first.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strnlen)(const char *text, embed_address limit);

/**
 * @brief Orders the string left against the string right, as the C standard's strcmp does.
 *
 * @param[in] left  First string [BORROWS].
 * @param[in] right Second string [BORROWS].
 * @return          The difference of the first byte pair that differs, as unsigned bytes. 0 where the strings match.
 * @note The compare covers the shorter string and its terminator. The terminator then differs from the byte of the
 *       longer string, and so a prefix orders first.
 */
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strcmp)(const char *left, const char *right);

/**
 * @brief Orders at most limit bytes of left against right, as the C standard's strncmp does.
 *
 * @param[in] left  First string [BORROWS].
 * @param[in] right Second string [BORROWS].
 * @param[in] limit The most bytes to compare.
 * @return          The difference of the first byte pair that differs, as unsigned bytes. 0 where they match.
 */
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strncmp)(const char *left, const char *right, embed_address limit);

/**
 * @brief Finds the first byte of text that equals value, as the C standard's strchr does.
 *
 * @param[in] text  The string [BORROWS].
 * @param[in] value The byte to find, of which the low eight bits count.
 * @return          The address of the byte, or EMBED_NULL where it does not come before the terminator [BORROWS].
 * @note A value of 0 finds the terminator.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strchr)(const char *text, int value);

/**
 * @brief Copies source to dest and fills dest with zeros to limit, as the C standard's strncpy does.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source The string to copy [BORROWS].
 * @param[in]  limit  The bytes to write at dest.
 * @return            dest [BORROWS].
 * @warning dest has no terminator where source has limit bytes or more before its terminator.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strncpy)(char *dest, const char *source, embed_address limit);

/**
 * @brief Copies source to dest in at most limit bytes with a terminator, as the BSD strlcpy does.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source The string to copy [BORROWS].
 * @param[in]  limit  The bytes that dest holds.
 * @return            The length of source. A value of limit or more tells the caller that the copy cut source.
 * @note A limit of 0 writes nothing.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlcpy)(char *dest, const char *source, embed_address limit);

/**
 * @brief Adds source after the string at dest, as the C standard's strcat does.
 *
 * @param[in,out] dest   The string to extend [BORROWS].
 * @param[in]     source The string to add [BORROWS].
 * @return               dest [BORROWS].
 * @warning dest must have room for both strings and one terminator.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcat)(char *dest, const char *source);

/**
 * @brief Copies source and its terminator to dest, as the C standard's strcpy does.
 *
 * @param[out] dest   Destination [BORROWS].
 * @param[in]  source The string to copy [BORROWS].
 * @return            dest [BORROWS].
 * @warning dest must have room for source and its terminator.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcpy)(char *dest, const char *source);

/**
 * @brief Finds the last byte of text that equals value, as the C standard's strrchr does.
 *
 * @param[in] text  The string [BORROWS].
 * @param[in] value The byte to find, of which the low eight bits count.
 * @return          The address of the byte, or EMBED_NULL where it does not come before the terminator [BORROWS].
 * @note A value of 0 finds the terminator.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strrchr)(const char *text, int value);

/**
 * @brief Finds the first place in haystack where needle starts, as the C standard's strstr does.
 *
 * @param[in] haystack The string to search [BORROWS].
 * @param[in] needle   The string to find [BORROWS].
 * @return             The address in haystack, or EMBED_NULL where needle does not occur [BORROWS].
 * @note An empty needle finds the start of haystack.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strstr)(const char *haystack, const char *needle);

/**
 * @brief Sets bytes of dest to zero, as the BSD bzero does.
 *
 * @param[out] dest  Destination [BORROWS].
 * @param[in]  bytes Bytes to write.
 */
EMBED_HOST_DEVICE void EMBED_WEAK_NAME(bzero)(void *dest, embed_address bytes);

/**
 * @brief Finds the first byte of region that equals value, as the C standard's memchr does.
 *
 * @param[in] region Bytes to search [BORROWS].
 * @param[in] value  The byte to find, of which the low eight bits count.
 * @param[in] bytes  Bytes to search.
 * @return           The address of the byte, or EMBED_NULL where it does not occur [BORROWS].
 */
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memchr)(const void *region, int value, embed_address bytes);

/**
 * @brief Counts the bytes at the start of text that set holds, as the C standard's strspn does.
 *
 * @param[in] text The string [BORROWS].
 * @param[in] set  The bytes to accept, as a string [BORROWS].
 * @return         The count of bytes before the first one that set does not hold, or before the terminator.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strspn)(const char *text, const char *set);

/**
 * @brief Counts the bytes at the start of text that set does not hold, as the C standard's strcspn does.
 *
 * @param[in] text The string [BORROWS].
 * @param[in] set  The bytes to stop at, as a string [BORROWS].
 * @return         The count of bytes before the first one that set holds, or before the terminator.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strcspn)(const char *text, const char *set);

/**
 * @brief Adds source after the string at dest, inside limit bytes in total, as the BSD strlcat does.
 *
 * @param[in,out] dest   The string to extend [BORROWS].
 * @param[in]     source The string to add [BORROWS].
 * @param[in]     limit  Bytes writable at dest, the terminator among them.
 * @return               The length of the full result, which is limit or more where the result did not fit.
 * @note Where dest has no terminator inside limit, the call writes nothing and counts dest as limit bytes.
 */
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlcat)(char *dest, const char *source, embed_address limit);

/**
 * @brief Finds the first place in haystack where needle starts, in any case, as the GNU strcasestr does.
 *
 * @param[in] haystack The string to search [BORROWS].
 * @param[in] needle   The string to find [BORROWS].
 * @return             The address in haystack, or EMBED_NULL where needle does not occur [BORROWS].
 * @note An empty needle finds the start of haystack. Only the ASCII letters fold.
 */
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcasestr)(const char *haystack, const char *needle);

/**
 * @brief Orders two strings with their case folded, as the POSIX strcasecmp does.
 *
 * @param[in] left  The left string [BORROWS].
 * @param[in] right The right string [BORROWS].
 * @return          Below 0, 0 or above 0, as left sorts before right, equals it or sorts after it.
 * @note The order is that of the lower case bytes, read unsigned. Only the ASCII letters fold.
 */
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strcasecmp)(const char *left, const char *right);

/**
 * @brief Orders at most limit bytes of two strings with their case folded, as the POSIX strncasecmp does.
 *
 * @param[in] left  The left string [BORROWS].
 * @param[in] right The right string [BORROWS].
 * @param[in] limit The most bytes to compare.
 * @return          Below 0, 0 or above 0, as left sorts before right, equals it or sorts after it.
 * @note The order is that of the lower case bytes, read unsigned. Only the ASCII letters fold.
 */
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strncasecmp)(const char *left, const char *right, embed_address limit);

EMBED_WEAK_DEFAULT(memset)
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memset)(void *dest, int value, embed_address bytes)
{
    // Explicit cast narrows the fill to the byte that the standard says each write takes
    return mmgr_shim_set(dest, (embed_iword)(embed_u8)value, bytes);
}

EMBED_WEAK_DEFAULT(memcpy)
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memcpy)(void *dest, const void *source, embed_address bytes)
{
    return mmgr_shim_cpy(dest, source, bytes);
}

EMBED_WEAK_DEFAULT(memmove)
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memmove)(void *dest, const void *source, embed_address bytes)
{
    return mmgr_shim_move(dest, source, bytes);
}

EMBED_WEAK_DEFAULT(memcmp)
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(memcmp)(const void *left, const void *right, embed_address bytes)
{
    // Explicit cast narrows the difference of two bytes, which lies from -255 to 255, to the int of the standard
    return (int)mmgr_shim_cmp(left, right, bytes);
}

EMBED_WEAK_DEFAULT(strlen)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlen)(const char *text)
{
    return mmgr_shim_len(text, SHIM_NO_LIMIT);
}

EMBED_WEAK_DEFAULT(strnlen)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strnlen)(const char *text, embed_address limit)
{
    return mmgr_shim_len(text, limit);
}

EMBED_WEAK_DEFAULT(strcmp)
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strcmp)(const char *left, const char *right)
{
    const embed_address left_length = mmgr_shim_len(left, SHIM_NO_LIMIT);
    // The count of right stops one byte past the length of left, since no byte after that changes the order
    const embed_address right_length = mmgr_shim_len(right, left_length + 1u);
    const embed_address shorter = (left_length < right_length) ? left_length : right_length;
    // Explicit cast narrows the difference of two bytes, which lies from -255 to 255, to the int of the standard
    return (int)mmgr_shim_cmp(left, right, shorter + 1u);
}

EMBED_WEAK_DEFAULT(strncmp)
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strncmp)(const char *left, const char *right, embed_address limit)
{
    const embed_address left_length = mmgr_shim_len(left, limit);
    const embed_address right_length = mmgr_shim_len(right, limit);
    const embed_address shorter = (left_length < right_length) ? left_length : right_length;
    // A terminator inside the limit ends the compare after it. Otherwise the compare covers the whole limit
    const embed_address compared = (shorter < limit) ? shorter + 1u : limit;
    // Explicit cast narrows the difference of two bytes, which lies from -255 to 255, to the int of the standard
    return (int)mmgr_shim_cmp(left, right, compared);
}

EMBED_WEAK_DEFAULT(strchr)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strchr)(const char *text, int value)
{
    embed_address at = 0u;
    const char *found = EMBED_NULL;
    embed_bool more = EMBED_TRUE;

    while ((found == EMBED_NULL) && more)
    {
        const embed_word piece = mmgr_shim_piece(SHIM_NO_LIMIT);

        // Explicit cast narrows the value to the byte that the standard compares
        found = EMBED_CALL(cellul.chr, CatenaFinitaCfg, .src = text + at, .cap = piece, .byte = (embed_u8)value);
        // a piece with no terminator in it has another after it
        more = MMGR_SHIM_IN_PIECES && (found == EMBED_NULL) &&
               (EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text + at, .cap = piece) == piece);
        at += piece;
    }
    // Explicit cast drops the const of the result, as the signature of the standard requires
    return (char *)(embed_address)found;
}

EMBED_WEAK_DEFAULT(strncpy)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strncpy)(char *dest, const char *source, embed_address limit)
{
    const embed_address taken = mmgr_shim_len(source, limit);
    (void)mmgr_shim_cpy(dest, source, taken);
    (void)mmgr_shim_set(dest + taken, 0, limit - taken);
    return dest;
}

EMBED_WEAK_DEFAULT(strlcpy)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlcpy)(char *dest, const char *source, embed_address limit)
{
    const embed_address copied = mmgr_shim_lcpy(dest, source, limit);
    // The rest of source, past the bytes that the copy took. The sum is the length of source
    return copied + mmgr_shim_len(source + copied, SHIM_NO_LIMIT);
}

EMBED_WEAK_DEFAULT(strcat)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcat)(char *dest, const char *source)
{
    const embed_address at = mmgr_shim_len(dest, SHIM_NO_LIMIT);
    const embed_address added = mmgr_shim_len(source, SHIM_NO_LIMIT);
    // The copy takes the terminator of source too
    (void)mmgr_shim_cpy(dest + at, source, added + 1u);
    return dest;
}

EMBED_WEAK_DEFAULT(strcpy)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcpy)(char *dest, const char *source)
{
    const embed_address length = mmgr_shim_len(source, SHIM_NO_LIMIT);
    // The copy takes the terminator of source too
    (void)mmgr_shim_cpy(dest, source, length + 1u);
    return dest;
}

EMBED_WEAK_DEFAULT(strrchr)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strrchr)(const char *text, int value)
{
    // The extent covers the terminator, and so a value of 0 finds it. The pieces go from the end down
    embed_address left = mmgr_shim_len(text, SHIM_NO_LIMIT) + 1u;
    const char *found = EMBED_NULL;

    do
    {
        const embed_word piece = mmgr_shim_piece(left);

        left -= piece;
        // Explicit cast narrows the value to the byte that the standard compares
        found = EMBED_CALL(cellul.chr_last, CatenaFinitaCfg, .src = text + left, .cap = piece, .byte = (embed_u8)value);
    } while (MMGR_SHIM_IN_PIECES && (found == EMBED_NULL) && (left != 0u));
    // Explicit cast drops the const of the result, as the signature of the standard requires
    return (char *)(embed_address)found;
}

/**
 * @brief Orders bytes bytes of two regions with their case folded.
 *
 * @param[in] left  The left bytes [BORROWS].
 * @param[in] right The right bytes [BORROWS].
 * @param[in] bytes Bytes to compare.
 * @return          The difference of the first two lower case bytes that differ, or 0.
 * @note cellul.diff loads its last short word whole, and that load can pass the end of a string. So diff takes the
 *       whole words here, and the bytes after them go through two words of this call.
 */
EMBED_HOST_DEVICE EMBED_INLINE int shim_order_folded(const char *left, const char *right, embed_address bytes)
{
    const embed_address whole = (bytes / EMBED_SIZEOF(embed_word)) * EMBED_SIZEOF(embed_word);
    embed_word left_rest = 0u;
    embed_word right_rest = 0u;
    // Explicit casts read each word as the bytes that the copy puts there
    const char *left_from = (const char *)&left_rest;
    const char *right_from = (const char *)&right_rest;
    embed_address extent = EMBED_SIZEOF(embed_word);
    embed_address at = mmgr_shim_diff(left, right, whole, EMBED_TRUE);
    if (at != whole)
    {
        left_from = left;
        right_from = right;
        extent = whole;
    }
    else
    {
        (void)mmgr_shim_cpy(&left_rest, left + whole, bytes - whole);
        (void)mmgr_shim_cpy(&right_rest, right + whole, bytes - whole);
        at = mmgr_shim_diff(left_from, right_from, extent, EMBED_TRUE);
    }
    if (at == extent)
    {
        return 0;
    }
    // Explicit casts read each byte unsigned, as the order does, then widen the two so the difference has a sign
    return (int)EMBED_CALL(ascii.lower, AsciiCfg, .byte = (embed_u8)left_from[at]) -
           (int)EMBED_CALL(ascii.lower, AsciiCfg, .byte = (embed_u8)right_from[at]);
}

/**
 * @brief Finds the first place in haystack where needle starts.
 *
 * @param[in] haystack The string to search [BORROWS].
 * @param[in] needle   The string to find [BORROWS].
 * @param[in] ci       EMBED_TRUE to fold the ASCII letters.
 * @return             The address in haystack, or EMBED_NULL where needle does not occur [BORROWS].
 * @note find bounds itself by the extents and not by the terminators. So each string gives its exact length.
 * @note The search takes a head of the needle that half a piece holds, in windows of one piece. Two windows share a
 *       head less one byte, and so no place lies between them. The rest of a longer needle goes through a compare.
 */
EMBED_HOST_DEVICE EMBED_INLINE char *shim_found(const char *haystack, const char *needle, embed_bool ci)
{
    const embed_address haystack_length = mmgr_shim_len(haystack, SHIM_NO_LIMIT);
    const embed_address needle_length = mmgr_shim_len(needle, SHIM_NO_LIMIT);
    const embed_bool whole = !MMGR_SHIM_IN_PIECES || (needle_length <= (MMGR_SHIM_PIECE / 2u));
    // Explicit cast narrows a count that half a piece bounds, or that the word holds
    const embed_word head = (embed_word)(whole ? needle_length : (MMGR_SHIM_PIECE / 2u));
    embed_address at = 0u;

    if (needle_length == 0u)
    {
        // Explicit cast drops the const of the result, as the signature of the standard requires
        return (char *)(embed_address)haystack;
    }
    while ((haystack_length - at) >= needle_length)
    {
        const embed_word window = mmgr_shim_piece(haystack_length - at);
        const char *const found = EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = haystack + at, .cap = window,
                                             .other = needle, .other_cap = head, .other_len = head, .ci = ci);

        if (!MMGR_SHIM_IN_PIECES || ((found != EMBED_NULL) && whole))
        {
            // Explicit cast drops the const of the result, as the signature of the standard requires
            return (char *)(embed_address)found;
        }
        if (found != EMBED_NULL)
        {
            // Explicit cast reads the distance inside haystack, which is not below 0
            at = (embed_address)(found - haystack);
            if (((haystack_length - at) >= needle_length) &&
                (mmgr_shim_diff(found + head, needle + head, needle_length - head, ci) == (needle_length - head)))
            {
                // Explicit cast drops the const of the result, as the signature of the standard requires
                return (char *)(embed_address)found;
            }
            at += 1u;
        }
        else if (window == (haystack_length - at))
        {
            return EMBED_NULL;
        }
        else
        {
            at += (embed_address)window - (head - 1u);
        }
    }
    return EMBED_NULL;
}

EMBED_WEAK_DEFAULT(strstr)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strstr)(const char *haystack, const char *needle)
{
    return shim_found(haystack, needle, EMBED_FALSE);
}

EMBED_WEAK_DEFAULT(bzero)
EMBED_HOST_DEVICE void EMBED_WEAK_NAME(bzero)(void *dest, embed_address bytes)
{
    (void)mmgr_shim_set(dest, 0, bytes);
}

EMBED_WEAK_DEFAULT(memchr)
EMBED_HOST_DEVICE void *EMBED_WEAK_NAME(memchr)(const void *region, int value, embed_address bytes)
{
    // Explicit cast narrows the value to the byte that the standard compares
    return mmgr_shim_chr(region, (embed_iword)(embed_u8)value, bytes);
}

EMBED_WEAK_DEFAULT(strspn)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strspn)(const char *text, const char *set)
{
    const embed_word piece = mmgr_shim_piece(SHIM_NO_LIMIT);
    embed_address at = 0u;
    embed_word taken = 0u;

    do
    {
        taken = EMBED_CALL(cellul.span, CatenaFinitaCfg, .src = text + at, .cap = piece, .other = set);
        at += taken;
    } while (MMGR_SHIM_IN_PIECES && (taken == piece));
    return at;
}

EMBED_WEAK_DEFAULT(strcspn)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strcspn)(const char *text, const char *set)
{
    const embed_word piece = mmgr_shim_piece(SHIM_NO_LIMIT);
    embed_address at = 0u;
    embed_word taken = 0u;

    do
    {
        taken = EMBED_CALL(cellul.span_not, CatenaFinitaCfg, .src = text + at, .cap = piece, .other = set);
        at += taken;
    } while (MMGR_SHIM_IN_PIECES && (taken == piece));
    return at;
}

EMBED_WEAK_DEFAULT(strlcat)
EMBED_HOST_DEVICE embed_address EMBED_WEAK_NAME(strlcat)(char *dest, const char *source, embed_address limit)
{
    const embed_address at = mmgr_shim_len(dest, limit);
    // Where at is limit the room is 0, and a copy into no room writes nothing
    (void)mmgr_shim_lcpy(dest + at, source, limit - at);
    return at + mmgr_shim_len(source, SHIM_NO_LIMIT);
}

EMBED_WEAK_DEFAULT(strcasestr)
EMBED_HOST_DEVICE char *EMBED_WEAK_NAME(strcasestr)(const char *haystack, const char *needle)
{
    return shim_found(haystack, needle, EMBED_TRUE);
}

EMBED_WEAK_DEFAULT(strcasecmp)
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strcasecmp)(const char *left, const char *right)
{
    const embed_address left_length = mmgr_shim_len(left, SHIM_NO_LIMIT);
    // The count of right stops one byte past the length of left, since no byte after that changes the order
    const embed_address right_length = mmgr_shim_len(right, left_length + 1u);
    const embed_address shorter = (left_length < right_length) ? left_length : right_length;
    return shim_order_folded(left, right, shorter + 1u);
}

EMBED_WEAK_DEFAULT(strncasecmp)
EMBED_HOST_DEVICE int EMBED_WEAK_NAME(strncasecmp)(const char *left, const char *right, embed_address limit)
{
    const embed_address left_length = mmgr_shim_len(left, limit);
    const embed_address right_length = mmgr_shim_len(right, limit);
    const embed_address shorter = (left_length < right_length) ? left_length : right_length;
    // A terminator inside the limit ends the compare after it. Otherwise the compare covers the whole limit
    const embed_address compared = (shorter < limit) ? shorter + 1u : limit;
    return shim_order_folded(left, right, compared);
}

EMBED_END_DECLS
