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
/* the paths of the Myers algorithm take about 2 * MAX_DIFFERENCES^2 bytes */
#define MAX_DIFFERENCES (700)

/* longer runs of identical lines are folded except the lines around the changes */
#define MAX_UNFOLDED_LINES (10)
#define CONTEXT_LINES (3)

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

/* the identical lines are always consecutive lines of expected, so only the first one is stored */
struct diff_printer {
    FILE * output;
    struct diff_line * identical_lines;
    unsigned int identical_count;
    bool has_changes;
};

/* the actions are collected from the end to the start */
struct diff_actions {
    char * prefixes;
    unsigned int * indices;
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
static void print_changed_lines(struct diff_printer * printer, struct diff_lines * expected, struct diff_lines * actual);
static void find_actions_by_lcs(
    struct diff_lines * expected,
    struct diff_lines * actual,
    size_t table_size,
    struct diff_actions * actions
);
static bool find_actions_by_myers(
    struct diff_lines * expected,
    struct diff_lines * actual,
    struct diff_actions * actions
);
static bool is_insertion(const int * previous_path, int differences, int index);
static void add_action(struct diff_actions * actions, char prefix, unsigned int index);
static void print_lines(struct diff_printer * printer, char prefix, struct diff_lines * lines);
static void print_line(struct diff_printer * printer, char prefix, struct diff_line * line);
static void print_identical_lines(struct diff_printer * printer, bool is_end);
static void print_line_with_prefix(FILE * output, char prefix, struct diff_line * line);


void print_diff(FILE * output, struct string * expected, struct string * actual)
{
    struct diff_lines exp_lines, act_lines;
    struct diff_lines common_start, common_end, exp_changed, act_changed;
    struct diff_printer printer;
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

    printer.output = output;
    printer.identical_lines = NULL;
    printer.identical_count = 0;
    printer.has_changes = false;

    print_lines(&printer, ' ', &common_start);
    print_changed_lines(&printer, &exp_changed, &act_changed);
    print_lines(&printer, ' ', &common_end);
    print_identical_lines(&printer, true);
}


void print_changed_lines(struct diff_printer * printer, struct diff_lines * expected, struct diff_lines * actual)
{
    struct diff_actions actions;
    unsigned int max_actions = expected->count + actual->count;
    size_t table_size = (size_t) (expected->count + 1) * (actual->count + 1) * sizeof(unsigned int);
    unsigned int i;

    if (expected->count == 0 || actual->count == 0) {
        print_lines(printer, '-', expected);
        print_lines(printer, '+', actual);
        return;
    }

    actions.prefixes = (char *) memory_blob_pool_alloc(&memory_pool, max_actions * sizeof(char));
    actions.indices = (unsigned int *) memory_blob_pool_alloc(&memory_pool, max_actions * sizeof(unsigned int));
    actions.count = 0;

    if (table_size <= MAX_LCS_TABLE_SIZE) {
        find_actions_by_lcs(expected, actual, table_size, &actions);
    } else if (!find_actions_by_myers(expected, actual, &actions)) {
        print_lines(printer, '-', expected);
        print_lines(printer, '+', actual);
        return;
    }

    for (i = actions.count; i > 0; --i) {
        char prefix = actions.prefixes[i - 1];
        struct diff_lines * source = (prefix == '+') ? actual : expected;

        print_line(printer, prefix, &source->lines[actions.indices[i - 1]]);
    }
}


void find_actions_by_lcs(
    struct diff_lines * expected,
    struct diff_lines * actual,
    size_t table_size,
    struct diff_actions * actions
) {
    unsigned int * lcs_table;
    unsigned int i, j, rows, cols;

    rows = expected->count + 1;
    cols = actual->count + 1;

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

    i = expected->count;
    j = actual->count;

    while (i > 0 || j > 0) {
        if (i > 0 && j > 0 && lines_equal(&expected->lines[i - 1], &actual->lines[j - 1])) {
            add_action(actions, ' ', --i);
            --j;
        } else if (j > 0 && (i == 0 || lcs_table[i * cols + (j - 1)] >= lcs_table[(i - 1) * cols + j])) {
            add_action(actions, '+', --j);
        } else {
            add_action(actions, '-', --i);
        }
    }
}


/*
 * It tries to turn expected into actual with 0, 1, 2... differences. The path paths[d] has the furthest position
 * in expected for each diagonal (the position in expected minus the position in actual) -d, -d + 2, ..., d.
 */
bool find_actions_by_myers(
    struct diff_lines * expected,
    struct diff_lines * actual,
    struct diff_actions * actions
) {
    int * paths[MAX_DIFFERENCES + 1];
    int exp_count = (int) expected->count, act_count = (int) actual->count;
    int differences, index, exp_pos, act_pos;
    bool is_found = false;

    for (differences = 0; differences <= MAX_DIFFERENCES; ++differences) {
        int * previous = differences > 0 ? paths[differences - 1] : NULL;
        int * path = (int *) memory_blob_pool_alloc(&memory_pool, (differences + 1) * sizeof(int));

        paths[differences] = path;

        for (index = 0; index <= differences && !is_found; ++index) {
            if (previous == NULL) {
                exp_pos = 0;
            } else {
                exp_pos = is_insertion(previous, differences, index) ? previous[index] : previous[index - 1] + 1;
            }
            act_pos = exp_pos - (2 * index - differences);

            while (
                exp_pos < exp_count && act_pos < act_count
                && lines_equal(&expected->lines[exp_pos], &actual->lines[act_pos])
            ) {
                ++exp_pos;
                ++act_pos;
            }
            path[index] = exp_pos;
            is_found = exp_pos >= exp_count && act_pos >= act_count;
        }
        if (is_found) {
            break;
        }
    }

    if (!is_found) {
        return false;
    }

    exp_pos = exp_count;
    act_pos = act_count;

    for (; differences > 0; --differences) {
        int * previous = paths[differences - 1];
        bool is_inserted;
        int start;

        index = (exp_pos - act_pos + differences) / 2;
        is_inserted = is_insertion(previous, differences, index);
        start = is_inserted ? previous[index] : previous[index - 1] + 1;

        while (exp_pos > start) {
            add_action(actions, ' ', --exp_pos);
            --act_pos;
        }
        if (is_inserted) {
            add_action(actions, '+', --act_pos);
        } else {
            add_action(actions, '-', --exp_pos);
        }
    }
    while (exp_pos > 0) {
        add_action(actions, ' ', --exp_pos);
    }

    return true;
}


bool is_insertion(const int * previous_path, int differences, int index)
{
    return index == 0 || (index != differences && previous_path[index - 1] < previous_path[index]);
}


void add_action(struct diff_actions * actions, char prefix, unsigned int index)
{
    actions->prefixes[actions->count] = prefix;
    actions->indices[actions->count] = index;
    ++actions->count;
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


void print_lines(struct diff_printer * printer, char prefix, struct diff_lines * lines)
{
    unsigned int i;
    for (i = 0; i < lines->count; ++i) {
        print_line(printer, prefix, &lines->lines[i]);
    }
}


void print_line(struct diff_printer * printer, char prefix, struct diff_line * line)
{
    if (prefix == ' ') {
        if (printer->identical_count == 0) {
            printer->identical_lines = line;
        }
        ++printer->identical_count;
        return;
    }
    print_identical_lines(printer, false);
    printer->has_changes = true;
    print_line_with_prefix(printer->output, prefix, line);
}


void print_identical_lines(struct diff_printer * printer, bool is_end)
{
    unsigned int count = printer->identical_count;
    unsigned int i, fold_start = count, fold_end = count;

    if (count > MAX_UNFOLDED_LINES) {
        fold_start = printer->has_changes ? CONTEXT_LINES : 0;
        fold_end = is_end ? count : count - CONTEXT_LINES;
    }

    for (i = 0; i < fold_start; ++i) {
        print_line_with_prefix(printer->output, ' ', &printer->identical_lines[i]);
    }
    if (fold_start < fold_end) {
        fprintf(printer->output, "@@ %u identical lines @@\n", fold_end - fold_start);
    }
    for (i = fold_end; i < count; ++i) {
        print_line_with_prefix(printer->output, ' ', &printer->identical_lines[i]);
    }

    printer->identical_count = 0;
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
