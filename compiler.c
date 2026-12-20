#include <memory.h>
#include <assert.h>

#include "headers/compiler.h"
#include "headers/token.h"
#include "headers/parse.h"
#include "headers/util.h"
#include "headers/errors.h"
#include "headers/allocator.h"
#include "headers/ast.h"
#include "headers/source.h"


#define WHEN_RUN_REQUIREMENT_NAME           "whenRun"
#define GIVEN_REQUIREMENT_NAME              "given"
#define EXPECT_OUTPUT_REQUIREMENT_NAME      "expectOutput"
#define EXPECT_EXIT_CODE_REQUIREMENT_NAME   "expectExitCode"
#define SHOULD_BE_SKIPPED_REQUIREMENT_NAME  "shouldBeSkipped"

#define MAX_EXIT_CODE (255)

#define TEST_PROGRAM_RUNNER_STREAM_STDOUT_NAME  "stdout"
#define TEST_PROGRAM_RUNNER_STREAM_STDERR_NAME  "stderr"


struct test_requirement_compiler_context
{
    struct ast_requirement * requirement;
    struct program_runner_test * test;
    bool has_expected_stdout;
    bool has_expected_stderr;
};

typedef struct abstract_test * test_compiler_func(struct ast_test * ast_test);
typedef void test_requirement_compiler_func(struct test_requirement_compiler_context * context);

static struct test_suite * do_compile_test_suite(struct source * source, struct slist * ast_tests);
static struct abstract_test * compile_test(struct ast_test * ast_test);
static struct abstract_test * program_runner_test_compiler(struct ast_test * ast_test);
static void test_arguments_compiler(struct abstract_test * test, struct ast_test * ast_test);


static struct ast_requirement * find_ast_requirement_by_name(
    struct ast_test * ast_test,
    const char * requirement_name
);
static test_compiler_func * resolve_test_compiler_func(struct ast_test * ast_test);
static test_requirement_compiler_func * resolve_test_requirement_compiler(struct ast_requirement * requirement);
static int resolve_stream_code_by_name(struct string * name);

static struct test_suite * make_test_suite(struct source * source, const char * name, unsigned int tests_count);
static struct program_runner_test * make_program_runner_test(void);


static void given_test_requirement_compiler(struct test_requirement_compiler_context * context);
static void when_run_requirement_compiler(struct test_requirement_compiler_context * context);
static void expect_output_requirement_compiler(struct test_requirement_compiler_context * context);
static void expect_exit_code_requirement_compiler(struct test_requirement_compiler_context * context);
static void should_be_skipped_requirement_compiler(struct test_requirement_compiler_context * context);
static void unknown_test_requirement_compiler(struct test_requirement_compiler_context * context);
static void duplicate_requirement_error(struct test_requirement_compiler_context * context);

static struct string empty_content = {"", 0, STRING_FLAG_DONT_RELEASE};


struct test_suite * compile_test_suite(struct source * source)
{
    assert(source != NULL);

    /* it's static, because the values of local variables may be lost after longjmp */
    static struct tokenizer_context context;
    struct test_suite * test_suite = NULL;
    jmp_buf error_handler;

    init_tokenizer_context(&context, source->filename);

    source_error_handler = &error_handler;
    if (setjmp(error_handler) == 0) {
        test_suite = do_compile_test_suite(source, parse_test_suite(&context));
    }
    source_error_handler = NULL;

    free_tokenizer_context(&context);

    return test_suite;
}

struct test_suite * do_compile_test_suite(struct source * source, struct slist * ast_tests)
{
    assert(source != NULL);
    assert(ast_tests != NULL);

    const char * name = basename(source->filename);
    if (name == NULL) {
        name = "<unnamed>";
    }

    struct abstract_test * test;
    struct ast_test * ast_test;

    struct test_suite * test_suite = make_test_suite(source, name, slist_count(ast_tests));

    unsigned int i = 0;

    slist_foreach(iterator, ast_tests, {
        ast_test = list_get_owner(iterator, struct ast_test, list_entry);
        test = compile_test(ast_test);
        test->test_suite = test_suite;
        test_suite->tests[i++] = test;
    });

    return test_suite;
}

struct test_suite * make_test_suite(struct source * source, const char * name, unsigned int tests_count)
{
    struct test_suite * test_suite = memory_blob_pool_alloc_zeroed(&memory_pool, sizeof(struct test_suite));
    test_suite->name = name;
    test_suite->source = source;
    test_suite->tests_count = tests_count;
    test_suite->tests = (struct abstract_test **) memory_blob_pool_alloc(&memory_pool, tests_count * sizeof(void *));
    return test_suite;
}

