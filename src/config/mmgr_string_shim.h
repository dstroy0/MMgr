/**
 * @brief Redirects the <string.h> names onto MMgr's bounded implementations.
 *
 * @note Defines the usual <string.h> include guards. A later #include <string.h> contributes nothing.
 * @warning strcmp, strcasecmp, strncmp and strncasecmp report equality only and never order.
 * @warning An include of this header changes what those names mean for the whole translation unit.
 */
#ifndef MMGR_STRING_SHIM_H
#define MMGR_STRING_SHIM_H

/** @addtogroup mod_config
 *  @{ */

#include "cellularum_laboro/cellularum_laboro.h"
#include "config/mmgr_config.h"
#include "config/mmgr_shim_bytes.h"
#include "memoria_operor/memoria_operor.h"

/**
 * @brief Read bound applied to the <string.h> names that take no length of their own.
 *
 * @note Defaults to MMGR_CARCER_MAX, the largest confinium a string can occupy.
 * @warning strlen, strstr, strcmp and strchr stop at this many bytes even without a terminator.
 */
#ifndef MMGR_STR_MAX

#define MMGR_STR_MAX MMGR_CARCER_MAX
#endif

/**
 * @brief Claims the include guards several C libraries use for <string.h>.
 *
 * @note A later #include <string.h> then expands to nothing, and leaves these macros in place.
 * @warning A library whose guard is not among these five will still declare the real functions.
 */
#ifndef _STRING_H
#define _STRING_H 1
#endif
#ifndef _STRING_H_
#define _STRING_H_ 1
#endif
#ifndef __STRING_H__
#define __STRING_H__ 1
#endif
#ifndef _STRING_H_INCLUDED
#define _STRING_H_INCLUDED 1
#endif
#ifndef _INC_STRING
#define _INC_STRING 1
#endif

EMBED_BEGIN_DECLS

/**
 * @brief Replaces memcpy with mmgr_shim_cpy.
 *
 * @note Every argument sits in parentheses. Any expression may go in.
 */
#define memcpy(dest, source, bytes) mmgr_shim_cpy((dest), (source), (bytes))

/**
 * @brief Replaces memmove with mmgr_shim_move.
 */
#define memmove(dest, source, bytes) mmgr_shim_move((dest), (source), (bytes))

/**
 * @brief Replaces memset with mmgr_shim_set.
 */
#define memset(dest, value, bytes) mmgr_shim_set((dest), (value), (bytes))

/**
 * @brief Replaces memcmp with mmgr_shim_cmp.
 *
 * @note Retains the ordering the standard requires; the sign follows the first byte pair that differs.
 */
#define memcmp(left, right, bytes) mmgr_shim_cmp((left), (right), (bytes))

/**
 * @brief Replaces memchr with mmgr_shim_chr.
 */
#define memchr(region, value, bytes) mmgr_shim_chr((region), (value), (bytes))

/**
 * @brief Replaces strlen with a scan bounded at MMGR_STR_MAX.
 *
 * @warning Returns MMGR_STR_MAX when no terminator appears within it, and scans no further.
 */
#define strlen(text) EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = (text), .cap = MMGR_STR_MAX)

/**
 * @brief Replaces strnlen with a scan bounded at limit.
 *
 * @note Returns limit when no terminator appears within it, as strnlen does.
 */
#define strnlen(text, limit) mmgr_shim_len((text), (limit))

/**
 * @brief Replaces strstr with a case-sensitive search bounded at MMGR_STR_MAX.
 *
 * @note The cast through embed_address drops the const the backend returns, as the strstr signature requires.
 * @warning The read of both operands reaches MMGR_STR_MAX, and both must have a terminator within it.
 */
#define strstr(haystack, needle)                                                                                       \
    ((char *)(embed_address)EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = (haystack), .cap = MMGR_STR_MAX,           \
                                       .other = (needle), .other_cap = MMGR_STR_MAX, .ci = EMBED_FALSE))

/**
 * @brief Replaces strcasestr with a case-folded search bounded at MMGR_STR_MAX.
 *
 * @note Differs from the strstr shim only in that it passes ci as EMBED_TRUE.
 * @warning The read of both operands reaches MMGR_STR_MAX, and both must have a terminator within it.
 */
#define strcasestr(haystack, needle)                                                                                   \
    ((char *)(embed_address)EMBED_CALL(cellul.find, CatenaFinitaCfg, .src = (haystack), .cap = MMGR_STR_MAX,           \
                                       .other = (needle), .other_cap = MMGR_STR_MAX, .ci = EMBED_TRUE))

/**
 * @brief Replaces strcmp with an equality test bounded at MMGR_STR_MAX.
 *
 * @note Gives 0 when the two agree and 1 when they do not, and so == 0 and ! both test equality.
 * @warning Never negative and never above 1: it cannot order strings.
 */
