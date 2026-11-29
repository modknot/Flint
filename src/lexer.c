#include "flintc.h"

#include <ctype.h>
#include <string.h>

typedef struct {
    Token *items;
    int count;
    int capacity;
    const char *source;
    size_t pos;
    int line;
    int column;
} Lexer;

const char *token_kind_name(TokenKind kind) {
    switch (kind) {
        case TOK_EOF: return "end of file";
        case TOK_IDENT: return "identifier";
        case TOK_INT: return "integer";
        case TOK_LPAREN: return "'('";
        case TOK_RPAREN: return "')'";
        case TOK_LBRACE: return "'{'";
        case TOK_RBRACE: return "'}'";
        case TOK_LBRACKET: return "'['";
        case TOK_RBRACKET: return "']'";
        case TOK_COMMA: return "','";
        case TOK_SEMI: return "';'";
        case TOK_COLON: return "':'";
        case TOK_DOT: return "'.'";
        case TOK_ARROW: return "'->'";
        case TOK_FAT_ARROW: return "'=>'";
        case TOK_COLON_COLON: return "'::'";
        case TOK_PLUS: return "'+'";
        case TOK_MINUS: return "'-'";
        case TOK_STAR: return "'*'";
        case TOK_SLASH: return "'/'";
        case TOK_PERCENT: return "'%'";
        case TOK_EQ: return "'='";
        case TOK_EQEQ: return "'=='";
        case TOK_NE: return "'!='";
        case TOK_LT: return "'<'";
        case TOK_LE: return "'<='";
        case TOK_GT: return "'>'";
        case TOK_GE: return "'>='";
        case TOK_ANDAND: return "'&&'";
        case TOK_OROR: return "'||'";
        case TOK_BANG: return "'!'";
        case TOK_AMP: return "'&'";
        case TOK_PIPE: return "'|'";
        case TOK_CARET: return "'^'";
        case TOK_KW_FN: return "'fn'";
        case TOK_KW_LET: return "'let'";
        case TOK_KW_MUT: return "'mut'";
        case TOK_KW_STRUCT: return "'struct'";
        case TOK_KW_ENUM: return "'enum'";
        case TOK_KW_MATCH: return "'match'";
        case TOK_KW_IF: return "'if'";
        case TOK_KW_ELSE: return "'else'";
        case TOK_KW_WHILE: return "'while'";
        case TOK_KW_RETURN: return "'return'";
        case TOK_KW_TRUE: return "'true'";
        case TOK_KW_FALSE: return "'false'";
        case TOK_KW_UNSAFE: return "'unsafe'";
        case TOK_KW_EXTERN: return "'extern'";
        case TOK_KW_AS: return "'as'";
        case TOK_KW_IMPL: return "'impl'";
        case TOK_KW_TRAIT: return "'trait'";
        case TOK_KW_FOR: return "'for'";
        case TOK_KW_MOD: return "'mod'";
        case TOK_KW_USE: return "'use'";
        case TOK_KW_PUB: return "'pub'";
    }
    return "token";
}

static TokenKind keyword_kind(const char *s, int length) {
    struct Keyword {
        const char *name;
        TokenKind kind;
    };
    static const struct Keyword keywords[] = {
        {"fn", TOK_KW_FN},
        {"let", TOK_KW_LET},
        {"mut", TOK_KW_MUT},
        {"struct", TOK_KW_STRUCT},
        {"enum", TOK_KW_ENUM},
        {"match", TOK_KW_MATCH},
        {"if", TOK_KW_IF},
        {"else", TOK_KW_ELSE},
        {"while", TOK_KW_WHILE},
        {"return", TOK_KW_RETURN},
        {"true", TOK_KW_TRUE},
        {"false", TOK_KW_FALSE},
        {"unsafe", TOK_KW_UNSAFE},
        {"extern", TOK_KW_EXTERN},
        {"as", TOK_KW_AS},
        {"impl", TOK_KW_IMPL},
        {"trait", TOK_KW_TRAIT},
        {"for", TOK_KW_FOR},
        {"mod", TOK_KW_MOD},
        {"use", TOK_KW_USE},
        {"pub", TOK_KW_PUB},
    };
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {
        if ((int)strlen(keywords[i].name) == length &&
            memcmp(keywords[i].name, s, (size_t)length) == 0) {
            return keywords[i].kind;
        }
    }
    return TOK_IDENT;
}