struct abstract_test * compile_test(struct ast_test * ast_test)
{
    assert(ast_test != NULL);

    test_compiler_func * test_compiler = resolve_test_compiler_func(ast_test);
    if (test_compiler == NULL) {
        jcunit_source_error(ast_test->position, "Cannot find any compiler to compile the test!");
    }
    struct abstract_test * test = test_compiler(ast_test);

    if ((test->flags & TEST_COMPLETE_MASK) != TEST_COMPLETE_MASK) {
        test->flags |= TEST_FLAG_INCOMPLETE;
    }

    return test;
}

test_compiler_func * resolve_test_compiler_func(struct ast_test * ast_test)
{
    assert(ast_test != NULL);

    struct ast_requirement * requirement = find_ast_requirement_by_name(ast_test, WHEN_RUN_REQUIREMENT_NAME);
    if (requirement != NULL) {
        return program_runner_test_compiler;
    }
    return NULL;
}

struct ast_requirement * find_ast_requirement_by_name(
    struct ast_test * ast_test,
    const char * requirement_name
) {
    assert(ast_test != NULL);
    size_t len = strlen(requirement_name);
    struct ast_requirement * requirement;
    slist_foreach(iterator, &ast_test->requirements, {
        requirement = list_get_owner(iterator, struct ast_requirement, list_entry);
        if (requirement->name->len == len && strncmp(requirement->name->value, requirement_name, len) == 0) {
            return requirement;
        }
    });
    return NULL;
}

struct abstract_test * program_runner_test_compiler(struct ast_test * ast_test)
{
    struct test_requirement_compiler_context context;
    struct program_runner_test * test = make_program_runner_test();

    context.has_expected_stdout = false;
    context.has_expected_stderr = false;

    test_arguments_compiler((struct abstract_test *) test, ast_test);
    slist_foreach(iterator, &ast_test->requirements, {
        struct ast_requirement * requirement = list_get_owner(iterator, struct ast_requirement, list_entry);
        test_requirement_compiler_func * test_requirement_compiler = resolve_test_requirement_compiler(requirement);
        context.test = test;
        context.requirement = requirement;
        test_requirement_compiler(&context);
    });
    if (
        test->program_args != NULL
        && strstr(test->program_args->value, "{{file}}") != NULL
        && (
            test->given_type == TEST_PROGRAM_RUNNER_GIVEN_TYPE_NONE
            || test->given_type == TEST_PROGRAM_RUNNER_GIVEN_TYPE_STDIN
        )
    ) {
        jcunit_source_error(
            find_ast_requirement_by_name(ast_test, WHEN_RUN_REQUIREMENT_NAME)->position,
            "The '{{file}}' placeholder in args requires a file-based given (\"file\" or \"reference\"), not \"none\" or \"stdin\"!"
        );
    }
    return (struct abstract_test *) test;
}

struct program_runner_test * make_program_runner_test(void)
{
    struct program_runner_test * test = memory_blob_pool_alloc_zeroed(&memory_pool, sizeof(struct program_runner_test));
    test->base.kind = TEST_KIND_PROGRAM_RUNNER;
    return test;
}

test_requirement_compiler_func * resolve_test_requirement_compiler(struct ast_requirement * requirement)
{
    const char * requirement_name = requirement->name->value;
    if (strcmp(GIVEN_REQUIREMENT_NAME, requirement_name) == 0) {
        return given_test_requirement_compiler;
    }
    if (strcmp(WHEN_RUN_REQUIREMENT_NAME, requirement_name) == 0) {
        return when_run_requirement_compiler;
    }
    if (strcmp(EXPECT_OUTPUT_REQUIREMENT_NAME, requirement_name) == 0) {
        return expect_output_requirement_compiler;
    }
    if (strcmp(EXPECT_EXIT_CODE_REQUIREMENT_NAME, requirement_name) == 0) {
        return expect_exit_code_requirement_compiler;
    }
    if (strcmp(SHOULD_BE_SKIPPED_REQUIREMENT_NAME, requirement_name) == 0) {
        return should_be_skipped_requirement_compiler;
    }
    return unknown_test_requirement_compiler;
}

