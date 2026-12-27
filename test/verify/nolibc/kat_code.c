/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file kat_code.c
 * @brief The known answer of harness.py nolibc whose image links and still calls a name of the C library.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note The file defines strtol itself, so no symbol is undefined and the image links. Only the code stage, which
 *       reads the calls in the disassembly of the image, can name the call.
 */
long strtol(const char *text, char **end, int base);

long kat_code_parse(const char *text);

__attribute__((noinline)) long strtol(const char *text, char **end, int base)
{
    (void)end;
    return (long)text[0] * (long)base;
}

long kat_code_parse(const char *text)
{
    return strtol(text, (char **)0, (int)text[1]) + 1L;
}
