/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file mmgr_call_checks.h
 * @brief The build stops on a call that leaves out a pointer which the call reads or writes.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-12-28
 *
 * @note EMBED_CALL sets each member that a caller leaves out to zero. A pointer left out is then EMBED_NULL, and
 *       its type is correct. The compiler gives no message, and the call reads address 0.
 * @note The dispatch table binds a checked entry in place of the entry. The optimizer folds the table, and the
 *       checked entry then sees the members as the caller wrote them.
 * @note The check stops only a call that the compiler knows to be wrong. A pointer that is known only at run time
 *       compiles, and MMGR_ASSERT in the entry tests it where MMGR_DEBUG_CHECKS is 1.
 * @note A correct call has the same code with the check as without it, once the checked entry is inline.
 */
#ifndef MMGR_CALL_CHECKS_H
#define MMGR_CALL_CHECKS_H

#include "embed_compiler_directives.h"
#include "embed_types.h"

/**
 * @brief Marks a declaration so that a reference to it fails the build, with a message.
 *
 * @param[in] msg_ Text the diagnostic reports, as a string literal.
 * @note Reported at the site that referenced the declaration, and so the message names what a caller did.
 *       The linker can only say what it found. This is the reason to reach for it over a token: the
 *       linker names a symbol, this names the mistake.
 * @warning The diagnostic arrives only where a reference survives to the end of compilation, and so what
 *          this marks has to be something nothing legitimately calls.
 * @warning Expands to nothing where EMBED_HAS_ATTRIBUTE(error) is 0. A reference then compiles and
 *          the misuse goes unreported.
 */
#if EMBED_HAS_ATTRIBUTE(error)
#define MMGR_ERROR_ATTR(msg_) __attribute__((error(msg_)))
#else
#define MMGR_ERROR_ATTR(msg_)
#endif

/**
 * @brief Marks a member that each call of its argument type reads, and so each caller must write.
 *
 * @note clang from version 20 on warns where a caller leaves the member out, at every level and with no optimizer. The
 *       warning is -Wuninitialized-explicit-init, which is on by default, and -Werror makes an error of it.
 * @note A member written as EMBED_NULL is written, and gives no warning.
 * @note Expands to nothing on each other compiler, and where a build sets MMGR_CALL_CHECKS to 0. The test of the knob
 *       comes before its default, which is 0 with no optimizer.
 */
#if defined(MMGR_CALL_CHECKS) && !MMGR_CALL_CHECKS
#define MMGR_WRITTEN_BY_CALLER
#elif EMBED_HAS_ATTRIBUTE(require_explicit_initialization) && defined(__clang__)
#define MMGR_WRITTEN_BY_CALLER __attribute__((require_explicit_initialization))
#else
#define MMGR_WRITTEN_BY_CALLER
#endif

/**
 * @brief 1 where the build stops on a pointer left out of a call, 0 where the tables bind the entries themselves.
 *
 * @note The default is 1 where the compiler has the error attribute and optimizes. With no optimizer, no call folds,
 *       and the check would find nothing.
 * @note A build can set 0 before this header. Each table then has the entries that MMgr defines.
 * @note The default is 0 under nvcc, whose device pass has no error attribute.
 */
#ifndef MMGR_CALL_CHECKS
#if defined(__OPTIMIZE__) && !defined(__CUDACC__) && EMBED_HAS_ATTRIBUTE(error) &&                                     \
    EMBED_HAS_BUILTIN(__builtin_constant_p)
#define MMGR_CALL_CHECKS 1
#else
#define MMGR_CALL_CHECKS 0
#endif
#endif

#if MMGR_CALL_CHECKS

/**
 * @brief The attributes of a function that marks a pointer left out.
 *
 * @param[in] msg_ Text the diagnostic reports, as a string literal.
 * @note The function does not return. The compiler otherwise assumes that it writes the arguments, and the check of
 *       the next pointer then knows nothing.
 */
#define MMGR_NOT_SET_ATTR(msg_) MMGR_ERROR_ATTR(msg_) __attribute__((noreturn))

EMBED_BEGIN_DECLS

/** @brief What a call that reads src and does not set it refers to. It has no definition. */
extern void mmgr_call_src_not_set(void) MMGR_NOT_SET_ATTR("this call reads .src, and .src is not set");

/** @brief What a call that reads other and does not set it refers to. It has no definition. */
extern void mmgr_call_other_not_set(void) MMGR_NOT_SET_ATTR("this call reads .other, and .other is not set");

/** @brief What a call that writes dst and does not set it refers to. It has no definition. */
extern void mmgr_call_dst_not_set(void) MMGR_NOT_SET_ATTR("this call writes .dst, and .dst is not set");

EMBED_END_DECLS

/**
 * @brief The linkage of a checked entry.
 *
 * @note gcc refuses a forced inline through a table at -Og, and no macro tells -Og from -O1. gcc thus gets a plain
 *       inline there, and -Og makes an ordinary call. At -Os a plain inline stays out of line, and so gcc gets the
 *       forced one, which it accepts.
 */
#if defined(__clang__) || defined(__OPTIMIZE_SIZE__)
#define MMGR_CHECKED_INLINE EMBED_INLINE
#else
#define MMGR_CHECKED_INLINE static inline
#endif

/**
 * @brief One pointer that a checked entry needs.
 *
 * @param[in] member_ The member: src, other or dst.
 * @param[in] used_   Whether the call reads or writes through the pointer. A call over 0 bytes does not.
 * @note Both tests must be known to the compiler. Where one is not, the branch goes away.
 * @note The two tests join with & and not with &&. The branch of an && hides the value from the compiler.
 */
#define MMGR_NEEDS(member_, used_)                                                                                     \
    if (__builtin_constant_p((args->member_ == EMBED_NULL) & (used_)) && ((args->member_ == EMBED_NULL) & (used_)))    \
    {                                                                                                               \
        mmgr_call_##member_##_not_set();                                                                               \
    }

/**
 * @brief Defines the checked entry of one entry.
 *
 * @param[in] ReturnType_ Return type of the entry.
 * @param[in] entry_      Name of the entry. The checked entry has `_checked` after it.
 * @param[in] CfgType_    Argument type of the entry.
 * @param[in] ...         An MMGR_NEEDS for each pointer the entry uses.
 */
#define MMGR_CHECKED_ENTRY(ReturnType_, entry_, CfgType_, ...)                                                         \
    EMBED_HOST_DEVICE MMGR_CHECKED_INLINE ReturnType_ entry_##_checked(const CfgType_ *args)                           \
    {                                                                                                                  \
        __VA_ARGS__                                                                                                    \
        return entry_(args);                                                                                           \
    }

/** @brief The same as MMGR_CHECKED_ENTRY, for an entry that returns nothing. */
#define MMGR_CHECKED_ENTRY_V(entry_, CfgType_, ...)                                                                    \
    EMBED_HOST_DEVICE MMGR_CHECKED_INLINE void entry_##_checked(const CfgType_ *args)                                  \
    {                                                                                                                  \
        __VA_ARGS__                                                                                                    \
        entry_(args);                                                                                                  \
    }

/** @brief What a dispatch table binds for an entry: its checked entry. */
#define MMGR_BOUND(entry_) entry_##_checked

#else

#define MMGR_CHECKED_ENTRY(ReturnType_, entry_, CfgType_, ...)
#define MMGR_CHECKED_ENTRY_V(entry_, CfgType_, ...)

/** @brief What a dispatch table binds for an entry: the entry itself. */
#define MMGR_BOUND(entry_) entry_

#endif

#endif
