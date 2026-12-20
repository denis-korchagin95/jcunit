#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "headers/application.h"
#include "headers/source.h"
#include "headers/fs.h"
#include "headers/compiler.h"
#include "headers/list.h"
#include "headers/show-result.h"
#include "headers/test-iterator.h"
#include "headers/errors.h"
#include "headers/allocator.h"
#include "headers/diff.h"
#include "headers/cache.h"


#define SOURCES_CACHE_INITIAL_CAPACITY (1024)
#define TEST_RESULT_PER_LINE (50)

static const char ** sources_cache = NULL;
static unsigned int sources_cache_capacity = 0;
static unsigned int sources_cache_pos = 0;
static const char * default_tests_path = "./tests";
int no_summary = 0;

typedef void test_mode_func(
    struct test_iterator * test_iterator,
    struct tests_results ** tests_results,
    FILE * output
);

static bool fetch_directory_sources(const char * name, const char * source_path, void * data, unsigned int * flags);
static void fetch_one_source(const char * source_path, struct slist *** end_sources, unsigned int * flags);
static void sources_cache_add(const char * source_path);
static void run_suites_in_detail_mode(
    struct test_iterator * test_iterator,
    struct tests_results ** tests_results,
    FILE * output
);
static void run_suites_in_passthrough_mode(
    struct test_iterator * test_iterator,
    struct tests_results ** tests_results,
    FILE * output
);
static void print_summary_line(FILE * output, struct tests_results * results);
static void print_final_summary(FILE * output, struct tests_results * results);

void init_application_context(struct application_context * application_context)
{
    application_context->run_mode = RUN_MODE_PASSTHROUGH;
    application_context->timeout = DEFAULT_TEST_TIMEOUT;
}

void fetch_sources(int argc, char * argv[], struct slist * sources)
{
    const char * resolved_path;
    int i;
    struct slist ** end_sources = &sources->next;
    for(i = 1; i < argc; ++i) {
        const char * arg = argv[i];
        if (strncmp("--", arg, 2) == 0) {
            continue;
        }
        resolved_path = fs_resolve_path(arg);
        if (resolved_path == NULL) {
            jcunit_fatal_error("Can't to resolve the path \"%s\"!", arg);
        }
        if (fs_is_dir(resolved_path)) {
            fs_read_dir(resolved_path, fetch_directory_sources, &end_sources);
            resolved_path = NULL;
            continue;
        }
        fetch_one_source(resolved_path, &end_sources, NULL);
    }
    if (list_is_empty(sources)) {
        resolved_path = fs_resolve_path(default_tests_path);
        if (resolved_path == NULL) {
            jcunit_fatal_error("There are no files provided or default tests path \"%s\" not found!", default_tests_path);
        }
        if (!fs_is_dir(resolved_path)) {
            jcunit_fatal_error("Can't found the specified directory \"%s\"!", default_tests_path);
        }
        fs_read_dir(resolved_path, fetch_directory_sources, &end_sources);
        resolved_path = NULL;
    }
}

bool fetch_directory_sources(const char * name, const char * source_path, void * data, unsigned int * flags)
{
    if (!fs_check_extension(name, ".test")) {
        return true;
    }
    fetch_one_source(source_path, data, flags);
    return true;
}

void fetch_one_source(const char * source_path, struct slist *** end_sources, unsigned int * flags)
{
    if (!fs_is_file_exists(source_path)) {
        jcunit_fatal_error("The file \"%s\" is not exists!", source_path);
    }
    unsigned int i = 0;
    while (i < sources_cache_pos && strcmp(sources_cache[i], source_path) != 0) {
        ++i;
    }
    if (i == sources_cache_pos) {
        if (flags != NULL)
            *flags |= FS_FLAG_USE_PATH;
        sources_cache_add(source_path);
        struct source * source = make_source(source_path, true);
        slist_append(*end_sources, &source->list_entry);
    }
}

void sources_cache_add(const char * source_path)
{
    if (sources_cache_pos >= sources_cache_capacity) {
        unsigned int new_capacity = sources_cache_capacity == 0
            ? SOURCES_CACHE_INITIAL_CAPACITY
            : sources_cache_capacity * 2;
        const char ** new_cache = memory_blob_pool_alloc(&memory_pool, new_capacity * sizeof(const char *));
        if (sources_cache_pos > 0) {
            memcpy(new_cache, sources_cache, sources_cache_pos * sizeof(const char *));
        }
        sources_cache = new_cache;
        sources_cache_capacity = new_capacity;
    }
    sources_cache[sources_cache_pos++] = source_path;
}

