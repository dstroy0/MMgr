/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file shim_program.c
 * @brief A program that uses each macro of the three shim headers, for harness.py nolibc.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-26
 *
 * @note A macro has no code until a program uses it. The check compiles this file with src/, and so its stages read
 *       the code that each macro gives.
 * @note Each function uses one macro, so a finding names the macro at fault.
 */
#define MMGR_STR_MAX 64u

#include "mmgr_stdio_shim.h"
#include "mmgr_strdup_shim.h"
#include "mmgr_string_shim.h"

ParsMemoriaeInternae(work, 4096);
LocusCarcerum(prison, MMGR_MINIMUM_SECURITY(work));

#define PROGRAM_OWNERS(owner_) owner_(vendor, "vendor")
MMGR_OWNERS(PROGRAM_OWNERS)

MMGR_STRDUP_SYMBOLS(prison.work, vendor)

void *program_memcpy(void *dest, const void *source, embed_word bytes);
void *program_memmove(void *dest, const void *source, embed_word bytes);
void *program_memset(void *dest, int value, embed_word bytes);
embed_iword program_memcmp(const void *left, const void *right, embed_word bytes);
void *program_memchr(const void *region, int value, embed_word bytes);
embed_word program_strlen(const char *text);
embed_word program_strnlen(const char *text, embed_word limit);
char *program_strstr(const char *haystack, const char *needle);
char *program_strcasestr(const char *haystack, const char *needle);
int program_strcmp(const char *left, const char *right);
int program_strcasecmp(const char *left, const char *right);
int program_strncmp(const char *left, const char *right, embed_word limit);
int program_strncasecmp(const char *left, const char *right, embed_word limit);
embed_word program_strlcpy(char *dest, const char *source, embed_word limit);
char *program_strchr(const char *text, int value);
embed_word program_strspn(const char *text, const char *set);
embed_word program_strcspn(const char *text, const char *set);
embed_word program_strlcat(char *dest, const char *source, embed_word limit);
int program_snprintf(char *text, embed_word capacity, int number, const char *word);
int program_sprintf(char *text, int number, const char *word);

void *program_memcpy(void *dest, const void *source, embed_word bytes)
{
    return memcpy(dest, source, bytes);
}

void *program_memmove(void *dest, const void *source, embed_word bytes)
{
    return memmove(dest, source, bytes);
}

void *program_memset(void *dest, int value, embed_word bytes)
{
    return memset(dest, value, bytes);
}

embed_iword program_memcmp(const void *left, const void *right, embed_word bytes)
{
    return memcmp(left, right, bytes);
}

void *program_memchr(const void *region, int value, embed_word bytes)
{
    return memchr(region, value, bytes);
}

embed_word program_strlen(const char *text)
{
    return strlen(text);
}

embed_word program_strnlen(const char *text, embed_word limit)
{
    return strnlen(text, limit);
}

char *program_strstr(const char *haystack, const char *needle)
{
    return strstr(haystack, needle);
}

char *program_strcasestr(const char *haystack, const char *needle)
{
    return strcasestr(haystack, needle);
}

int program_strcmp(const char *left, const char *right)
{
    return strcmp(left, right);
}

int program_strcasecmp(const char *left, const char *right)
{
    return strcasecmp(left, right);
}

int program_strncmp(const char *left, const char *right, embed_word limit)
{
    return strncmp(left, right, limit);
}

int program_strncasecmp(const char *left, const char *right, embed_word limit)
{
    return strncasecmp(left, right, limit);
}

embed_word program_strlcpy(char *dest, const char *source, embed_word limit)
{
    return strlcpy(dest, source, limit);
}

char *program_strchr(const char *text, int value)
{
    return strchr(text, value);
}

embed_word program_strspn(const char *text, const char *set)
{
    return strspn(text, set);
}

embed_word program_strcspn(const char *text, const char *set)
{
    return strcspn(text, set);
}

embed_word program_strlcat(char *dest, const char *source, embed_word limit)
{
    return strlcat(dest, source, limit);
}

int program_snprintf(char *text, embed_word capacity, int number, const char *word)
{
    return snprintf(text, capacity, "%d %s", number, word);
}

int program_sprintf(char *text, int number, const char *word)
{
    return sprintf(text, "%d %s", number, word);
}
