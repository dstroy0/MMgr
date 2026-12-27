// ProtoCore v1.0.16 - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
#ifndef PROTOCORE_RING_H
#define PROTOCORE_RING_H

#include "mmgr/rawmemcpy/rawmemcpy.h"
#include "mmgr/span/span.h"
#include <stdatomic.h>

#define PROTO_ATOMIC_LOAD(p) atomic_load_explicit((p), memory_order_acquire)

#define PROTO_ATOMIC_STORE(p, v) atomic_store_explicit((p), (v), memory_order_release)

#define PROTOCORE_RING_POW2(cap) (((cap) & ((cap) - 1)) == 0)

#define PROTOCORE_RING_WRAP(i, cap) ((i) & ((cap) - 1))

static inline embed_word protocore_ring_available(const _Atomic embed_word *head, const _Atomic embed_word *tail,
                                                  embed_word cap)
{
    return PROTOCORE_RING_WRAP(PROTO_ATOMIC_LOAD(head) - PROTO_ATOMIC_LOAD(tail), cap);
}

static inline proto_bool protocore_ring_read_byte(const embed_u8 *buf, embed_word cap, const _Atomic embed_word *head,
                                                  _Atomic embed_word *tail, embed_u8 *out)
{
    embed_word t = PROTO_ATOMIC_LOAD(tail);
    if (t == PROTO_ATOMIC_LOAD(head))
    {
        return PROTO_FALSE;
    }
    *out = buf[t];
    PROTO_ATOMIC_STORE(tail, PROTOCORE_RING_WRAP(t + 1, cap));
    return PROTO_TRUE;
}

static inline embed_word protocore_ring_read(const embed_u8 *buf, embed_word cap, const _Atomic embed_word *head,
                                             _Atomic embed_word *tail, embed_u8 *dst, embed_word maxn)
{
    embed_word h = PROTO_ATOMIC_LOAD(head);
    embed_word t = PROTO_ATOMIC_LOAD(tail);
    embed_word n = 0;
    while (n < maxn && t != h)
    {
        dst[n] = buf[t];
        n++;
        t = PROTOCORE_RING_WRAP(t + 1, cap);
    }
    PROTO_ATOMIC_STORE(tail, t);
    return n;
}

static inline void protocore_ring_peek(const embed_u8 *buf, embed_word cap, const _Atomic embed_word *tail,
                                       embed_word off, embed_u8 *dst, embed_word n)
{
    embed_word idx = PROTOCORE_RING_WRAP(PROTO_ATOMIC_LOAD(tail) + off, cap);
    for (embed_word i = 0; i < n; i++)
    {
        dst[i] = buf[idx];
        idx = PROTOCORE_RING_WRAP(idx + 1, cap);
    }
}

static inline void protocore_ring_consume(_Atomic embed_word *tail, embed_word cap, embed_word n)
{
    PROTO_ATOMIC_STORE(tail, PROTOCORE_RING_WRAP(PROTO_ATOMIC_LOAD(tail) + n, cap));
}

static inline embed_word protocore_ring_free(const _Atomic embed_word *head, const _Atomic embed_word *tail,
                                             embed_word cap)
{
    embed_word used = PROTOCORE_RING_WRAP(PROTO_ATOMIC_LOAD(head) - PROTO_ATOMIC_LOAD(tail), cap);
    return (cap - 1) - used;
}

static inline embed_word protocore_ring_write_span(embed_u8 *buf, embed_word cap, embed_word head, const embed_u8 *src,
                                                   embed_word len)
{
    while (len > 0)
    {
        embed_word chunk = cap - head;
        if (chunk > len)
        {
            chunk = len;
        }
        proto_raw_read(&buf[head], src, chunk);
        head = PROTOCORE_RING_WRAP(head + chunk, cap);
        src += chunk;
        len -= chunk;
    }
    return head;
}

static inline embed_word protocore_seg_inflight(const _Atomic embed_word *claim, const _Atomic embed_word *rel)
{
    return PROTO_ATOMIC_LOAD(claim) - PROTO_ATOMIC_LOAD(rel);
}

