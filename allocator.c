#include <assert.h>
#include <memory.h>
#include <stdlib.h>

#include "headers/allocator.h"
#include "headers/errors.h"
#include "headers/util.h"


struct memory_blob_pool memory_pool = {0};


struct memory_blob * alloc_new_blob(size_t size)
{
    struct memory_blob * blob = malloc(sizeof(struct memory_blob));
    if (blob == NULL) {
        jcunit_fatal_error("Out of memory!");
    }
    memset(blob, 0, sizeof(struct memory_blob));
    blob->memory = malloc(size);
    if (blob->memory == NULL) {
        jcunit_fatal_error("Out of memory!");
    }
    blob->capacity = size;
    return blob;
}


void memory_blob_pool_init(struct memory_blob_pool * pool, size_t blob_size, size_t alignment)
{
    assert(pool != NULL);

    memset(pool, 0, sizeof(struct memory_blob_pool));
    pool->blob_size = blob_size;
    pool->alignment = alignment;
    pool->blob_capacity = DEFAULT_MEMORY_BLOB_CAPACITY;
    pool->blobs = malloc(sizeof(struct memory_blob *) * pool->blob_capacity);
    if (pool->blobs == NULL) {
        jcunit_fatal_error("Out of memory!");
    }
}

void * memory_blob_pool_alloc(struct memory_blob_pool * pool, size_t size)
{
    assert(pool != NULL);

    size_t aligned_size = align_up(size, pool->alignment);

    size_t i;
    for (i = 0; i < pool->blob_count; ++i) {
        struct memory_blob * blob = pool->blobs[i];
        size_t aligned_offset = align_up(blob->used, pool->alignment);

        if (aligned_offset + aligned_size <= blob->capacity) {
            void * ptr = blob->memory + aligned_offset;
            blob->used = aligned_offset + aligned_size;
            return ptr;
        }
    }

    if (pool->blob_count >= pool->blob_capacity) {
        size_t new_capacity = pool->blob_capacity * 2;
        struct memory_blob ** new_blobs = realloc(pool->blobs, sizeof(struct memory_blob *) * new_capacity);
        if (new_blobs == NULL) {
            jcunit_fatal_error("Out of memory!");
        }
        pool->blobs = new_blobs;
        pool->blob_capacity = new_capacity;
    }

    /* a request bigger than the default blob size gets its own blob */
    struct memory_blob * new_blob = alloc_new_blob(aligned_size > pool->blob_size ? aligned_size : pool->blob_size);
    pool->blobs[pool->blob_count++] = new_blob;

    size_t aligned_offset = align_up(new_blob->used, pool->alignment);
    void * ptr = new_blob->memory + aligned_offset;
    new_blob->used = aligned_offset + aligned_size;

    return ptr;
}

void * memory_blob_pool_alloc_zeroed(struct memory_blob_pool * pool, size_t size)
{
    void * ptr = memory_blob_pool_alloc(pool, size);
    memset(ptr, 0, size);
    return ptr;
}

void memory_blob_pool_free(struct memory_blob_pool * pool, bool free_pool)
{
    assert(pool != NULL);

    size_t i;
    for (i = 0; i < pool->blob_count; ++i) {
        free(pool->blobs[i]->memory);
        free(pool->blobs[i]);
    }

    free(pool->blobs);

    if (free_pool)
        free(pool);
}

void memory_blob_pool_init_pools(void)
{
    memory_blob_pool_init(&memory_pool, DEFAULT_MEMORY_BLOB_SIZE, DEFAULT_MEMORY_BLOB_ALIGNMENT);
}

void memory_blob_pool_destroy_pools(void)
{
    memory_blob_pool_free(&memory_pool, false);
}