void read_suites(
    struct slist * sources,
    struct test_suites * test_suites,
    struct application_context * application_context,
    struct cache_store ** out_cache_store
) {
    int use_cache = !(application_context->options & OPTION_NO_CACHE);
    struct cache_store * store = NULL;
    unsigned int i = 0;

    if (use_cache) {
        cache_init();
        cache_set_owner_pid();
        store = cache_load(CACHE_FILENAME);
    }

    test_suites->broken_files_count = 0;
    test_suites->suites = (struct test_suite **) memory_blob_pool_alloc(
        &memory_pool,
        sizeof(struct test_suite *) * slist_count(sources)
    );
    slist_foreach_safe(iterator, sources, {
        struct source * source = list_get_owner(iterator, struct source, list_entry);
        struct test_suite * suite = NULL;
        if (store != NULL) {
            suite = cache_lookup(store, source);
        }
        if (suite == NULL) {
            suite = compile_test_suite(source);
            if (suite == NULL) {
                ++test_suites->broken_files_count;
                continue;
            }
            if (store != NULL) {
                cache_update(store, source, suite);
            }
        }
        test_suites->suites[i++] = suite;
    });

    test_suites->suites_count = i;

    *out_cache_store = store;
}

void save_and_free_cache(struct cache_store * store)
{
    if (store == NULL) return;
    if (cache_is_owner()) {
        cache_save(store, CACHE_FILENAME);
    }
    cache_destroy();
}

void run_suites(
    struct test_suites * test_suites,
    struct tests_results ** tests_results,
    struct application_context * application_context,
    FILE * output
) {
    test_mode_func * test_mode_runner = NULL;
    switch (application_context->run_mode) {
        case RUN_MODE_DETAIL:
            test_mode_runner = (test_mode_func *) run_suites_in_detail_mode;
            break;
        case RUN_MODE_PASSTHROUGH:
            test_mode_runner = (test_mode_func *) run_suites_in_passthrough_mode;
            break;
    }
    if (test_mode_runner == NULL) {
        jcunit_fatal_error("The unknown running mode '%u'!", application_context->run_mode);
    }
    struct test_iterator test_iterator;
    test_iterator_init_by_suites(
        &test_iterator,
        test_suites->suites,
        test_suites->suites_count
    );
    *tests_results = make_tests_results(test_iterator.tests_count);
    (*tests_results)->broken_files_count = test_suites->broken_files_count;
    test_mode_runner(&test_iterator, tests_results, output);
    test_iterator_destroy(&test_iterator);
}

void run_suites_in_detail_mode(
    struct test_iterator * test_iterator,
    struct tests_results ** tests_results,
    FILE * output
) {
    struct test_suite * previous_test_suite = NULL, * current_test_suite;
    struct abstract_test * next_test;
    for (;;) {
        if (test_iterator_finished(test_iterator)) {
            break;
        }
        current_test_suite = test_iterator_current(test_iterator)->test_suite;
        if (previous_test_suite != current_test_suite) {
            previous_test_suite = current_test_suite;

            fprintf(output, "Test Suite: %s\n", current_test_suite->name);
        }
        struct abstract_test_result * test_result = test_iterator_visit(
            test_iterator,
            test_runner,
            *tests_results
        );
        if (test_result == NULL) {
            break;
        }
        show_test_result_in_detail_mode(test_result, output);
        next_test = test_iterator_current_safe(test_iterator);
        if (next_test == NULL || next_test->test_suite != current_test_suite) {
            fprintf(output, "\n");
        }
    }
    if (!no_summary) {
        print_final_summary(output, *tests_results);
    }
}

