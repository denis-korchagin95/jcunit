#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "headers/cache.h"
#include "headers/compiler.h"
#include "headers/string.h"
#include "headers/allocator.h"
#include "headers/source.h"
#include "headers/util.h"


#define CACHE_INITIAL_CAPACITY (1024)

/*
 * The time of the last change has a limited precision, so a file which was changed right before it was read
 * may change again and keep the same time. Such files are compared by the content the next time.
 */
#define MIN_UNCHANGED_SECONDS (2)
#define CHANGED_RECENTLY (-1)

#define HASH_INITIAL_VALUE (((uint64_t) 0xcbf29ce4u << 32) | 0x84222325u)
#define HASH_PRIME (((uint64_t) 0x100u << 32) | 0x1b3u)


static struct memory_blob_pool cache_pool;
static pid_t cache_owner_pid;


/* FNV-1a */
static uint64_t hash_bytes(uint64_t hash, const void * bytes, size_t len)
{
    const unsigned char * current = bytes;
    size_t i;

    for (i = 0; i < len; ++i) {
        hash ^= current[i];
        hash *= HASH_PRIME;
    }
    return hash;
}

static uint64_t hash_file_content(const char * path)
{
    char buffer[4096];
    uint64_t hash = HASH_INITIAL_VALUE;
    size_t len;
    FILE * f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }
    while ((len = fread(buffer, 1, sizeof(buffer), f)) > 0) {
        hash = hash_bytes(hash, buffer, len);
    }
    fclose(f);
    return hash;
}


void cache_init(void)
{
    memory_blob_pool_init(&cache_pool, DEFAULT_MEMORY_BLOB_SIZE, DEFAULT_MEMORY_BLOB_ALIGNMENT);
}

void cache_destroy(void)
{
    memory_blob_pool_free(&cache_pool, false);
}

void cache_set_owner_pid(void)
{
    cache_owner_pid = getpid();
}

int cache_is_owner(void)
{
    return getpid() == cache_owner_pid;
}

static void * cache_alloc(size_t size)
{
    return memory_blob_pool_alloc(&cache_pool, size);
}


/* --- I/O helpers --- */

static int write_uint32(FILE * f, uint32_t v)
{
    return fwrite(&v, sizeof(v), 1, f) == 1;
}

static int write_int64(FILE * f, int64_t v)
{
    return fwrite(&v, sizeof(v), 1, f) == 1;
}

static int write_uint64(FILE * f, uint64_t v)
{
    return fwrite(&v, sizeof(v), 1, f) == 1;
}


/* --- Buffer-based deserialization helpers --- */

struct read_buffer {
    const unsigned char * data;
    uint32_t len;
    uint32_t pos;
};

static const unsigned char * buf_skip(struct read_buffer * buf, uint32_t size)
{
    const unsigned char * start = buf->data + buf->pos;

    if (size > buf->len - buf->pos) return NULL;
    buf->pos += size;
    return start;
}

static int buf_read(struct read_buffer * buf, void * dest, uint32_t size)
{
    const unsigned char * start = buf_skip(buf, size);

    if (start == NULL) return 0;
    memcpy(dest, start, size);
    return 1;
}

static int buf_read_uint32(struct read_buffer * buf, uint32_t * v)
{
    return buf_read(buf, v, sizeof(*v));
}

static int buf_read_int64(struct read_buffer * buf, int64_t * v)
{
    return buf_read(buf, v, sizeof(*v));
}

static int buf_read_uint64(struct read_buffer * buf, uint64_t * v)
{
    return buf_read(buf, v, sizeof(*v));
}

static struct string * buf_read_string_field(struct read_buffer * buf)
{
    uint32_t len;
    if (!buf_read_uint32(buf, &len)) return NULL;
    if (len == 0xFFFFFFFF) return NULL;
    if (len == 0) {
        return make_string("", 0);
    }
    if (buf->pos + len > buf->len) return NULL;
    {
        struct string * s = make_string((const char *)(buf->data + buf->pos), len);
        buf->pos += len;
        return s;
    }
}


/* --- Serialization (FILE-based, for cache_save) --- */

static int write_string_field(FILE * f, struct string * s)
{
    if (s == NULL) {
        return write_uint32(f, 0xFFFFFFFF);
    }
    if (!write_uint32(f, s->len)) return 0;
    if (s->len > 0) {
        if (fwrite(s->value, 1, s->len, f) != s->len) return 0;
    }
    return 1;
}

