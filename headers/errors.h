#ifndef JCUNIT_ERRORS_H
#define JCUNIT_ERRORS_H 1

#include <setjmp.h>

struct source_position
{
    const char * filename;
    unsigned int line;
};

/* if it's set, an error in a test file is printed and the control returns there, otherwise the program exits */
extern jmp_buf * source_error_handler;

void jcunit_fatal_error(const char * fmt, ...);
void jcunit_source_error(struct source_position position, const char * fmt, ...);

#endif /* JCUNIT_ERRORS_H */
