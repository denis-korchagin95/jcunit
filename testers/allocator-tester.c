#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../headers/allocator.h"
#include "../headers/errors.h"
#include "../headers/util.h"


static void check_allocation(const char * name, size_t size)
{
    size_t i;
    void * ptr = memory_blob_pool_alloc(&memory_pool, size);

    /* check the bounds before writing, so a broken allocator can't corrupt the memory of the tester */
    for (i = 0; i < memory_pool.blob_count; ++i) {
        if (memory_pool.blobs[i]->used > memory_pool.blobs[i]->capacity) {
            printf("%s: out of bounds\n", name);
            return;
        }
    }
    memset(ptr, 1, size);
    printf("%s: ok\n", name);
}

int main(void)
{
    if (atexit(cleanup) != 0) {
        jcunit_fatal_error("Can't register atexit handler!");
    }

    memory_blob_pool_init_pools();

    check_allocation("small", 16);
    check_allocation("equal to blob", DEFAULT_MEMORY_BLOB_SIZE);
    check_allocation("bigger than blob", DEFAULT_MEMORY_BLOB_SIZE + 1);
    check_allocation("much bigger than blob", DEFAULT_MEMORY_BLOB_SIZE * 3);
    check_allocation("small after big", 16);

    return 0;
}