static int is_ident_start(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_ident_continue(int c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

static void lexer_advance(Lexer *lexer) {
    if (lexer->source[lexer->pos] == '\0') return;
    if (lexer->source[lexer->pos] == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    lexer->pos++;
}

static void lexer_push(Lexer *lexer, Token token) {
    if (lexer->count == lexer->capacity) {
        lexer->capacity = lexer->capacity ? lexer->capacity * 2 : 64;
        lexer->items = xrealloc(lexer->items, sizeof(Token) * (size_t)lexer->capacity);
    }
    lexer->items[lexer->count++] = token;
}

static void lexer_skip_space(Lexer *lexer) {
    while (true) {
        char c = lexer->source[lexer->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            lexer_advance(lexer);
            continue;
        }
        if (c == '/' && lexer->source[lexer->pos + 1] == '/') {
            lexer->pos += 2;
            while (lexer->source[lexer->pos] && lexer->source[lexer->pos] != '\n') {
                lexer->pos++;
            }
            continue;
        }
        if (c == '/' && lexer->source[lexer->pos + 1] == '*') {
            Loc start = {lexer->line, lexer->column};
            lexer->pos += 2;
            while (lexer->source[lexer->pos] &&
                   !(lexer->source[lexer->pos] == '*' && lexer->source[lexer->pos + 1] == '/')) {
                lexer_advance(lexer);
            }
            if (!lexer->source[lexer->pos]) {
                fail_at(start, "unterminated block comment");
            }
            lexer->pos += 2;
            continue;
        }
        break;
    }
}

static void lex_number(Lexer *lexer, Token *token) {
    long long value = 0;
    if (lexer->source[lexer->pos] == '0' &&
        (lexer->source[lexer->pos + 1] == 'x' || lexer->source[lexer->pos + 1] == 'X')) {
        lexer->pos += 2;
        while (isxdigit((unsigned char)lexer->source[lexer->pos])) {
            int digit = isdigit((unsigned char)lexer->source[lexer->pos])
                            ? lexer->source[lexer->pos] - '0'
                            : (tolower((unsigned char)lexer->source[lexer->pos]) - 'a' + 10);
            value = value * 16 + digit;
            lexer_advance(lexer);
        }
    } else {
        while (isdigit((unsigned char)lexer->source[lexer->pos])) {
            value = value * 10 + (lexer->source[lexer->pos] - '0');
            lexer_advance(lexer);
        }
    }
    token->kind = TOK_INT;
    token->integer = value;
}

static void lexer_next(Lexer *lexer) {
    lexer_skip_space(lexer);
    Token token;
    memset(&token, 0, sizeof(token));
    token.loc.line = lexer->line;
    token.loc.column = lexer->column;
    token.text = lexer->source + lexer->pos;

    char c = lexer->source[lexer->pos];
    if (c == '\0') {
        token.kind = TOK_EOF;
        token.length = 0;
        lexer_push(lexer, token);
        return;
    }

    if (is_ident_start((unsigned char)c)) {
        int start = (int)lexer->pos;
        while (is_ident_continue((unsigned char)lexer->source[lexer->pos])) {
            lexer_advance(lexer);
        }
        token.length = (int)lexer->pos - start;
        token.kind = keyword_kind(token.text, token.length);
        lexer_push(lexer, token);
        return;
    }

    if (isdigit((unsigned char)c)) {
        lex_number(lexer, &token);
        token.length = (int)(lexer->source + lexer->pos - token.text);
        lexer_push(lexer, token);
        return;
    }

    lexer_advance(lexer);
    token.length = 1;
    switch (c) {
        case '(': token.kind = TOK_LPAREN; break;
        case ')': token.kind = TOK_RPAREN; break;
        case '{': token.kind = TOK_LBRACE; break;
        case '}': token.kind = TOK_RBRACE; break;
        case '[': token.kind = TOK_LBRACKET; break;
        case ']': token.kind = TOK_RBRACKET; break;
        case ',': token.kind = TOK_COMMA; break;
        case ';': token.kind = TOK_SEMI; break;
        case ':':
            if (lexer->source[lexer->pos] == ':') {
                lexer_advance(lexer);
                token.kind = TOK_COLON_COLON;
                token.length = 2;
            } else {
                token.kind = TOK_COLON;
            }
            break;
        case '.':
            token.kind = TOK_DOT;
            break;
        case '+':
            token.kind = TOK_PLUS;
            break;
        case '-':
            if (lexer->source[lexer->pos] == '>') {
                lexer_advance(lexer);
                token.kind = TOK_ARROW;
                token.length = 2;
            } else {
                token.kind = TOK_MINUS;
            }
            break;
        case '*':
            token.kind = TOK_STAR;
            break;
        case '/':
            token.kind = TOK_SLASH;
            break;
        case '%':
            token.kind = TOK_PERCENT;
            break;
        case '=':
            if (lexer->source[lexer->pos] == '=') {
                lexer_advance(lexer);
                token.kind = TOK_EQEQ;
                token.length = 2;
            } else if (lexer->source[lexer->pos] == '>') {
                lexer_advance(lexer);
                token.kind = TOK_FAT_ARROW;
                token.length = 2;
            } else {
                token.kind = TOK_EQ;
            }
            break;
        case '!':
            if (lexer->source[lexer->pos] == '=') {
                lexer_advance(lexer);
                token.kind = TOK_NE;
                token.length = 2;
            } else {
                token.kind = TOK_BANG;
            }
            break;
        case '<':
            if (lexer->source[lexer->pos] == '=') {
                lexer_advance(lexer);
                token.kind = TOK_LE;
                token.length = 2;
            } else {
                token.kind = TOK_LT;
            }
            break;
        case '>':
            if (lexer->source[lexer->pos] == '=') {
                lexer_advance(lexer);
                token.kind = TOK_GE;
                token.length = 2;
            } else {
                token.kind = TOK_GT;
            }
            break;
        case '&':
            if (lexer->source[lexer->pos] == '&') {
                lexer_advance(lexer);
                token.kind = TOK_ANDAND;
                token.length = 2;
            } else {
                token.kind = TOK_AMP;
            }
            break;
        case '|':
            if (lexer->source[lexer->pos] == '|') {
                lexer_advance(lexer);
                token.kind = TOK_OROR;
                token.length = 2;
            } else {
                token.kind = TOK_PIPE;
            }
            break;
        case '^':
            token.kind = TOK_CARET;
            break;
        default:
            fail_at(token.loc, "unexpected character '%c'", c);
    }
    lexer_push(lexer, token);
}

Token *lex_source(const char *source, int *out_count) {
    Lexer lexer;
    memset(&lexer, 0, sizeof(lexer));
    lexer.source = source;
    lexer.line = 1;
    lexer.column = 1;
    while (true) {
        lexer_next(&lexer);
        if (lexer.items[lexer.count - 1].kind == TOK_EOF) break;
    }
    *out_count = lexer.count;
    return lexer.items;
}
