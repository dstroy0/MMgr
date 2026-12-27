#ifndef MMGR_BENCH_PROTO_SPAN_H
#define MMGR_BENCH_PROTO_SPAN_H

#include "config/mmgr_config.h"

typedef embed_bool proto_bool;

#define PROTO_TRUE EMBED_TRUE

#define PROTO_FALSE EMBED_FALSE

typedef struct
{
    const embed_u8 *buf;
    embed_word len;
    embed_word pos;
    proto_bool err;
} protocore_cspan;

#endif
