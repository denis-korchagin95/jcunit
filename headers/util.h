#ifndef JCUNIT_UTIL_H
#define JCUNIT_UTIL_H 1

#include <stddef.h>
#include <stdbool.h>

size_t align_up(size_t size, size_t alignment);

const char * duplicate_cstring(const char * path);
const char * basename(const char * path);

char * take_argument(char ** rest, bool * is_quote_closed);

bool parse_number(const char * source, unsigned int max, unsigned int * number);

void cleanup(void);

#endif /* JCUNIT_UTIL_H */
