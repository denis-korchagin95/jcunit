#ifndef JCUNIT_RUNNER_H
#define JCUNIT_RUNNER_H 1

#include <stdbool.h>

#include "compiler.h"

#define MAX_PROGRAM_OUTPUT_MIB (1)

#define TEST_RESULT_STATUS_PASS         (1)
#define TEST_RESULT_STATUS_FAILURE      (2)
#define TEST_RESULT_STATUS_INCOMPLETE   (3)
#define TEST_RESULT_STATUS_ERROR        (4)
#define TEST_RESULT_STATUS_SKIPPED      (5)

#define TEST_RESULT_KIND_PROGRAM_RUNNER    (1)

struct tests_results
{
    struct abstract_test_result ** results;
    unsigned int results_count;
    unsigned int passed_count;
    unsigned int skipped_count;
    unsigned int failure_count;
    unsigned int incomplete_count;
    unsigned int error_count;
    unsigned int broken_files_count;
    double total_elapsed_ms;
};

struct abstract_test_result {
    struct abstract_test * test;
    struct string * name;
    struct string * expected;
    struct string * actual;
    unsigned int status;
    unsigned int kind;
    double elapsed_ms;
};

struct program_runner_test_result {
    struct abstract_test_result base;  /* this must be a first member */
    struct string * given_filename;
    struct string * executable;
    struct string * stderr_output;
    struct string * expected_stdout;
    struct string * actual_stdout;
    struct string * expected_stderr;
    struct string * actual_stderr;
    unsigned int error_code;
    int system_error;
    unsigned int timeout;
    int exit_code;
    int signal_number;
    bool is_stderr_truncated;
};

extern unsigned int default_timeout;

struct abstract_test_result * test_run(struct abstract_test * test);

struct tests_results * make_tests_results(unsigned int total_tests_count);

void add_test_result_to_test_suite_result(
    struct tests_results * tests_results,
    struct abstract_test_result * test_result,
    unsigned int result_index
);

typedef struct abstract_test_result * test_runner_func(struct abstract_test * test);

#endif /* JCUNIT_RUNNER_H */
