/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file mmgr_stdio_shim.h
 * @brief snprintf and sprintf as function-like macros over verba_forma, for a program with no C library.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-03
 *
 * @note Each macro puts a type tag on each argument at compile time, through MMGR_FORMA_ARGUMENTS. The call
 *       references no snprintf and no sprintf, and no variable argument list exists at any point.
 * @note This header includes no header of the C library. It defines the usual <stdio.h> include guards, as
 *       mmgr_string_shim.h does for <string.h>. A later include of <stdio.h> adds nothing that could hide these
 *       macros. A unit that needs FILE includes <stdio.h> ahead of this header.
 * @note The macros keep the contract of the C standard: the bytes of the whole output come back, and snprintf
 *       writes at max capacity minus one bytes and a terminator.
 * @note A call with parentheses around the name, as (snprintf)(...), names a function and no macro, because a
 *       function-like macro expands only where a ( comes next.
 * @note A C++ unit gets no macro here. C++ has no _Generic and no compound literal of an array.
 * @warning An include of this header changes what those names mean for the whole translation unit.
 */
#ifndef MMGR_STDIO_SHIM_H
#define MMGR_STDIO_SHIM_H

#include "verba_scribo/verba_forma.h"
#include "verba_scribo/verba_linea.h"

/**
 * @brief Claims the include guards several C libraries use for <stdio.h>.
 *
 * @note A later #include <stdio.h> then expands to nothing, and leaves these macros in place.
 * @warning A library whose guard is not among these five still declares the real functions.
 */
#ifndef _STDIO_H
#define _STDIO_H 1
#endif
#ifndef _STDIO_H_
#define _STDIO_H_ 1
#endif
#ifndef __STDIO_H__
#define __STDIO_H__ 1
#endif
#ifndef _STDIO_H_INCLUDED
#define _STDIO_H_INCLUDED 1
#endif
#ifndef _INC_STDIO
#define _INC_STDIO 1
#endif

/**
 * @brief Writes a format to the line of a text, terminates the text, and answers as snprintf answers.
 *
 * @param[in] args The line over the text, the format and its arguments [BORROWS].
 * @return         Bytes of the whole output, or -1 where that count passes the most an int holds.
 */
EMBED_HOST_DEVICE EMBED_INLINE int mmgr_shim_text_format(const VerbaFormaCfg *args)
{
    const embed_word output_length = mmgr_line_format(args);

    (void)mmgr_line_finish(args->line);
    // Explicit cast narrows a count that this line holds at the most an int holds
    return ((embed_u64)output_length > (embed_u64)(~0u >> 1)) ? -1 : (int)output_length;
}

#if !defined(__cplusplus)
#undef snprintf
#undef sprintf

/**
 * @brief Writes a format to text, at max capacity_ bytes with the terminator, as the C standard's snprintf does.
 *
 * @param[out] text_     The text, or EMBED_NULL where capacity_ is 0 [BORROWS].
 * @param[in]  capacity_ Bytes writable at text_.
 * @param[in]  ...       The format, then at max twenty-three arguments. The macro evaluates each one time.
 * @return               Bytes of the whole output, as an int.
 */
#define snprintf(text_, capacity_, ...)                                                                                \
    EMBED_CALL(mmgr_shim_text_format, VerbaFormaCfg, .line = &(VerbaLinea){(text_), (capacity_), 0u, EMBED_NULL, EMBED_NULL, 0u},  \
               MMGR_FORMA_ARGUMENTS(__VA_ARGS__))

/**
 * @brief Writes a format to text with no bound, as the C standard's sprintf does.
 *
 * @param[out] text_ The text [BORROWS].
 * @param[in]  ...   The format, then at max twenty-three arguments. The macro evaluates each one time.
 * @return           Bytes of the output, as an int.
 * @warning text_ must hold the whole output and its terminator, as the C standard's sprintf requires.
 */
#define sprintf(text_, ...)                                                                                            \
    EMBED_CALL(mmgr_shim_text_format, VerbaFormaCfg, .line = &(VerbaLinea){(text_), MMGR_WORD_MAX, 0u, EMBED_NULL, EMBED_NULL, 0u},     \
               MMGR_FORMA_ARGUMENTS(__VA_ARGS__))
#endif

#endif
