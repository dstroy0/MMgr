/* MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
 * SPDX-License-Identifier: AGPL-3.0-or-later OR LicenseRef-Commercial OR LicenseRef-Educational
 *
 * Every use falls under AGPL-3.0-or-later unless you hold explicit permission, which is either a
 * negotiated commercial licensing contract or an educator's license issued to you personally.
 */
/**
 * @file endian.c
 * @brief Reads and writes of one to eight bytes, little endian and big endian whatever the host.
 * @author dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
 * @date 2026-08-29
 *
 * @note endian_put and endian_get move bytes in the host's own order, through proximus_operor, at the widest
 *       step the count allows. endian_rev turns that into the other order. EMBED_BIG_ENDIAN decides which of
 *       the two each named order is, in the le and be entries, and so the le entries are little endian on
 *       each host and the be entries big endian.
 * @note One reversal serves both orders: endian_rev reverses whatever it receives and carries no order
 *       of its own.
 */
#include "endian/endian.h"
#include "proximus_operor/proximus_operor.h"

/**
 * @brief Arguments for the endian backends.
 *
 * @note Mirrors EndianCfg with the top-level const dropped from every member. The src member retains the const on
 *       what it points at, and so nothing here writes through it.
 * @note endian_put reads dst, val and width. endian_get reads src and width. endian_rev reads val and
 *       width. EMBED_CALL zeroes the members a call does not receive.
 */
typedef struct
{
    uint8_t *dst;            /**< Destination for the write calls [BORROWS]. */
    const uint8_t *src;      /**< Source for the read calls [BORROWS]. */
    uint64_t val;            /**< Value to write, or the value to reverse. */
    mmgr_endian_width width; /**< Bytes the call moves, 1 through 8. A width with the 8 bit set moves eight. */
} EndianCtx;

/**
 * @brief Writes args->width bytes of args->val to args->dst in the target's own order.
 *
 * @param[in,out] args Destination, value and width [BORROWS].
 * @note The width selects the stores: eight is one store, seven is three, and only an odd last byte is
 *       ever written alone. A constant width folds to its stores at build time.
 * @note A little endian host stores the low bytes first and shifts the rest down after each store. A big
 *       endian host stores the high bytes first, each store taken from the top of what is left. Both put
 *       the bytes where one store of the whole width would put them.
 * @warning A width with the 8 bit set writes eight bytes. A width of 0 writes nothing.
 * @warning args->dst must be writable for args->width bytes. Nothing checks it here, and nothing checks
 *          it in proximus_operor either, where the store is a plain dereference.
 */
EMBED_HOST_DEVICE EMBED_INLINE void endian_put(const EndianCtx *args)
{
    if ((args->width & 8u) != 0u)
    {
        EMBED_CALL(proxim.put64, ProximusCfg, .dst = args->dst, .val = args->val);
        return;
    }

    // The cursor and the value advance on lines of their own after each store. So neither is a side
    // effect of the store that reads them
    uint8_t *at = args->dst;
#if EMBED_BIG_ENDIAN
    // The bits still to store, counted from the low end. Each store takes the top of them
    size_t left = 8u * (size_t)args->width;

    if ((args->width & 4u) != 0u)
    {
        left -= 32u;
        EMBED_CALL(proxim.put32, ProximusCfg, .dst = at, .val = args->val >> left);
        at += 4;
    }
    if ((args->width & 2u) != 0u)
    {
        left -= 16u;
        EMBED_CALL(proxim.put16, ProximusCfg, .dst = at, .val = args->val >> left);
        at += 2;
    }
    if ((args->width & 1u) != 0u)
    {
        // Explicit cast narrows the value to the single low byte this store writes
        *at = (uint8_t)args->val;
    }
#else
    uint64_t rest = args->val;

    if ((args->width & 4u) != 0u)
    {
        EMBED_CALL(proxim.put32, ProximusCfg, .dst = at, .val = rest);
        at += 4;
        rest >>= 32;
    }
    if ((args->width & 2u) != 0u)
    {
        EMBED_CALL(proxim.put16, ProximusCfg, .dst = at, .val = rest);
        at += 2;
        rest >>= 16;
    }
    if ((args->width & 1u) != 0u)
    {
        // Explicit cast narrows the rest of the value to the single byte this store writes
        *at = (uint8_t)rest;
    }
#endif
}

/**
 * @brief Reads args->width bytes from args->src in the target's own order.
 *
 * @param[in] args Source and width [BORROWS].
 * @return         The value read, in the low args->width bytes of the result.
 * @note The width selects the loads as endian_put selects its stores, and a constant width folds to them.
 * @note A little endian host puts each narrower load above what came before. A big endian host shifts
 *       what came before up and puts each narrower load below it. Both answer what one load of the whole
 *       width would answer.
 * @warning A width with the 8 bit set reads eight bytes. A width of 0 reads nothing and answers 0.
 * @warning args->src must be readable for args->width bytes. Nothing checks it here, and nothing checks
 *          it in proximus_operor either, where the load is a plain dereference.
 */
