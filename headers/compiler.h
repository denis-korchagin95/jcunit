#ifndef JCUNIT_COMPILER_H
#define JCUNIT_COMPILER_H 1

#define TEST_FLAG_HAS_GIVEN     (1)
#define TEST_FLAG_HAS_WHEN      (2)
#define TEST_FLAG_HAS_THEN      (4)
#define TEST_FLAG_INCOMPLETE    (8)
#define TEST_FLAG_SKIPPED       (16)
#define TEST_FLAG_HAS_EXIT_CODE (32)
#define TEST_FLAG_HAS_TIMEOUT   (64)

/* in seconds */
#define DEFAULT_TEST_TIMEOUT    (60)
#define MAX_TEST_TIMEOUT        (86400)
#define MAX_TEST_GIVEN_FILENAME_LEN (255)

#define TEST_KIND_PROGRAM_RUNNER (1)

#define TEST_COMPLETE_MASK (TEST_FLAG_HAS_WHEN | TEST_FLAG_HAS_THEN)

#define TEST_PROGRAM_RUNNER_GIVEN_TYPE_NONE       (0)
#define TEST_PROGRAM_RUNNER_GIVEN_TYPE_FILE       (1)
#define TEST_PROGRAM_RUNNER_GIVEN_TYPE_REFERENCE  (2)
#define TEST_PROGRAM_RUNNER_GIVEN_TYPE_STDIN      (3)

#define TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_UNKNOWN    (0)
#define TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_STDOUT     (1)
#define TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_STDERR     (2)

struct test_suite
{
    struct source * source;
    const char * name;
    struct abstract_test ** tests;
    unsigned int tests_count;
};

struct abstract_test {
    struct string * name;
    struct test_suite * test_suite;
    unsigned int kind;
    unsigned int flags;
    unsigned int timeout;              /* in seconds, it is set only with TEST_FLAG_HAS_TIMEOUT */
};

struct program_runner_test {
    struct abstract_test base;         /* this must be the first member */
    unsigned int given_type;
    struct string * given_filename;
    struct string * given_file_content;
    struct string * given_path;
    struct string * program_path;
    struct string * program_args;
    struct string * expected_stdout;
    struct string * expected_stderr;
    unsigned int expected_exit_code;   /* it is set only with TEST_FLAG_HAS_EXIT_CODE */
};

struct test_suite * compile_test_suite(struct source * source);

#endif /* JCUNIT_COMPILER_H */