static int serialize_test_suite(FILE * f, struct test_suite * suite)
{
    uint32_t name_len;
    unsigned int i;

    name_len = (uint32_t)strlen(suite->name);
    if (!write_uint32(f, name_len)) return 0;
    if (fwrite(suite->name, 1, name_len, f) != name_len) return 0;

    if (!write_uint32(f, suite->tests_count)) return 0;

    for (i = 0; i < suite->tests_count; ++i) {
        struct abstract_test * test = suite->tests[i];

        if (!write_uint32(f, test->kind)) return 0;
        if (!write_uint32(f, test->flags)) return 0;
        if (!write_uint32(f, test->timeout)) return 0;
        if (!write_string_field(f, test->name)) return 0;

        if (test->kind == TEST_KIND_PROGRAM_RUNNER) {
            struct program_runner_test * prt = (struct program_runner_test *)test;
            if (!write_uint32(f, prt->given_type)) return 0;
            if (!write_string_field(f, prt->given_filename)) return 0;
            if (!write_string_field(f, prt->given_file_content)) return 0;
            if (!write_string_field(f, prt->given_path)) return 0;
            if (!write_string_field(f, prt->program_path)) return 0;
            if (!write_string_field(f, prt->program_args)) return 0;
            if (!write_string_field(f, prt->expected_stdout)) return 0;
            if (!write_string_field(f, prt->expected_stderr)) return 0;
            if (!write_uint32(f, prt->expected_exit_code)) return 0;
        }
    }
    return 1;
}


/* --- Deserialization (buffer-based, for cache_lookup) --- */

static struct test_suite * deserialize_test_suite(
    struct read_buffer * buf,
    struct source * source
) {
    uint32_t name_len, tests_count, i;
    const char * name;
    struct test_suite * suite;

    if (!buf_read_uint32(buf, &name_len)) return NULL;
    if (buf->pos + name_len > buf->len) return NULL;
    {
        char * name_buf = memory_blob_pool_alloc(&memory_pool, name_len + 1);
        memcpy(name_buf, buf->data + buf->pos, name_len);
        name_buf[name_len] = '\0';
        buf->pos += name_len;
        name = name_buf;
    }

    if (!buf_read_uint32(buf, &tests_count)) return NULL;

    suite = memory_blob_pool_alloc_zeroed(&memory_pool, sizeof(struct test_suite));
    suite->source = source;
    suite->name = name;
    suite->tests_count = tests_count;
    suite->tests = (struct abstract_test **)memory_blob_pool_alloc(
        &memory_pool, tests_count * sizeof(void *)
    );

    for (i = 0; i < tests_count; ++i) {
        uint32_t kind, flags, timeout;

        if (!buf_read_uint32(buf, &kind)) return NULL;
        if (!buf_read_uint32(buf, &flags)) return NULL;
        if (!buf_read_uint32(buf, &timeout)) return NULL;

        if (kind == TEST_KIND_PROGRAM_RUNNER) {
            struct program_runner_test * prt = memory_blob_pool_alloc_zeroed(
                &memory_pool, sizeof(struct program_runner_test)
            );
            prt->base.kind = kind;
            prt->base.flags = flags;
            prt->base.timeout = timeout;
            prt->base.test_suite = suite;
            prt->base.name = buf_read_string_field(buf);
            string_protect(prt->base.name);

            if (!buf_read_uint32(buf, &prt->given_type)) return NULL;
            prt->given_filename = buf_read_string_field(buf);
            prt->given_file_content = buf_read_string_field(buf);
            prt->given_path = buf_read_string_field(buf);
            prt->program_path = buf_read_string_field(buf);
            prt->program_args = buf_read_string_field(buf);
            prt->expected_stdout = buf_read_string_field(buf);
            prt->expected_stderr = buf_read_string_field(buf);
            if (!buf_read_uint32(buf, &prt->expected_exit_code)) return NULL;

            string_protect(prt->given_filename);
            string_protect(prt->given_file_content);
            string_protect(prt->given_path);
            string_protect(prt->program_path);
            string_protect(prt->program_args);
            string_protect(prt->expected_stdout);
            string_protect(prt->expected_stderr);

            suite->tests[i] = (struct abstract_test *)prt;
        } else {
            return NULL;
        }
    }
    return suite;
}


/* --- Entries --- */