void given_test_requirement_compiler(struct test_requirement_compiler_context * context)
{
    if (context->test->base.flags & TEST_FLAG_HAS_GIVEN) {
        duplicate_requirement_error(context);
    }
    struct string * given_type = NULL, * given_filename = NULL, * given_path = NULL;
    slist_foreach(iterator, &context->requirement->arguments, {
        struct ast_requirement_argument * argument = list_get_owner(
                iterator,
        struct ast_requirement_argument,
        list_entry
        );
        if (argument->name == NULL) {
            given_type = argument->value;
            continue;
        }
        if (strcmp("type", argument->name->value) == 0) {
            if (given_type != NULL) {
                jcunit_source_error(context->requirement->position, "Cannot be both definition of 'type' named and unnamed or redefinition of 'type' for the 'given' requirement!");
            }
            given_type = argument->value;
            continue;
        }
        if (strcmp("filename", argument->name->value) == 0) {
            if (given_filename != NULL) {
                jcunit_source_error(context->requirement->position, "Cannot be both redefinition of 'filename' for the 'given' requirement!");
            }
            given_filename = argument->value;
            continue;
        }
        if (strcmp("path", argument->name->value) == 0) {
            if (given_path != NULL) {
                jcunit_source_error(context->requirement->position, "Cannot be both redefinition of 'path' for the 'given' requirement!");
            }
            given_path = argument->value;
            continue;
        }
        jcunit_source_error(context->requirement->position, "Unknown named argument '%s' for the 'given' requirement!", argument->name->value);
    });
    if (given_type == NULL) {
        jcunit_source_error(context->requirement->position, "Missing the 'type' named argument (can be unnamed) for the 'given' requirement!");
    }
    if (given_type->len == 0) {
        jcunit_source_error(context->requirement->position, "The type cannot be empty for the 'given' requirement!");
    }
    if (string_equals_with_cstring(given_type, "none")) {
        if (given_filename != NULL) {
            jcunit_source_error(context->requirement->position, "The 'filename' argument is not allowed for 'none' given type!");
        }
        if (given_path != NULL) {
            jcunit_source_error(context->requirement->position, "The 'path' argument is not allowed for 'none' given type!");
        }
        if (context->requirement->content != NULL) {
            jcunit_source_error(context->requirement->position, "The content is not allowed for 'none' given type!");
        }
        context->test->given_type = TEST_PROGRAM_RUNNER_GIVEN_TYPE_NONE;
        context->test->base.flags |= TEST_FLAG_HAS_GIVEN;
        return;
    }
    if (string_equals_with_cstring(given_type, "reference")) {
        if (given_path == NULL || given_path->len == 0) {
            jcunit_source_error(context->requirement->position, "The 'path' argument is required for 'reference' given type!");
        }
        if (given_filename != NULL) {
            jcunit_source_error(context->requirement->position, "The 'filename' argument is not allowed for 'reference' given type!");
        }
        if (context->requirement->content != NULL) {
            jcunit_source_error(context->requirement->position, "The content is not allowed for 'reference' given type!");
        }
        context->test->given_type = TEST_PROGRAM_RUNNER_GIVEN_TYPE_REFERENCE;
        context->test->given_path = given_path;
        context->test->base.flags |= TEST_FLAG_HAS_GIVEN;
        string_protect(given_path);
        return;
    }
    if (string_equals_with_cstring(given_type, "stdin")) {
        if (given_filename != NULL) {
            jcunit_source_error(context->requirement->position, "The 'filename' argument is not allowed for 'stdin' given type!");
        }
        if (given_path != NULL) {
            jcunit_source_error(context->requirement->position, "The 'path' argument is not allowed for 'stdin' given type!");
        }
        context->test->given_type = TEST_PROGRAM_RUNNER_GIVEN_TYPE_STDIN;
        context->test->given_file_content = context->requirement->content;
        context->test->base.flags |= TEST_FLAG_HAS_GIVEN;
        string_protect(context->requirement->content);
        return;
    }
    if (!string_equals_with_cstring(given_type, "file")) {
        jcunit_source_error(context->requirement->position, "The unknown \"%s\" given type!", given_type->value);
    }
    if (given_path != NULL) {
        jcunit_source_error(context->requirement->position, "The 'path' argument is not allowed for 'file' given type!");
    }
    if (given_filename != NULL) {
        if (given_filename->len == 0) {
            jcunit_source_error(context->requirement->position, "The filename cannot be empty for the 'given' requirement!");
        }
        if (given_filename->len > MAX_TEST_GIVEN_FILENAME_LEN) {
            jcunit_source_error(context->requirement->position, "Too long 'filename' of the 'given' requirement!");
        }
        if (strchr(given_filename->value, '/') != NULL) {
            jcunit_source_error(context->requirement->position, "Cannot be any path separators in 'filename' argument of the 'given' requirement!");
        }
    }
    context->test->given_type = TEST_PROGRAM_RUNNER_GIVEN_TYPE_FILE;
    context->test->given_file_content = context->requirement->content;
    context->test->given_filename = given_filename;
    context->test->base.flags |= TEST_FLAG_HAS_GIVEN;
    string_protect(context->requirement->content);
    string_protect(given_filename);
}