EMBED_HOST_DEVICE EMBED_INLINE uint64_t endian_get(const EndianCtx *args)
{
    if ((args->width & 8u) != 0u)
    {
        return EMBED_CALL(proxim.load64, ProximusCfg, .at = args->src);
    }

    // Explicit casts widen each load to the uint64_t the value collects into, before the shift promotes
    // it. The cursor and the shift advance on lines of their own, apart from the bitwise or that reads them
    const uint8_t *at = args->src;
    uint64_t gathered = 0u;
#if EMBED_BIG_ENDIAN
    if ((args->width & 4u) != 0u)
    {
        gathered = (uint64_t)EMBED_CALL(proxim.load32, ProximusCfg, .at = at);
        at += 4;
    }
    if ((args->width & 2u) != 0u)
    {
        gathered = (gathered << 16) | (uint64_t)EMBED_CALL(proxim.load16, ProximusCfg, .at = at);
        at += 2;
    }
    if ((args->width & 1u) != 0u)
    {
        gathered = (gathered << 8) | (uint64_t)(*at);
    }
#else
    size_t shift = 0u;

    if ((args->width & 4u) != 0u)
    {
        gathered = (uint64_t)EMBED_CALL(proxim.load32, ProximusCfg, .at = at);
        at += 4;
        shift = 32u;
    }
    if ((args->width & 2u) != 0u)
    {
        gathered |= (uint64_t)EMBED_CALL(proxim.load16, ProximusCfg, .at = at) << shift;
        at += 2;
        shift += 16u;
    }
    if ((args->width & 1u) != 0u)
    {
        gathered |= (uint64_t)(*at) << shift;
    }
#endif
    return gathered;
}

/**
 * @brief Reverses the byte order of args->val and returns the low args->width bytes.
 *
 * @param[in] args Value and width [BORROWS].
 * @return         The reversed value, right-aligned into the low args->width bytes.
 * @note Swaps at eight, then sixteen, then thirty-two bits, and so the whole 64-bit value reverses first.
 * @note The final shift drops the 8 - width bytes the reversal moved above the result, which is a shift
 *       of 8 * (8 - width) bits.
 * @warning The expression 8u - args->width wraps as unsigned arithmetic does. An args->width above 8 wraps into a very
 * large shift count, and a width of 0 shifts a 64-bit value by 64, which has no definition.
 */
EMBED_HOST_DEVICE EMBED_INLINE uint64_t endian_rev(const EndianCtx *args)
{
    uint64_t reversed = args->val;

    // Suffixed constants retain each mask at uint64_t, as the swapped value
    reversed = ((reversed & 0x00FF00FF00FF00FFULL) << 8) | ((reversed >> 8) & 0x00FF00FF00FF00FFULL);
    reversed = ((reversed & 0x0000FFFF0000FFFFULL) << 16) | ((reversed >> 16) & 0x0000FFFF0000FFFFULL);
    reversed = (reversed << 32) | (reversed >> 32);
    return reversed >> (8u * (8u - args->width));
}

/**
 * @brief Reverses args->val, then writes args->width bytes of it to args->dst in the target's own order.
 *
 * @param[in,out] args Destination, value and width [BORROWS].
 * @note Builds a fresh EndianCtx with the reversed value, and leaves args untouched. EMBED_CALL names
 *       the initializers once, and so endian_rev runs once.
 * @warning The width reaches endian_rev unchanged, and one above 8 wraps its shift count and one of 0
 *          shifts by 64, which has no definition.
 */
EMBED_HOST_DEVICE EMBED_INLINE void endian_put_reversed(const EndianCtx *args)
{
    EMBED_CALL(endian_put, EndianCtx, .dst = args->dst, .val = endian_rev(args), .width = args->width);
}

/**
 * @brief Reads args->width bytes from args->src in the target's own order, then reverses them.
 *
 * @param[in] args Source and width [BORROWS].
 * @return         The reversed value, right-aligned into the low args->width bytes.
 * @note Feeds endian_get's result into endian_rev through a fresh EndianCtx. EMBED_CALL names the
 *       initializers once, and so endian_get runs once.
 * @warning The width reaches endian_rev unchanged, and one above 8 wraps its shift count and one of 0
 *          shifts by 64, which has no definition.
 */
EMBED_HOST_DEVICE EMBED_INLINE uint64_t endian_get_reversed(const EndianCtx *args)
{
    return EMBED_CALL(endian_rev, EndianCtx, .val = endian_get(args), .width = args->width);
}

/**
 * @brief Writes args->width bytes of args->val to args->dst, the low byte first.
 *
 * @param[in,out] args Destination, value and width [BORROWS].
 * @return             args->width.
 * @note The host's own order on a little endian host, and the reverse of it on a big endian one.
 * @note Passes back args->width as it came, which is not what endian_put wrote when the width is
 *       outside 1 through 8.
 */