static unsigned int find_slot(struct cache_store * store, const char * path)
{
    unsigned int mask = store->slot_count - 1;
    unsigned int slot = (unsigned int) hash_bytes(HASH_INITIAL_VALUE, path, strlen(path)) & mask;

    while (store->slots[slot] != 0 && strcmp(store->entries[store->slots[slot] - 1].path, path) != 0) {
        slot = (slot + 1) & mask;
    }
    return slot;
}

static void set_capacity(struct cache_store * store, unsigned int capacity)
{
    struct cache_entry * entries = cache_alloc(capacity * sizeof(struct cache_entry));
    unsigned int i;

    if (store->entry_count > 0) {
        memcpy(entries, store->entries, store->entry_count * sizeof(struct cache_entry));
    }
    store->entries = entries;
    store->entry_capacity = capacity;

    /* it must be a power of two and bigger than the capacity, see find_slot */
    store->slot_count = capacity * 2;
    store->slots = memory_blob_pool_alloc_zeroed(&cache_pool, store->slot_count * sizeof(unsigned int));
    for (i = 0; i < store->entry_count; ++i) {
        store->slots[find_slot(store, entries[i].path)] = i + 1;
    }
}

static struct cache_entry * find_entry(struct cache_store * store, const char * path)
{
    unsigned int index = store->slots[find_slot(store, path)];

    return index == 0 ? NULL : &store->entries[index - 1];
}

static struct cache_entry * add_entry(struct cache_store * store, const char * path)
{
    struct cache_entry * entry;

    if (store->entry_count >= store->entry_capacity) {
        set_capacity(store, store->entry_capacity * 2);
    }
    entry = &store->entries[store->entry_count++];
    memset(entry, 0, sizeof(struct cache_entry));
    entry->path = path;
    store->slots[find_slot(store, path)] = store->entry_count;
    return entry;
}


/* --- Reading and writing of the cache file --- */

static bool read_cache_file(const char * path, struct read_buffer * buf)
{
    FILE * f = fopen(path, "rb");
    unsigned char * data;
    long size;
    bool is_read;

    if (f == NULL) return false;

    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) <= 0 || (unsigned long) size > UINT32_MAX) {
        fclose(f);
        return false;
    }
    rewind(f);

    data = cache_alloc((size_t) size);
    is_read = fread(data, 1, (size_t) size, f) == (size_t) size;
    fclose(f);

    buf->data = data;
    buf->len = (uint32_t) size;
    buf->pos = 0;
    return is_read;
}

static bool read_entry(struct cache_store * store, struct read_buffer * buf)
{
    struct cache_entry values;
    struct cache_entry * entry;
    uint32_t path_size;

    memset(&values, 0, sizeof(struct cache_entry));

    if (!buf_read_uint32(buf, &path_size) || path_size == 0) return false;
    values.path = (const char *) buf_skip(buf, path_size);
    if (values.path == NULL || values.path[path_size - 1] != '\0') return false;

    if (!buf_read_int64(buf, &values.changed_at)) return false;
    if (!buf_read_int64(buf, &values.modified_at)) return false;
    if (!buf_read_int64(buf, &values.file_size)) return false;
    if (!buf_read_uint64(buf, &values.inode)) return false;
    if (!buf_read_uint64(buf, &values.content_hash)) return false;
    if (!buf_read_uint32(buf, &values.data_len)) return false;
    values.data = buf_skip(buf, values.data_len);
    if (values.data == NULL) return false;

    entry = find_entry(store, values.path);
    if (entry == NULL) {
        entry = add_entry(store, values.path);
    }
    *entry = values;
    return true;
}

static void write_entry(FILE * f, struct cache_entry * entry)
{
    uint32_t path_size = (uint32_t) strlen(entry->path) + 1;
    long data_len_pos, data_end;

    write_uint32(f, path_size);
    fwrite(entry->path, 1, path_size, f);
    write_int64(f, entry->changed_at);
    write_int64(f, entry->modified_at);
    write_int64(f, entry->file_size);
    write_uint64(f, entry->inode);
    write_uint64(f, entry->content_hash);

    if (entry->data != NULL) {
        write_uint32(f, entry->data_len);
        fwrite(entry->data, 1, entry->data_len, f);
        return;
    }

    data_len_pos = ftell(f);
    write_uint32(f, 0);
    serialize_test_suite(f, entry->suite);
    data_end = ftell(f);

    fseek(f, data_len_pos, SEEK_SET);
    write_uint32(f, (uint32_t) (data_end - data_len_pos - (long) sizeof(uint32_t)));
    fseek(f, data_end, SEEK_SET);
}

