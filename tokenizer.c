#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>

#include "headers/token.h"
#include "headers/string.h"
#include "headers/errors.h"
#include "headers/allocator.h"


static struct token * make_token(struct tokenizer_context * context, int kind);
static struct token * make_char_token(struct tokenizer_context * context, int kind, int ch);
static struct source_position get_current_position(struct tokenizer_context * context);


struct token * make_token(struct tokenizer_context * context, int kind)
{
    struct token * token = memory_blob_pool_alloc_zeroed(&memory_pool, sizeof(struct token));
    token->kind = kind;
    token->line = context->token_line;
    return token;
}

struct token * make_char_token(struct tokenizer_context * context, int kind, int ch)
{
    struct token * token = make_token(context, kind);
    token->content.ch = ch;
    return token;
}

struct source_position get_current_position(struct tokenizer_context * context)
{
    struct source_position position;
    position.filename = context->filename;
    position.line = context->token_line;
    return position;
}

struct source_position get_token_position(struct tokenizer_context * context, struct token * token)
{
    struct source_position position;
    position.filename = context->filename;
    position.line = token->line;
    return position;
}

struct token * get_one_string(struct tokenizer_context * context, int ch)
{
    static char buffer[MAX_STRING_LEN] = {0};
    char * w = buffer;
    ch = get_one_char(context);
    unsigned int len = 0;
    while (len < MAX_STRING_LEN && ch != '"') {
        if (ch == EOF) {
            jcunit_source_error(get_current_position(context), "Unterminated string!");
        }
        if (ch == '\n') {
            jcunit_source_error(get_current_position(context), "Newline inside the string!");
        }
        if (ch == '\\') {
            int next = get_one_char(context);
            if (next == '"') {
                ch = next;
            } else {
                unget_one_char(context, next);
            }
        }
        *w++ = (char)ch;
        ++len;
        ch = get_one_char(context);
    }
    if (len >= MAX_STRING_LEN) {
        jcunit_source_error(get_current_position(context), "Too long string!");
    }
    struct token * token = make_token(context, TOKEN_KIND_STRING);
    token->content.string = make_string(buffer, len);
    return token;
}


void init_tokenizer_context(struct tokenizer_context * context, const char * filename)
{
    assert(context != NULL);

    memset(context, 0, sizeof(struct tokenizer_context));
    context->filename = filename;
    context->line = 1;

    context->source = fopen(filename, "r");

    if (context->source == NULL) {
        jcunit_fatal_error("Can't read file \"%s\": %s", filename, strerror(errno));
    }
}

void free_tokenizer_context(struct tokenizer_context * context)
{
    assert(context != NULL);

    context->filename = NULL;
    fclose(context->source);
}

int get_one_char(struct tokenizer_context * context)
{
    int ch = context->char_buffer_pos > 0
        ? context->char_buffer[--context->char_buffer_pos]
        : fgetc(context->source);
    if (ch == '\n') {
        ++context->line;
    }
    return ch;
}

void unget_one_char(struct tokenizer_context * context, int ch)
{
    assert(context->char_buffer_pos < MAX_CHAR_BUFFER_SIZE);
    if (context->char_buffer_pos >= MAX_CHAR_BUFFER_SIZE) {
        jcunit_fatal_error("The char buffer is overflow!");
    }
    if (ch == '\n') {
        --context->line;
    }
    if (ch != EOF)
        context->char_buffer[context->char_buffer_pos++] = (char)ch;
}

int peek_one_char(struct tokenizer_context * context)
{
    int ch = get_one_char(context);
    unget_one_char(context, ch);
    return ch;
}

struct token * get_one_name(struct tokenizer_context * context, int ch, int token_kind)
{
    static char buffer[MAX_NAME_LEN] = {0};

    char * w = buffer;

    unsigned int len = 0;

    for (;;) {
        *w++ = (char)ch;
        ++len;
        if (len >= MAX_NAME_LEN) {
            jcunit_source_error(get_current_position(context), "Too long name '%.*s' exceed %d characters!", len, buffer, MAX_NAME_LEN);
        }
        ch = get_one_char(context);
        if (!is_name_char(ch)) {
            break;
        }
    }
    unget_one_char(context, ch);

    struct token * token = make_token(context, token_kind);
    token->content.string = make_string(buffer, len);
    return token;
}

struct token * get_one_token(struct tokenizer_context * context)
{
    if (context->token_buffer_pos > 0)
        return context->token_buffer[--context->token_buffer_pos];

    context->token_line = context->line;

    int ch = get_one_char(context);

    if (ch == EOF) {
        return make_char_token(context, TOKEN_KIND_EOF, ch);
    }

    if (ch == '@') {
        int next = get_one_char(context);
        if (is_start_name_char(next)) {
            return get_one_name(context, next, TOKEN_KIND_DIRECTIVE);
        }
        if (next == '@') {
            goto character;
        }
        unget_one_char(context, next);
        goto character;
    }

    if (context->mode == TOKENIZER_MODE_DIRECTIVE_AND_TEXT) {
        goto character;
    }

    if (ch == '\n') {
        return make_char_token(context, TOKEN_KIND_NEWLINE, ch);
    }

    if (ch == ',') {
        return make_char_token(context, TOKEN_KIND_PUNCTUATOR, ch);
    }

    if (ch == '(') {
        return make_char_token(context, TOKEN_KIND_PUNCTUATOR, ch);
    }

    if (ch == ')') {
        return make_char_token(context, TOKEN_KIND_PUNCTUATOR, ch);
    }

    if (ch == '=') {
        return make_char_token(context, TOKEN_KIND_PUNCTUATOR, ch);
    }

    if (ch == '"') {
        return get_one_string(context, ch);
    }

    if (is_start_name_char(ch)) {
        return get_one_name(context, ch, TOKEN_KIND_NAME);
    }

character:
    return make_char_token(context, TOKEN_KIND_CHARACTER, ch);
}

void unget_one_token(struct tokenizer_context * context, struct token * token)
{
    assert(token != NULL);
    if (context->token_buffer_pos >= MAX_TOKEN_BUFFER_SIZE) {
        jcunit_fatal_error("The token buffer is overflow!");
    }
    if (!is_token_eof(token))
        context->token_buffer[context->token_buffer_pos++] = token;
}

struct token * peek_one_token(struct tokenizer_context * context)
{
    struct token * token = get_one_token(context);
    unget_one_token(context, token);
    return token;
}

bool is_token_directive_equals(struct token * token, const char * name)
{
    return token->kind == TOKEN_KIND_DIRECTIVE && string_equals_with_cstring(token->content.string, name);
}

bool is_token_punctuator(struct token * token, int ch)
{
    if (token->kind != TOKEN_KIND_PUNCTUATOR)
        return false;
    return token->content.ch == ch;
}
