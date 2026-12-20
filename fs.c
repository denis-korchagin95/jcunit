#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <sys/stat.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "headers/fs.h"
#include "headers/errors.h"
#include "headers/util.h"
#include "headers/allocator.h"

#define GET_ENTRY_PATH_ADD_PATH_SEPARATOR (1)

static char path_buffer[PATH_MAX] = {0};

static uint32_t dirent_namlen(struct dirent * entry)
{
#ifdef _DIRENT_HAVE_D_NAMLEN
    return entry->d_namlen;
#else
    return (uint32_t)strlen(entry->d_name);
#endif
}

static struct stat st_buf;
static char * get_entry_path(const char * path, uint32_t path_len, struct dirent * dirent, unsigned int flags);

bool fs_is_dir(const char * pathname)
{
    return stat(pathname, &st_buf) == 0 && S_ISDIR(st_buf.st_mode);
}

bool fs_is_file_exists(const char * pathname)
{
    return stat(pathname, &st_buf) == 0;
}

bool fs_is_file_executable(const char * pathname)
{
    return stat(pathname, &st_buf) == 0 && S_ISREG(st_buf.st_mode) && (st_buf.st_mode & S_IXUSR) != 0;
}

bool fs_check_extension(const char * path, const char * extension)
{
    char * point = strrchr(path, '.');
    if (point == NULL) {
        return extension == NULL;
    }
    if (extension == NULL) {
        return false;
    }
    return strcmp(extension, point) == 0;
}

static int compare_entries(const struct dirent ** left, const struct dirent ** right)
{
    return strcmp((*left)->d_name, (*right)->d_name);
}

static void append_path(struct list * paths, const char * path)
{
    struct path_list * new_path = memory_blob_pool_alloc(&memory_pool, sizeof(struct path_list));
    list_init(&new_path->list_entry);
    new_path->path = path;
    list_append(paths, &new_path->list_entry);
}

static bool has_path(struct list * paths, const char * path)
{
    struct list * iterator;
    for (iterator = paths->next; iterator != paths; iterator = iterator->next) {
        if (strcmp(list_get_owner(iterator, struct path_list, list_entry)->path, path) == 0) {
            return true;
        }
    }
    return false;
}

void fs_read_dir(const char * path, fs_read_dir_func * read_dir_func, void * context)
{
    struct list queue, linked_directories;
    bool request_to_quit = false;

    list_init(&queue);
    list_init(&linked_directories);
    append_path(&queue, path);

    while (!request_to_quit && !list_is_empty(&queue)) {
        const char * directory = list_get_owner(list_shift(&queue), struct path_list, list_entry)->path;
        uint32_t directory_len = strlen(directory);
        struct dirent ** entries;
        int i, entries_count = scandir(directory, &entries, NULL, compare_entries);

        if (entries_count < 0) {
            jcunit_fatal_error("Can't open directory \"%s\"!", directory);
        }

        for (i = 0; i < entries_count; ++i) {
            struct dirent * entry = entries[i];
            bool is_dir = entry->d_type == DT_DIR, is_file = entry->d_type == DT_REG;
            const char * entry_path;

            if (request_to_quit || strcmp(".", entry->d_name) == 0 || strcmp("..", entry->d_name) == 0) {
                free(entry);
                continue;
            }

            entry_path = get_entry_path(directory, directory_len, entry, GET_ENTRY_PATH_ADD_PATH_SEPARATOR);

            /* some file systems do not report the type */
            if (entry->d_type == DT_LNK || entry->d_type == DT_UNKNOWN) {
                entry_path = fs_resolve_path(entry_path);
                if (entry_path != NULL && stat(entry_path, &st_buf) == 0) {
                    is_dir = S_ISDIR(st_buf.st_mode);
                    is_file = S_ISREG(st_buf.st_mode);
                }
                /* a link can lead to its own parent */
                if (is_dir) {
                    if (has_path(&linked_directories, entry_path)) {
                        is_dir = false;
                    } else {
                        append_path(&linked_directories, entry_path);
                    }
                }
            }

            if (is_dir) {
                append_path(&queue, entry_path);
            } else if (is_file) {
                unsigned int fs_flags = 0;
                request_to_quit = !read_dir_func(entry->d_name, entry_path, context, &fs_flags);
            }
            free(entry);
        }
        free(entries);
    }
}

char * get_entry_path(const char * path, uint32_t path_len, struct dirent * dirent, unsigned int flags)
{
    uint32_t entry_len = path_len + dirent_namlen(dirent) + ((flags & GET_ENTRY_PATH_ADD_PATH_SEPARATOR) > 0 ? 1 : 0);
    char * entry_path = memory_blob_pool_alloc(&memory_pool, entry_len + 1);
    memcpy((void *) entry_path, (const void *) path, path_len);
    if ((flags & GET_ENTRY_PATH_ADD_PATH_SEPARATOR) > 0) {
        entry_path[path_len] = PATH_SEPARATOR;
        memcpy((void *) (entry_path + path_len + 1), (const void *) dirent->d_name, dirent_namlen(dirent));
    }
    else {
        memcpy((void *) (entry_path + path_len), (const void *) dirent->d_name, dirent_namlen(dirent));
    }
    entry_path[entry_len] = '\0';
    return entry_path;
}

const char * fs_resolve_path(const char * path)
{
    const char * resolved_path = realpath(path, path_buffer);
    if (resolved_path == NULL) {
        return NULL;
    }
    return duplicate_cstring(resolved_path);
}

const char * fs_find_program(const char * name)
{
    const char * directory = getenv("PATH");
    char * path;

    if (directory == NULL || strchr(name, PATH_SEPARATOR) != NULL || fs_is_file_executable(name)) {
        return name;
    }

    path = memory_blob_pool_alloc(&memory_pool, strlen(directory) + strlen(name) + 2);

    for (;;) {
        const char * end = strchr(directory, PATH_LIST_SEPARATOR);
        size_t len = end != NULL ? (size_t)(end - directory) : strlen(directory);

        if (len > 0) {
            memcpy(path, directory, len);
            path[len] = PATH_SEPARATOR;
            strcpy(path + len + 1, name);
            if (fs_is_file_executable(path)) {
                return path;
            }
        }
        if (end == NULL) {
            return name;
        }
        directory = end + 1;
    }
}
