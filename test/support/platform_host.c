#include "embed_types.h"

#define MMGR_TEST_DEFAULT_CONTEXT 1u

static embed_address s_context = MMGR_TEST_DEFAULT_CONTEXT;

void mmgr_test_set_context_id(embed_address id);

void mmgr_test_set_context_id(embed_address id)
{
    s_context = id;
}
