#include <stdio.h>
#include <stdbool.h>
#include <string.h>


#include "headers/diff.h"
#include "headers/allocator.h"
#include "headers/match.h"


#define ANSI_COLOR_RED     "\033[31m"
#define ANSI_COLOR_GREEN   "\033[32m"
#define ANSI_COLOR_RESET   "\033[0m"

#define MAX_LCS_TABLE_SIZE (1024 * 1024)

int diff_use_colors = 0;

struct diff_line {
    const char * start;
    unsigned int len;
    bool is_newline_missing;   /* it is set only when the other side ends with a newline */
};

struct diff_lines {
    struct diff_line * lines;
    unsigned int count;
};


static unsigned int count_lines(const char * str, unsigned int len);
static struct diff_lines split_lines(const char * str, unsigned int len);
static void mark_missing_newline(
    struct diff_lines * expected,
    struct diff_lines * actual,
    const char * exp_str,
    unsigned int exp_len,
    const char * act_str,
    unsigned int act_len
);
static int lines_equal(struct diff_line * a, struct diff_line * b);
static struct diff_lines slice_lines(struct diff_lines * lines, unsigned int start, unsigned int end);
static void print_changed_lines(FILE * output, struct diff_lines * expected, struct diff_lines * actual);
static void print_lines_with_prefix(FILE * output, char prefix, struct diff_lines * lines);
static void print_line_with_prefix(FILE * output, char prefix, struct diff_line * line);


void print_diff(FILE * output, struct string * expected, struct string * actual)
{
    struct diff_lines exp_lines, act_lines;
    struct diff_lines common_start, common_end, exp_changed, act_changed;
    unsigned int start = 0, exp_end, act_end;

    const char * exp_str = (expected != NULL) ? expected->value : "";
    unsigned int exp_len = (expected != NULL) ? expected->len : 0;
    const char * act_str = (actual != NULL) ? actual->value : "";
    unsigned int act_len = (actual != NULL) ? actual->len : 0;

    exp_lines = split_lines(exp_str, exp_len);
    act_lines = split_lines(act_str, act_len);
    mark_missing_newline(&exp_lines, &act_lines, exp_str, exp_len, act_str, act_len);

    exp_end = exp_lines.count;
    act_end = act_lines.count;

    while (exp_end > 0 && act_end > 0 && lines_equal(&exp_lines.lines[exp_end - 1], &act_lines.lines[act_end - 1])) {
        --exp_end;
        --act_end;
    }
    while (start < exp_end && start < act_end && lines_equal(&exp_lines.lines[start], &act_lines.lines[start])) {
        ++start;
    }

    common_start = slice_lines(&exp_lines, 0, start);
    exp_changed = slice_lines(&exp_lines, start, exp_end);
    act_changed = slice_lines(&act_lines, start, act_end);
    common_end = slice_lines(&exp_lines, exp_end, exp_lines.count);

    fprintf(output, "--- Expected\n+++ Actual\n");

    print_lines_with_prefix(output, ' ', &common_start);
    print_changed_lines(output, &exp_changed, &act_changed);
    print_lines_with_prefix(output, ' ', &common_end);
}


void print_changed_lines(FILE * output, struct diff_lines * expected, struct diff_lines * actual)
{
    unsigned int * lcs_table;
    unsigned int i, j, rows, cols;
    size_t table_size;

    rows = expected->count + 1;
    cols = actual->count + 1;
    table_size = (size_t) rows * cols * sizeof(unsigned int);

    if (table_size > MAX_LCS_TABLE_SIZE) {
        print_lines_with_prefix(output, '-', expected);
        print_lines_with_prefix(output, '+', actual);
        return;
    }

    lcs_table = (unsigned int *) memory_blob_pool_alloc(&memory_pool, table_size);
    memset(lcs_table, 0, table_size);

    for (i = 1; i < rows; ++i) {
        for (j = 1; j < cols; ++j) {
            if (lines_equal(&expected->lines[i - 1], &actual->lines[j - 1])) {
                lcs_table[i * cols + j] = lcs_table[(i - 1) * cols + (j - 1)] + 1;
            } else {
                unsigned int up = lcs_table[(i - 1) * cols + j];
                unsigned int left = lcs_table[i * cols + (j - 1)];
                lcs_table[i * cols + j] = (up > left) ? up : left;
            }
        }
    }

    {
        unsigned int stack_size = expected->count + actual->count;
        char * actions;
        unsigned int * indices;
        unsigned int top = 0;
        unsigned int k;

        actions = (char *) memory_blob_pool_alloc(&memory_pool, stack_size * sizeof(char));
        indices = (unsigned int *) memory_blob_pool_alloc(&memory_pool, stack_size * sizeof(unsigned int));

        i = expected->count;
        j = actual->count;

        while (i > 0 || j > 0) {
            if (i > 0 && j > 0 && lines_equal(&expected->lines[i - 1], &actual->lines[j - 1])) {
                actions[top] = ' ';
                indices[top] = i - 1;
                ++top;
                --i;
                --j;
            } else if (j > 0 && (i == 0 || lcs_table[i * cols + (j - 1)] >= lcs_table[(i - 1) * cols + j])) {
                actions[top] = '+';
                indices[top] = j - 1;
                ++top;
                --j;
            } else {
                actions[top] = '-';
                indices[top] = i - 1;
                ++top;
                --i;
            }
        }

        for (k = top; k > 0; --k) {
            char action = actions[k - 1];
            unsigned int idx = indices[k - 1];
            struct diff_lines * source = (action == '+') ? actual : expected;

            print_line_with_prefix(output, action, &source->lines[idx]);
        }
    }
}