static inline proto_bool protocore_seg_next(const _Atomic embed_word *claim, const _Atomic embed_word *rel,
                                            embed_word nsegs, embed_word *idx)
{
    embed_word c = PROTO_ATOMIC_LOAD(claim);
    if ((c - PROTO_ATOMIC_LOAD(rel)) >= nsegs)
    {
        return PROTO_FALSE;
    }
    *idx = c & (nsegs - 1);
    return PROTO_TRUE;
}

static inline void protocore_seg_publish(_Atomic embed_word *claim)
{
    PROTO_ATOMIC_STORE(claim, PROTO_ATOMIC_LOAD(claim) + 1);
}

static inline proto_bool protocore_seg_front(const _Atomic embed_word *claim, const _Atomic embed_word *rel,
                                             embed_word nsegs, embed_word *idx)
{
    embed_word r = PROTO_ATOMIC_LOAD(rel);
    if (PROTO_ATOMIC_LOAD(claim) == r)
    {
        return PROTO_FALSE;
    }
    *idx = r & (nsegs - 1);
    return PROTO_TRUE;
}

static inline void protocore_seg_release(_Atomic embed_word *rel)
{
    PROTO_ATOMIC_STORE(rel, PROTO_ATOMIC_LOAD(rel) + 1);
}

static inline embed_u8 *protocore_seg_at(embed_u8 *buf, embed_word seg_size, embed_word idx)
{
    return &buf[idx * seg_size];
}

#define PROTOCORE_RING_SLOTS_MAX 32

static inline embed_u32 protocore_slot_bit(embed_word idx)
{
    if (idx >= PROTOCORE_RING_SLOTS_MAX)
    {
        return 0u;
    }
    return 1u << idx;
}

static inline embed_u32 protocore_slot_all(embed_word count)
{
    if (count >= PROTOCORE_RING_SLOTS_MAX)
    {
        return 0xFFFFFFFFu;
    }
    return (1u << count) - 1u;
}

static inline proto_bool protocore_slot_take(_Atomic embed_u32 *held, embed_word idx)
{
    const embed_u32 bit = protocore_slot_bit(idx);
    if (bit == 0u)
    {
        return PROTO_FALSE;
    }
    embed_u32 prev = atomic_fetch_or_explicit(held, bit, memory_order_acquire);
    return (prev & bit) == 0u;
}

static inline proto_bool protocore_slot_hold(_Atomic embed_u32 *held, protocore_cspan *keepout, embed_word idx,
                                             const embed_u8 *ptr, embed_word len)
{
    if (!protocore_slot_take(held, idx))
    {
        return PROTO_FALSE;
    }
    keepout[idx].buf = ptr;
    keepout[idx].len = len;
    keepout[idx].pos = 0;
    keepout[idx].err = PROTO_FALSE;
    return PROTO_TRUE;
}

static inline const protocore_cspan *protocore_slot_keepout(const protocore_cspan *keepout, embed_word idx)
{
    return &keepout[idx];
}

static inline void protocore_slot_drop(_Atomic embed_u32 *held, embed_word idx)
{
    atomic_fetch_and_explicit(held, ~protocore_slot_bit(idx), memory_order_release);
}

static inline void protocore_slot_mark(_Atomic embed_u32 *mask, embed_word idx)
{
    atomic_fetch_or_explicit(mask, protocore_slot_bit(idx), memory_order_release);
}

static inline void protocore_slot_clear(_Atomic embed_u32 *mask, embed_word idx)
{
    atomic_fetch_and_explicit(mask, ~protocore_slot_bit(idx), memory_order_release);
}

static inline embed_u32 protocore_slot_ready(const _Atomic embed_u32 *mask, const _Atomic embed_u32 *held,
                                             embed_word count)
{
    return PROTO_ATOMIC_LOAD(mask) & ~PROTO_ATOMIC_LOAD(held) & protocore_slot_all(count);
}

static inline embed_i32 protocore_slot_next(embed_u32 m)
{
    if (m == 0u)
    {
        return -1;
    }
    return (embed_i32)__builtin_ctz(m);
}

#endif