void when_run_requirement_compiler(struct test_requirement_compiler_context * context)
{
    if (context->test->base.flags & TEST_FLAG_HAS_WHEN) {
        duplicate_requirement_error(context);
    }
    if (context->requirement->content != NULL) {
        jcunit_source_error(context->requirement->position, "The 'whenRun' requirement must not contain any content!");
    }
    struct string * program = NULL, * args = NULL;
    slist_foreach(argument_iterator, &context->requirement->arguments, {
        struct ast_requirement_argument * argument = list_get_owner(
            argument_iterator,
            struct ast_requirement_argument,
            list_entry
        );
        if (argument->name == NULL) {
            program = argument->value;
            continue;
        }
        if (strcmp("program", argument->name->value) == 0) {
            if (program != NULL) {
                jcunit_source_error(context->requirement->position, "Cannot be both definition of 'program' named and unnamed for the 'whenRun' requirement!");
            }
            program = argument->value;
            continue;
        }
        if (argument->name != NULL && strcmp("args", argument->name->value) == 0) {
            args = argument->value;
            continue;
        }
        jcunit_source_error(context->requirement->position, "Unknown named argument '%s' for the 'whenRun' requirement!", argument->name->value);
    });
    if (program == NULL) {
        jcunit_source_error(context->requirement->position, "Missing the 'program' named argument (can be unnamed) for the 'whenRun' requirement!");
    }
    if (program->len == 0) {
        jcunit_source_error(context->requirement->position, "The program cannot be empty for the 'whenRun' requirement!");
    }
    if (args != NULL && args->len == 0) {
        jcunit_source_error(context->requirement->position, "The args cannot be empty for the 'whenRun' requirement!");
    }
    if (args != NULL) {
        char * rest = (char *)duplicate_cstring(args->value);
        bool is_quote_closed = true;
        while (is_quote_closed && take_argument(&rest, &is_quote_closed) != NULL);
        if (!is_quote_closed) {
            jcunit_source_error(context->requirement->position, "An unterminated quote in the args of the 'whenRun' requirement!");
        }
    }
    context->test->program_path = program;
    context->test->program_args = args;
    context->test->base.flags |= TEST_FLAG_HAS_WHEN;
    string_protect(program);
    string_protect(args);
}

void expect_output_requirement_compiler(struct test_requirement_compiler_context * context)
{
    struct string * content = context->requirement->content;
    unsigned int arguments_count = slist_count(&context->requirement->arguments);
    if (arguments_count == 0) {
        jcunit_source_error(context->requirement->position, "No arguments are given for 'expectOutput' directive!");
    }
    struct ast_requirement_argument * argument = list_get_owner(
        context->requirement->arguments.next,
        struct ast_requirement_argument,
        list_entry
    );
    if (argument->name != NULL && strcmp("stream", argument->name->value) != 0) {
        jcunit_source_error(context->requirement->position, "Unexpected named argument '%s' for the 'expectOutput' requirement!", argument->name->value);
    }
    if (argument->value->len == 0) {
        jcunit_source_error(context->requirement->position, "The stream name cannot be empty for the 'expectOutput' requirement!");
    }
    int stream_code = resolve_stream_code_by_name(argument->value);
    if (stream_code == TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_UNKNOWN) {
        jcunit_source_error(
            context->requirement->position,
            "The unknown stream name \"%s\" for 'expectOutput' requirement!",
            argument->value->value
        );
    }
    if (content == NULL) {
        content = &empty_content;
    }
    if (stream_code == TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_STDOUT) {
        if (context->has_expected_stdout) {
            duplicate_requirement_error(context);
        }
        context->has_expected_stdout = true;
        context->test->expected_stdout = content;
    } else {
        if (context->has_expected_stderr) {
            duplicate_requirement_error(context);
        }
        context->has_expected_stderr = true;
        context->test->expected_stderr = content;
    }
    context->test->base.flags |= TEST_FLAG_HAS_THEN;
    string_protect(content);
}

