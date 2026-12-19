#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

#include "headers/errors.h"

#define ERROR_BUFFER_SIZE (1024)

jmp_buf * source_error_handler = NULL;

static void print_error(const char * fmt, va_list args);

void jcunit_fatal_error(const char * fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    print_error(fmt, args);
    va_end(args);

    exit(1);
}

void jcunit_source_error(struct source_position position, const char * fmt, ...)
{
    va_list args;

    fprintf(stderr, "%s:%u: ", position.filename, position.line);

    va_start(args, fmt);
    print_error(fmt, args);
    va_end(args);

    if (source_error_handler != NULL) {
        longjmp(*source_error_handler, 1);
    }
    exit(1);
}

void print_error(const char * fmt, va_list args)
{
    static char buffer[ERROR_BUFFER_SIZE];

    vsnprintf(buffer, ERROR_BUFFER_SIZE, fmt, args);

    fprintf(stderr, "%s\n", buffer);
}
