#ifndef JCUNIT_ERRORS_H
#define JCUNIT_ERRORS_H 1

struct source_position
{
    const char * filename;
    unsigned int line;
};

void jcunit_fatal_error(const char * fmt, ...);
void jcunit_fatal_error_at(struct source_position position, const char * fmt, ...);

#endif /* JCUNIT_ERRORS_H */