void run_suites_in_passthrough_mode(
    struct test_iterator * test_iterator,
    struct tests_results ** tests_results,
    FILE * output
) {
    unsigned int test_result_in_line = 0;
    for (;;) {
        if (test_iterator_finished(test_iterator)) {
            break;
        }
        struct abstract_test_result * test_result = test_iterator_visit(
            test_iterator,
            test_runner,
            *tests_results
        );
        if (test_result == NULL) {
            break;
        }
        show_test_result_in_passthrough_mode(test_result, output);
        ++test_result_in_line;
        if (test_result_in_line == TEST_RESULT_PER_LINE) {
            test_result_in_line = 0;

            fprintf(output, " (%3u%%)\n", test_iterator->cursor * 100 / test_iterator->tests_count);
        }
    }
    if (test_result_in_line > 0) {
        unsigned int i, len;
        for (i = 0, len = TEST_RESULT_PER_LINE - test_result_in_line; i < len; ++i) {
            fprintf(output, " ");
        }
        fprintf(output, " (100%%)");
    }
    if (test_iterator->tests_count > 0) {
        fprintf(output, "\n\n");
    }
    if ((*tests_results)->error_count > 0) {
        fprintf(output, "There are %u errors:\n\n", (*tests_results)->error_count);
        {
            unsigned int i, error_number = 0;
            for (i = 0; i < (*tests_results)->results_count; ++i) {
                struct abstract_test_result * test_result = (*tests_results)->results[i];
                if (test_result->status == TEST_RESULT_STATUS_ERROR) {
                    ++error_number;

                    show_error_test_result(output, test_result, error_number);
                }
            }
        }
        fprintf(output, "\n");
    }
    if ((*tests_results)->error_count > 0 && (*tests_results)->failure_count > 0) {
        fprintf(output, "---\n\n");
    }
    if ((*tests_results)->failure_count > 0) {
        fprintf(output, "There are %u failures:\n\n", (*tests_results)->failure_count);
        {
            unsigned int i, failure_number = 0;
            for (i = 0; i < (*tests_results)->results_count; ++i) {
                struct abstract_test_result * test_result = (*tests_results)->results[i];
                if (test_result->status == TEST_RESULT_STATUS_FAILURE) {
                    ++failure_number;

                    show_failure_test_result(output, test_result, failure_number);
                }
            }
        }
        fprintf(output, "\n");
    }
    if ((*tests_results)->incomplete_count > 0) {
        unsigned int i, incomplete_number = 0;
        if ((*tests_results)->error_count > 0 || (*tests_results)->failure_count > 0) {
            fprintf(output, "---\n\n");
        }
        fprintf(
            output,
            "There are %u incomplete tests:\n\n",
            (*tests_results)->incomplete_count
        );
        for (i = 0; i < (*tests_results)->results_count; ++i) {
            struct abstract_test_result * test_result = (*tests_results)->results[i];
            if (test_result->status == TEST_RESULT_STATUS_INCOMPLETE) {
                show_incomplete_test_result(output, test_result, ++incomplete_number);
            }
        }
        fprintf(output, "\n");
    }
    if (no_summary) {
        print_summary_line(output, *tests_results);
        fprintf(output, "\n");
    } else {
        print_final_summary(output, *tests_results);
    }
}

void print_summary_line(FILE * output, struct tests_results * results)
{
    unsigned int error_count = results->error_count + results->broken_files_count;

    if (diff_use_colors) {
        if (results->passed_count > 0) {
            fprintf(output, "\033[32mPassed: %u\033[0m", results->passed_count);
        } else {
            fprintf(output, "Passed: %u", results->passed_count);
        }

        fprintf(output, ", ");

        if (results->skipped_count > 0) {
            fprintf(output, "\033[33mSkipped: %u\033[0m", results->skipped_count);
        } else {
            fprintf(output, "Skipped: %u", results->skipped_count);
        }

        fprintf(output, ", ");

        if (error_count > 0) {
            fprintf(output, "\033[31mErrors: %u\033[0m", error_count);
        } else {
            fprintf(output, "Errors: %u", error_count);
        }

        fprintf(output, ", ");

        if (results->failure_count > 0) {
            fprintf(output, "\033[31mFailed: %u\033[0m", results->failure_count);
        } else {
            fprintf(output, "Failed: %u", results->failure_count);
        }

        fprintf(output, ", ");

        if (results->incomplete_count > 0) {
            fprintf(output, "\033[33mIncomplete: %u\033[0m", results->incomplete_count);
        } else {
            fprintf(output, "Incomplete: %u", results->incomplete_count);
        }
    } else {
        fprintf(
            output,
            "Passed: %u, Skipped: %u, Errors: %u, Failed: %u, Incomplete: %u",
            results->passed_count,
            results->skipped_count,
            error_count,
            results->failure_count,
            results->incomplete_count
        );
    }
}

void print_final_summary(FILE * output, struct tests_results * results)
{
    unsigned int total_ms = (unsigned int)results->total_elapsed_ms;
    unsigned int minutes = total_ms / 60000;
    unsigned int seconds = (total_ms % 60000) / 1000;
    unsigned int ms = total_ms % 1000;
    bool has_failures = results->failure_count > 0
        || results->error_count > 0
        || results->broken_files_count > 0
        || results->incomplete_count > 0;

    fprintf(output, "Time: %02u:%02u.%03u\n", minutes, seconds, ms);

    if (diff_use_colors) {
        if (has_failures) {
            fprintf(output, "\033[41;30m FAILED! \033[0m\n");
        } else if (results->skipped_count > 0) {
            fprintf(output, "\033[43;30m OK, but some tests were skipped! \033[0m\n");
        } else {
            fprintf(output, "\033[42;30m OK! \033[0m\n");
        }
    } else {
        if (has_failures) {
            fprintf(output, "FAILED!\n");
        } else if (results->skipped_count > 0) {
            fprintf(output, "OK, but some tests were skipped!\n");
        } else {
            fprintf(output, "OK!\n");
        }
    }

    print_summary_line(output, results);
    fprintf(output, "\n");
}