void expect_exit_code_requirement_compiler(struct test_requirement_compiler_context * context)
{
    struct ast_requirement_argument * argument;

    if (context->test->base.flags & TEST_FLAG_HAS_EXIT_CODE) {
        duplicate_requirement_error(context);
    }
    if (context->requirement->content != NULL) {
        jcunit_source_error(context->requirement->position, "The 'expectExitCode' requirement must not contain any content!");
    }
    if (slist_count(&context->requirement->arguments) != 1) {
        jcunit_source_error(context->requirement->position, "The 'expectExitCode' requirement must have exactly one argument!");
    }
    argument = list_get_owner(
        context->requirement->arguments.next,
        struct ast_requirement_argument,
        list_entry
    );
    if (argument->name != NULL && strcmp("code", argument->name->value) != 0) {
        jcunit_source_error(context->requirement->position, "Unknown named argument '%s' for the 'expectExitCode' requirement!", argument->name->value);
    }
    if (!parse_number(argument->value->value, MAX_EXIT_CODE, &context->test->expected_exit_code)) {
        jcunit_source_error(
            context->requirement->position,
            "The exit code must be a number from 0 to %d for the 'expectExitCode' requirement!",
            MAX_EXIT_CODE
        );
    }
    context->test->base.flags |= TEST_FLAG_HAS_EXIT_CODE | TEST_FLAG_HAS_THEN;
}

void should_be_skipped_requirement_compiler(struct test_requirement_compiler_context * context)
{
    if (context->test->base.flags & TEST_FLAG_SKIPPED) {
        duplicate_requirement_error(context);
    }
    context->test->base.flags |= TEST_FLAG_SKIPPED;
}

void unknown_test_requirement_compiler(struct test_requirement_compiler_context * context)
{
    jcunit_source_error(
        context->requirement->position,
        "An unknown '%s' requirement for the test '%s'!",
        context->requirement->name->value,
        context->test->base.name->value
    );
}

void duplicate_requirement_error(struct test_requirement_compiler_context * context)
{
    jcunit_source_error(
        context->requirement->position,
        "The duplicate '%s' requirement for the test '%s'!",
        context->requirement->name->value,
        context->test->base.name->value
    );
}

int resolve_stream_code_by_name(struct string * name)
{
    if (string_equals_with_cstring(name, TEST_PROGRAM_RUNNER_STREAM_STDOUT_NAME)) {
        return TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_STDOUT;
    }
    if (string_equals_with_cstring(name, TEST_PROGRAM_RUNNER_STREAM_STDERR_NAME)) {
        return TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_STDERR;
    }
    return TEST_PROGRAM_RUNNER_EXPECT_OUTPUT_STREAM_UNKNOWN;
}

void test_arguments_compiler(struct abstract_test * test, struct ast_test * ast_test)
{
    struct string * name = NULL;
    slist_foreach(iterator, &ast_test->arguments, {
        struct ast_requirement_argument * argument = list_get_owner(
            iterator,
            struct ast_requirement_argument,
            list_entry
        );
        if (argument->name == NULL) {
            name = argument->value;
            continue;
        }
        if (strcmp("name", argument->name->value) == 0) {
            if (name != NULL) {
                jcunit_source_error(ast_test->position, "Cannot be both definition of 'name' named and unnamed for the 'test' directive!");
            }
            name = argument->value;
            continue;
        }
        if (strcmp("timeout", argument->name->value) == 0) {
            if (test->flags & TEST_FLAG_HAS_TIMEOUT) {
                jcunit_source_error(ast_test->position, "Cannot be redefinition of 'timeout' for the 'test' directive!");
            }
            if (!parse_number(argument->value->value, MAX_TEST_TIMEOUT, &test->timeout)) {
                jcunit_source_error(
                    ast_test->position,
                    "The 'timeout' must be a number of seconds from 0 to %d for the 'test' directive!",
                    MAX_TEST_TIMEOUT
                );
            }
            test->flags |= TEST_FLAG_HAS_TIMEOUT;
            continue;
        }
        jcunit_source_error(ast_test->position, "Unknown named argument '%s' for the 'test' directive!", argument->name->value);
    });
    if (name == NULL) {
        jcunit_source_error(ast_test->position, "Missing the 'name' named argument (can be unnamed) for the 'test' directive!");
    }
    if (name->len == 0) {
        jcunit_source_error(ast_test->position, "The 'name' cannot be empty for the 'test' directive!");
    }
    string_protect(name);
    test->name = name;
}
