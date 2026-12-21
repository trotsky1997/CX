// SPDX-License-Identifier: Apache-2.0
// Compile the client as ISO C to exercise the real C linkage.
#include "runtime/cxabi.h"
#include <stddef.h>

static int mark(void *data, uint64_t index) {
    unsigned char *values = data;
    values[index] = (unsigned char)(index + 1);
    return 0;
}
static int stop(void *data, uint64_t index) {
    (void)data;
    return index == 3;
}

int check_c_client(void) {
    uint64_t failed = 123;
    unsigned char values[47] = {0};
    if (cxabi_parallel_v1(0, 0, NULL, NULL, &failed) != CXABI_OK || failed != 0)
        return 1;
    if (cxabi_parallel_v1(1, 0, NULL, NULL, NULL) != CXABI_INVALID_ARGUMENT)
        return 2;
    if (cxabi_jobs_v1(0, 4) || cxabi_jobs_v1(2, 5) != 2 || cxabi_jobs_v1(8, 4) != 4)
        return 3;
    if (cxabi_parallel_v1(47, 4, mark, values, &failed) != CXABI_OK || failed != 47)
        return 4;
    for (unsigned i = 0; i < 47; ++i)
        if (values[i] != i + 1)
            return 5;
    if (cxabi_parallel_v1(47, 4, stop, NULL, &failed) != CXABI_ACTION_FAILED || failed != 3)
        return 6;
    return 0;
}