static bool should_be_saved(struct cache_entry * entry)
{
    struct stat st;

    if (entry->data == NULL && entry->suite == NULL) return false;

    return entry->is_used || stat(entry->path, &st) == 0;
}


/* --- Public API --- */

struct cache_store * cache_load(const char * path)
{
    struct cache_store * store = memory_blob_pool_alloc_zeroed(&cache_pool, sizeof(struct cache_store));
    struct read_buffer buf;
    const unsigned char * magic;
    uint32_t version, entry_count, i;

    set_capacity(store, CACHE_INITIAL_CAPACITY);

    if (!read_cache_file(path, &buf)) {
        return store;
    }

    magic = buf_skip(&buf, CACHE_MAGIC_SIZE);
    if (magic == NULL || memcmp(magic, CACHE_MAGIC, CACHE_MAGIC_SIZE) != 0
        || !buf_read_uint32(&buf, &version) || version != CACHE_VERSION
        || !buf_read_uint32(&buf, &entry_count)) {
        return store;
    }

    for (i = 0; i < entry_count; ++i) {
        if (!read_entry(store, &buf)) {
            store->is_changed = true;
            break;
        }
    }
    return store;
}


struct test_suite * cache_lookup(struct cache_store * store, struct source * source)
{
    /* the time must be taken before the file is read */
    time_t now = time(NULL);
    struct stat st;
    struct cache_entry * entry;
    struct test_suite * suite = NULL;

    if (stat(source->filename, &st) != 0) return NULL;

    entry = find_entry(store, source->filename);
    if (entry == NULL) {
        entry = add_entry(store, source->filename);
    }
    entry->is_used = true;

    if (entry->changed_at != st.st_ctime
        || entry->modified_at != st.st_mtime
        || entry->file_size != st.st_size
        || entry->inode != st.st_ino
    ) {
        uint64_t content_hash = hash_file_content(source->filename);
        int64_t changed_at = now - st.st_ctime > MIN_UNCHANGED_SECONDS ? st.st_ctime : CHANGED_RECENTLY;

        if (entry->content_hash != content_hash || entry->file_size != st.st_size) {
            entry->data = NULL;
        }
        if (entry->data == NULL
            || entry->changed_at != changed_at
            || entry->modified_at != st.st_mtime
            || entry->inode != st.st_ino
        ) {
            store->is_changed = true;
        }
        entry->changed_at = changed_at;
        entry->modified_at = st.st_mtime;
        entry->file_size = st.st_size;
        entry->inode = st.st_ino;
        entry->content_hash = content_hash;
    }

    if (entry->data != NULL) {
        struct read_buffer buf;
        buf.data = entry->data;
        buf.len = entry->data_len;
        buf.pos = 0;
        suite = deserialize_test_suite(&buf, source);
    }
    if (suite == NULL) {
        entry->data = NULL;
        store->is_changed = true;
    }
    return suite;
}


void cache_update(struct cache_store * store, struct source * source, struct test_suite * suite)
{
    struct cache_entry * entry = find_entry(store, source->filename);

    if (entry != NULL) {
        entry->suite = suite;
    }
}


void cache_save(struct cache_store * store, const char * path)
{
    FILE * f;
    char * temporary_path;
    size_t temporary_path_size = strlen(path) + 32;
    uint32_t i, saved_count = 0;
    bool is_written;

    if (!store->is_changed) return;

    /* other jcunit processes may read the cache file at the same time, so it's replaced at once */
    temporary_path = cache_alloc(temporary_path_size);
    snprintf(temporary_path, temporary_path_size, "%s.%ld", path, (long) getpid());

    f = fopen(temporary_path, "wb");
    if (f == NULL) return;

    for (i = 0; i < store->entry_count; ++i) {
        struct cache_entry * entry = &store->entries[i];

        if (should_be_saved(entry)) {
            ++saved_count;
        } else {
            entry->path = NULL;
        }
    }

    fwrite(CACHE_MAGIC, 1, CACHE_MAGIC_SIZE, f);
    write_uint32(f, CACHE_VERSION);
    write_uint32(f, saved_count);

    for (i = 0; i < store->entry_count; ++i) {
        if (store->entries[i].path != NULL) {
            write_entry(f, &store->entries[i]);
        }
    }

    is_written = !ferror(f);
    if (fclose(f) != 0 || !is_written || rename(temporary_path, path) != 0) {
        remove(temporary_path);
    }
}
