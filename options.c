#include <stdlib.h>
#include <string.h>

#include "headers/options.h"
#include "headers/errors.h"
#include "headers/application.h"
#include "headers/compiler.h"
#include "headers/util.h"


void parse_options(int argc, char * argv[], struct application_context * application_context)
{
    int i;
    char * arg;
    const char * env_no_cache = getenv("JCUNIT_NO_CACHE");
    if (env_no_cache != NULL && strcmp(env_no_cache, "1") == 0) {
        application_context->options |= OPTION_NO_CACHE;
    }
    for(i = 1; i < argc; ++i) {
        arg = argv[i];
        if (strcmp("--version", arg) == 0) {
            application_context->options |= OPTION_SHOW_VERSION;
            continue;
        }
        if (strncmp("--run-mode=", arg, sizeof("--run-mode=") - 1) == 0) {
            const char * run_mode = arg + sizeof("--run-mode=") - 1;
            if (strcmp(run_mode, "detail") == 0) {
                application_context->run_mode = RUN_MODE_DETAIL;
                continue;
            }
            if (strcmp(run_mode, "passthrough") == 0) {
                application_context->run_mode = RUN_MODE_PASSTHROUGH;
                continue;
            }
            jcunit_fatal_error("The unknown run mode '%s'!", run_mode);
        }
        if (strncmp("--timeout=", arg, sizeof("--timeout=") - 1) == 0) {
            if (!parse_number(arg + sizeof("--timeout=") - 1, MAX_TEST_TIMEOUT, &application_context->timeout)) {
                jcunit_fatal_error("The timeout must be a number of seconds from 0 to %d!", MAX_TEST_TIMEOUT);
            }
            continue;
        }
        if (strcmp("--help", arg) == 0) {
            application_context->options |= OPTION_SHOW_HELP;
            continue;
        }
        if (strcmp("--colors", arg) == 0) {
            application_context->options |= OPTION_USE_COLORS;
            continue;
        }
        if (strcmp("--no-cache", arg) == 0) {
            application_context->options |= OPTION_NO_CACHE;
            continue;
        }
        if (strcmp("--clear-cache", arg) == 0) {
            application_context->options |= OPTION_CLEAR_CACHE;
            continue;
        }
        if (strcmp("--no-summary", arg) == 0) {
            application_context->options |= OPTION_NO_SUMMARY;
            continue;
        }
        if (strncmp("--", arg, 2) == 0) {
            jcunit_fatal_error("The unknown option: %s!", arg);
        }
    }
}
