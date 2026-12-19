#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

#include "headers/errors.h"

#define ERROR_BUFFER_SIZE (1024)

static void print_error_and_exit(const char * fmt, va_list args);

void jcunit_fatal_error(const char * fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    print_error_and_exit(fmt, args);
    va_end(args);
}

void jcunit_fatal_error_at(struct source_position position, const char * fmt, ...)
{
    va_list args;

    fprintf(stderr, "%s:%u: ", position.filename, position.line);

    va_start(args, fmt);
    print_error_and_exit(fmt, args);
    va_end(args);
}

void print_error_and_exit(const char * fmt, va_list args)
{
    static char buffer[ERROR_BUFFER_SIZE];

    vsnprintf(buffer, ERROR_BUFFER_SIZE, fmt, args);

    fprintf(stderr, "%s\n", buffer);
    exit(1);
}
