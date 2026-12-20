#include <stddef.h>
#include <string.h>


#include "headers/util.h"
#include "headers/allocator.h"


size_t align_up(const size_t size, const size_t alignment)
{
    return (size + alignment - 1) & ~(alignment - 1);
}

const char * basename(const char * path)
{
    const char * iterator = path;
    const char * last_slash_pos = NULL;
    while (*iterator != '\0') {
        if (*iterator == '/') {
            last_slash_pos = iterator;
        }
        ++iterator;
    }
    if (last_slash_pos == NULL) {
        if (*path == '\0') {
            return NULL;
        }
        return path;
    }
    return last_slash_pos + 1;
}

const char * duplicate_cstring(const char * src)
{
    const unsigned int len = strlen(src);
    char * dest = memory_blob_pool_alloc(&memory_pool, len + 1);
    strcpy(dest, src);
    dest[len] = '\0';
    return dest;
}

char * take_argument(char ** rest, bool * is_quote_closed)
{
    char * source = *rest, * argument, * dest;
    bool is_quoted = false;

    while (*source == ' ' || *source == '\t') {
        ++source;
    }
    if (*source == '\0') {
        return NULL;
    }

    argument = dest = source;

    for (; *source != '\0' && (is_quoted || (*source != ' ' && *source != '\t')); ++source) {
        if (*source == '\'') {
            is_quoted = !is_quoted;
            continue;
        }
        /* the other backslashes are kept, programs like printf need them */
        if (!is_quoted && source[0] == '\\' && source[1] == '\'') {
            ++source;
        }
        *dest++ = *source;
    }

    *rest = *source == '\0' ? source : source + 1;
    *dest = '\0';
    *is_quote_closed = !is_quoted;

    return argument;
}

bool parse_number(const char * source, unsigned int max, unsigned int * number)
{
    unsigned int result = 0;
    const char * iterator;

    for (iterator = source; *iterator != '\0'; ++iterator) {
        if (*iterator < '0' || *iterator > '9') {
            return false;
        }
        result = result * 10 + (unsigned int)(*iterator - '0');
        if (result > max) {
            return false;
        }
    }
    *number = result;
    return iterator != source;
}

void cleanup(void)
{
    memory_blob_pool_destroy_pools();
}