EMBED_HOST_DEVICE EMBED_INLINE size_t endian_wr_le(const EndianCtx *args)
{
#if EMBED_BIG_ENDIAN
    endian_put_reversed(args);
#else
    endian_put(args);
#endif
    return args->width;
}

/**
 * @brief Writes args->width bytes of args->val to args->dst, the high byte first.
 *
 * @param[in,out] args Destination, value and width [BORROWS].
 * @return             args->width.
 * @note The reverse of the host's own order on a little endian host, and that order on a big endian one.
 * @note Passes back args->width as it came, which is not what endian_put wrote when the width is
 *       outside 1 through 8.
 */
EMBED_HOST_DEVICE EMBED_INLINE size_t endian_wr_be(const EndianCtx *args)
{
#if EMBED_BIG_ENDIAN
    endian_put(args);
#else
    endian_put_reversed(args);
#endif
    return args->width;
}

/**
 * @brief Reads args->width bytes from args->src, the low byte first.
 *
 * @param[in] args Source and width [BORROWS].
 * @return         The value read, in the low args->width bytes.
 * @note The host's own order on a little endian host, and the reverse of it on a big endian one.
 * @note The upper bytes are zero, since the narrow loads widen into the uint64_t and do not fill it.
 */
EMBED_HOST_DEVICE EMBED_INLINE uint64_t endian_rd_le(const EndianCtx *args)
{
#if EMBED_BIG_ENDIAN
    return endian_get_reversed(args);
#else
    return endian_get(args);
#endif
}

/**
 * @brief Reads args->width bytes from args->src, the high byte first.
 *
 * @param[in] args Source and width [BORROWS].
 * @return         The value read, right-aligned into the low args->width bytes.
 * @note The reverse of the host's own order on a little endian host, and that order on a big endian one.
 */
EMBED_HOST_DEVICE EMBED_INLINE uint64_t endian_rd_be(const EndianCtx *args)
{
#if EMBED_BIG_ENDIAN
    return endian_get(args);
#else
    return endian_get_reversed(args);
#endif
}

/**
 * @brief Binds the four order entries to EMBED_ENTRY.
 *
 * @param[in] ReturnType_ Return type of the entry point.
 * @param[in] name_       Name after the mmgr_ and endian_ prefixes, which the two share.
 * @param[in] ...         Initializers for the EndianCtx literal, written from args.
 * @note The public prefix is mmgr_ on its own, and so these four have the names mmgr_wr_le and its kin instead
 *       of mmgr_endian_ anything. ENDIAN_REV_ENTRY carries the longer prefix for the one that needs it.
 */
#define ENDIAN_ENTRY(ReturnType_, name_, ...)                                                                          \
    EMBED_ENTRY(mmgr_, endian_, EndianCtx, EndianCfg, ReturnType_, name_, __VA_ARGS__)

/**
 * @brief Binds the reversal entry, which carries the longer public prefix.
 *
 * @param[in] ReturnType_ Return type of the entry point.
 * @param[in] name_       Name after the mmgr_endian_ and endian_ prefixes.
 * @param[in] ...         Initializers for the EndianCtx literal, written from args.
 * @note A second macro because this entry has the name mmgr_endian_rev while the four above have
 *       mmgr_wr_le and its kin. EMBED_ENTRY pastes one prefix onto one name, and so only the pair differs.
 */
#define ENDIAN_REV_ENTRY(ReturnType_, name_, ...)                                                                      \
    EMBED_ENTRY(mmgr_endian_, endian_, EndianCtx, EndianCfg, ReturnType_, name_, __VA_ARGS__)

/**
 * @brief The public surface, one line per entry point.
 *
 * @note endian.h describes each at its declaration.
 * @note args->width goes forward as it is. EndianCfg and EndianCtx both declare it mmgr_endian_width,
 *       and there is no conversion to make.
 * @note The four wr and rd lines pass args->dst or args->src through as they are [BORROWS]. EMBED_CALL
 *       builds its literal inside the emitted function, and so the literal lives for that call alone and the
 *       buffer has to outlive it. Nothing here copies the buffer or frees it.
 * @warning No line tests what it forwards. A null dst or src reaches a backend that dereferences it with
 *          no check and no assertion.
 */
ENDIAN_ENTRY(size_t, wr_le, .dst = args->dst, .val = args->val, .width = args->width)
ENDIAN_ENTRY(uint64_t, rd_le, .src = args->src, .width = args->width)
ENDIAN_ENTRY(size_t, wr_be, .dst = args->dst, .val = args->val, .width = args->width)
ENDIAN_ENTRY(uint64_t, rd_be, .src = args->src, .width = args->width)
ENDIAN_REV_ENTRY(uint64_t, rev, .val = args->val, .width = args->width)
