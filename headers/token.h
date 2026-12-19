#ifndef JCUNIT_TOKEN_H
#define JCUNIT_TOKEN_H 1

#include <stdio.h>
#include <stdbool.h>

#include "errors.h"

#define TOKEN_KIND_EOF          (-1)
#define TOKEN_KIND_DIRECTIVE    (1)
#define TOKEN_KIND_PUNCTUATOR   (2)
#define TOKEN_KIND_STRING       (3)
#define TOKEN_KIND_NEWLINE      (4)
#define TOKEN_KIND_CHARACTER    (5)
#define TOKEN_KIND_NAME         (6)

#define TOKENIZER_MODE_NONE                 (0)
#define TOKENIZER_MODE_DIRECTIVE_AND_TEXT   (1)

#define MAX_TOKEN_BUFFER_SIZE           (4)
#define MAX_CHAR_BUFFER_SIZE            (4)
#define MAX_NAME_LEN                    (256)
#define MAX_STRING_LEN                  (1024)
#define MAX_REQUIREMENT_CONTENT_SIZE    (1024 * 1024)

#define is_upper_char(ch) ((ch) >= 'A' && (ch) <= 'Z')
#define is_lower_char(ch) ((ch) >= 'a' && (ch) <= 'z')
#define is_char(ch) (is_lower_char(ch) || is_upper_char(ch))
#define is_start_name_char(ch) (is_char(ch))
#define is_name_char(ch) (is_char(ch) || (ch) == '_')
#define is_whitespace_char(ch) ((ch) == ' ' || (ch) == '\t' || (ch) == '\v' || (ch) == '\f')

#define is_token_string(token) ((token)->kind == TOKEN_KIND_STRING)
#define is_token_directive(token) ((token)->kind == TOKEN_KIND_DIRECTIVE)
#define is_token_eof(token) ((token)->kind == TOKEN_KIND_EOF)
#define is_token_newline(token) ((token)->kind == TOKEN_KIND_NEWLINE)
#define is_token_name(token) ((token)->kind == TOKEN_KIND_NAME)

struct token
{
    int kind;
    unsigned int line;
    union
    {
        int ch;
        struct string * string;
    } content;
};

struct tokenizer_context
{
    const char * filename;
    FILE * source;
    unsigned int line;
    unsigned int token_line;
    struct token * token_buffer[MAX_TOKEN_BUFFER_SIZE];
    unsigned int token_buffer_pos;
    char char_buffer[MAX_CHAR_BUFFER_SIZE];
    unsigned int char_buffer_pos;
    unsigned int mode;
};

void init_tokenizer_context(struct tokenizer_context * context, const char * filename);
void free_tokenizer_context(struct tokenizer_context * context);

int get_one_char(struct tokenizer_context * context);
void unget_one_char(struct tokenizer_context * context, int ch);
int peek_one_char(struct tokenizer_context * context);

struct token * get_one_token(struct tokenizer_context * context);
void unget_one_token(struct tokenizer_context * context, struct token * token);
struct token * peek_one_token(struct tokenizer_context * context);

struct source_position get_token_position(struct tokenizer_context * context, struct token * token);

bool is_token_directive_equals(struct token * token, const char * directive_name);
bool is_token_punctuator(struct token * token, int ch);

#endif /* JCUNIT_TOKEN_H */