struct diff_lines slice_lines(struct diff_lines * lines, unsigned int start, unsigned int end)
{
    struct diff_lines result;
    result.count = end - start;
    result.lines = result.count > 0 ? lines->lines + start : NULL;
    return result;
}


unsigned int count_lines(const char * str, unsigned int len)
{
    unsigned int count = 0;
    unsigned int i;

    if (len == 0) {
        return 0;
    }

    for (i = 0; i < len; ++i) {
        if (str[i] == '\n') {
            ++count;
        }
    }

    if (len > 0 && str[len - 1] != '\n') {
        ++count;
    }

    return count;
}


struct diff_lines split_lines(const char * str, unsigned int len)
{
    struct diff_lines result;
    unsigned int line_count;
    unsigned int i, line_idx;
    const char * line_start;

    line_count = count_lines(str, len);

    result.count = line_count;

    if (line_count == 0) {
        result.lines = NULL;
        return result;
    }

    result.lines = (struct diff_line *) memory_blob_pool_alloc(
        &memory_pool,
        line_count * sizeof(struct diff_line)
    );

    line_start = str;
    line_idx = 0;

    for (i = 0; i < len; ++i) {
        if (str[i] == '\n') {
            result.lines[line_idx].start = line_start;
            result.lines[line_idx].len = (unsigned int)(str + i - line_start);
            result.lines[line_idx].is_newline_missing = false;
            ++line_idx;
            line_start = str + i + 1;
        }
    }

    if (line_start < str + len) {
        result.lines[line_idx].start = line_start;
        result.lines[line_idx].len = (unsigned int)(str + len - line_start);
        result.lines[line_idx].is_newline_missing = false;
    }

    return result;
}


void mark_missing_newline(
    struct diff_lines * expected,
    struct diff_lines * actual,
    const char * exp_str,
    unsigned int exp_len,
    const char * act_str,
    unsigned int act_len
) {
    bool has_exp_newline, has_act_newline;

    if (exp_len == 0 || act_len == 0 || pattern_ends_with_any(exp_str, exp_len)) {
        return;
    }

    has_exp_newline = exp_str[exp_len - 1] == '\n';
    has_act_newline = act_str[act_len - 1] == '\n';

    if (has_act_newline && !has_exp_newline) {
        expected->lines[expected->count - 1].is_newline_missing = true;
    }
    if (has_exp_newline && !has_act_newline) {
        actual->lines[actual->count - 1].is_newline_missing = true;
    }
}


int lines_equal(struct diff_line * a, struct diff_line * b)
{
    return a->is_newline_missing == b->is_newline_missing
        && pattern_match(a->start, a->len, b->start, b->len);
}


void print_lines_with_prefix(FILE * output, char prefix, struct diff_lines * lines)
{
    unsigned int i;
    for (i = 0; i < lines->count; ++i) {
        print_line_with_prefix(output, prefix, &lines->lines[i]);
    }
}


void print_line_with_prefix(FILE * output, char prefix, struct diff_line * line)
{
    const char * color = NULL;

    if (diff_use_colors) {
        if (prefix == '-') {
            color = ANSI_COLOR_RED;
        } else if (prefix == '+') {
            color = ANSI_COLOR_GREEN;
        }
    }

    if (color != NULL) {
        fprintf(output, "%s", color);
    }

    fprintf(output, "%c", prefix);
    fwrite(line->start, sizeof(char), line->len, output);

    if (color != NULL) {
        fprintf(output, "%s", ANSI_COLOR_RESET);
    }

    fprintf(output, "\n");

    if (line->is_newline_missing) {
        fprintf(output, "\\ No newline at end of output\n");
    }
}
