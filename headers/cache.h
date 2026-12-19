#ifndef JCUNIT_CACHE_H
#define JCUNIT_CACHE_H 1

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <sys/types.h>

#define CACHE_MAGIC "JCUNIT\0"
#define CACHE_MAGIC_SIZE 8
#define CACHE_VERSION 13
#define CACHE_FILENAME ".jcunit_cache"

struct test_suite;
struct source;

struct cache_entry {
    const char * path;
    int64_t changed_at;
    int64_t modified_at;
    int64_t file_size;
    uint64_t inode;
    uint64_t content_hash;
    struct test_suite * suite;
    const unsigned char * data;
    uint32_t data_len;
    bool is_used;
};

struct cache_store {
    struct cache_entry * entries;
    unsigned int entry_count;
    unsigned int entry_capacity;
    unsigned int * slots;
    unsigned int slot_count;
    bool is_changed;
};

void cache_init(void);
void cache_destroy(void);
void cache_set_owner_pid(void);
int cache_is_owner(void);
struct cache_store * cache_load(const char * path);
struct test_suite * cache_lookup(struct cache_store * store, struct source * source);
void cache_update(struct cache_store * store, struct source * source, struct test_suite * suite);
void cache_save(struct cache_store * store, const char * path);

#endif /* JCUNIT_CACHE_H */