#define strcmp(left, right)                                                                                            \
    (!EMBED_CALL(cellul.eq, CatenaFinitaCfg, .src = (left), .other = (right), .cap = MMGR_STR_MAX, .ci = EMBED_FALSE))

/**
 * @brief Replaces strcasecmp with a case-folded equality test bounded at MMGR_STR_MAX.
 *
 * @note Gives 0 when the two agree and 1 when they do not.
 * @warning Never negative and never above 1: it cannot order strings.
 */
#define strcasecmp(left, right)                                                                                        \
    (!EMBED_CALL(cellul.eq, CatenaFinitaCfg, .src = (left), .other = (right), .cap = MMGR_STR_MAX, .ci = EMBED_TRUE))

/**
 * @brief Replaces strncmp with an equality test over at max limit bytes.
 *
 * @note Gives 0 when the two agree through limit and 1 when they differ before it.
 * @warning Never negative and never above 1: it cannot order strings.
 * @warning A terminator does not end the comparison; all limit bytes must be readable in both operands.
 */
#define strncmp(left, right, limit) (mmgr_shim_diff((left), (right), (limit), EMBED_FALSE) < (limit))

/**
 * @brief Replaces strncasecmp with a case-folded equality test over at max limit bytes.
 *
 * @note Gives 0 when the two agree through limit and 1 when they differ before it.
 * @warning Never negative and never above 1: it cannot order strings.
 * @warning A terminator does not end the comparison; all limit bytes must be readable in both operands.
 */
#define strncasecmp(left, right, limit) (mmgr_shim_diff((left), (right), (limit), EMBED_TRUE) < (limit))

/**
 * @brief Replaces strlcpy with a bounded copy that always terminates unless limit is 0.
 *
 * @note Returns the bytes copied, the truncated length and not the source length.
 */
#define strlcpy(dest, source, limit) mmgr_shim_lcpy((dest), (source), (limit))

/**
 * @brief Replaces strchr with a search bounded at MMGR_STR_MAX.
 *
 * @note A value of 0 returns the address of the terminator, as strchr does.
 * @note The cast through embed_address drops the const the backend returns, as the strchr signature requires.
 * @warning The read of text reaches MMGR_STR_MAX, and so it must have a terminator within it.
 */
#define strchr(text, value)                                                                                            \
    ((char *)(embed_address)EMBED_CALL(cellul.chr, CatenaFinitaCfg, .src = (text), .cap = MMGR_STR_MAX,                \
                                       .byte = (embed_u8)(value)))

/**
 * @brief Replaces strspn with a count bounded at MMGR_STR_MAX.
 *
 * @return The bytes at the start of text that set holds.
 * @warning set must have a terminator.
 */
#define strspn(text, set) EMBED_CALL(cellul.span, CatenaFinitaCfg, .src = (text), .cap = MMGR_STR_MAX, .other = (set))

/**
 * @brief Replaces strcspn with a count bounded at MMGR_STR_MAX.
 *
 * @return The bytes at the start of text that set does not hold.
 * @warning set must have a terminator.
 */
#define strcspn(text, set)                                                                                             \
    EMBED_CALL(cellul.span_not, CatenaFinitaCfg, .src = (text), .cap = MMGR_STR_MAX, .other = (set))

/**
 * @brief Adds source after the string at dest, inside limit bytes in total.
 *
 * @param[in,out] dest       The string to extend [BORROWS].
 * @param[in]     source     The string to add [BORROWS].
 * @param[in]     limit      Bytes writable at dest, the terminator among them.
 * @param[in]     source_cap The most bytes of source to count.
 * @return                   The length of the full result, which is limit or more where the result did not fit.
 * @note Where dest has no terminator inside limit, the call writes nothing and counts dest as limit bytes.
 */
EMBED_HOST_DEVICE EMBED_INLINE embed_address mmgr_shim_lcat(char *dest, const char *source, embed_address limit,
                                                            embed_address source_cap)
{
    const embed_address at = mmgr_shim_len(dest, limit);
    // Where at is limit the room is 0, and a copy into no room writes nothing
    (void)mmgr_shim_lcpy(dest + at, source, limit - at);
    return at + mmgr_shim_len(source, source_cap);
}

/**
 * @brief Replaces strlcat with mmgr_shim_lcat, and counts source to MMGR_STR_MAX.
 *
 * @note Returns the length of the full result, as the BSD strlcat does. A return of limit or more is a cut.
 */
#define strlcat(dest, source, limit) mmgr_shim_lcat((dest), (source), (limit), MMGR_STR_MAX)

EMBED_END_DECLS

/** @} */

#endif
