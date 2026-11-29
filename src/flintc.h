#ifndef FLINTC_H
#define FLINTC_H

#include <stdbool.h>
#include <stddef.h>

/* ------------------------------------------------------------------------- */
/* Diagnostics and utilities                                                 */
/* ------------------------------------------------------------------------- */

typedef struct {
    int line;
    int column;
} Loc;

extern const char *g_file;
extern int g_had_error;

void fail_at(Loc loc, const char *fmt, ...);

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *ptr, size_t size);
char *xstrndup(const char *s, size_t length);

/* ------------------------------------------------------------------------- */
/* Tokens                                                                    */
/* ------------------------------------------------------------------------- */

typedef enum {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_INT,

    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_COMMA,
    TOK_SEMI,
    TOK_COLON,
    TOK_DOT,
    TOK_ARROW,
    TOK_FAT_ARROW,
    TOK_COLON_COLON,

    TOK_PLUS,
    TOK_MINUS,
    TOK_STAR,
    TOK_SLASH,
    TOK_PERCENT,
    TOK_EQ,
    TOK_EQEQ,
    TOK_NE,
    TOK_LT,
    TOK_LE,
    TOK_GT,
    TOK_GE,
    TOK_ANDAND,
    TOK_OROR,
    TOK_BANG,
    TOK_AMP,
    TOK_PIPE,
    TOK_CARET,

    TOK_KW_FN,
    TOK_KW_LET,
    TOK_KW_MUT,
    TOK_KW_STRUCT,
    TOK_KW_ENUM,
    TOK_KW_MATCH,
    TOK_KW_IF,
    TOK_KW_ELSE,
    TOK_KW_WHILE,
    TOK_KW_RETURN,
    TOK_KW_TRUE,
    TOK_KW_FALSE,
    TOK_KW_UNSAFE,
    TOK_KW_EXTERN,
    TOK_KW_AS,
    TOK_KW_IMPL,
    TOK_KW_TRAIT,
    TOK_KW_FOR,
    TOK_KW_MOD,
    TOK_KW_USE,
    TOK_KW_PUB
} TokenKind;

typedef struct {
    TokenKind kind;
    const char *text;
    int length;
    long long integer;
    Loc loc;
} Token;

Token *lex_source(const char *source, int *out_count);
const char *token_kind_name(TokenKind kind);

/* ------------------------------------------------------------------------- */
/* Types                                                                     */
/* ------------------------------------------------------------------------- */

typedef enum {
    TY_ERROR = 0,
    TY_PRIMITIVE,
    TY_NAMED,
    TY_PARAM,
    TY_REFERENCE,
    TY_POINTER,
    TY_ARRAY,
    TY_VOID
} TypeKind;

typedef struct Type Type;
struct Type {
    TypeKind kind;
    const char *name;
    Type *element;
    Type **args;
    int arg_count;
    long long length;
    int is_mut;
};

Type *ty_new(TypeKind kind);
Type *ty_primitive(const char *name);
Type *ty_named(const char *name);
Type *ty_named_args(const char *name, Type **args, int arg_count);
Type *ty_param(const char *name);
Type *ty_reference(Type *element, int is_mut);
Type *ty_pointer(Type *element, int is_mut);
Type *ty_array(Type *element, long long length);
Type *ty_void(void);
Type *ty_error(void);
bool is_primitive_name(const char *name);
bool is_integer_type(Type *type);
bool is_bool_type(Type *type);
bool type_equal(Type *a, Type *b);
const char *type_label(Type *type);

/* ------------------------------------------------------------------------- */
/* AST                                                                       */
/* ------------------------------------------------------------------------- */

typedef enum {
    EXPR_INT = 0,
    EXPR_BOOL,
    EXPR_VAR,
    EXPR_BINARY,
    EXPR_UNARY,
    EXPR_CALL,
    EXPR_METHOD_CALL,
    EXPR_FIELD,
    EXPR_INDEX,
    EXPR_STRUCT_LIT,
    EXPR_ENUM_LIT,
    EXPR_MATCH
} ExprKind;

typedef struct Expr Expr;

typedef enum {
    PAT_WILDCARD = 0,
    PAT_INT,
    PAT_BOOL,
    PAT_ENUM
} PatternKind;

typedef struct {
    PatternKind kind;
    Loc loc;
    union {
        long long integer;
        bool boolean;
        struct {
            const char *enum_name;
            const char *variant;
            char **bindings;
            int binding_count;
        } enum_pattern;
    } as;
} Pattern;

typedef struct {
    Pattern *pattern;
    Expr *body;
    Loc loc;
} MatchArm;

typedef struct {
    Expr *scrutinee;
    MatchArm *arms;
    int count;
} MatchExpr;


typedef struct {
    const char *name;
    Expr *value;
    Loc loc;
} FieldInit;

typedef struct {
    TokenKind op;
    Expr *left;
    Expr *right;
} BinaryExpr;

typedef struct {
    TokenKind op;
    Expr *operand;
    int is_mut;
} UnaryExpr;

typedef struct {
    const char *name;
    Expr **args;
    int count;
    Type **type_args;
    int type_arg_count;
} CallExpr;

typedef struct {
    Expr *base;
    const char *method;
    Expr **args;
    int count;
} MethodCallExpr;

typedef struct {
    Expr *base;
    const char *field;
} FieldExpr;

typedef struct {
    Expr *base;
    Expr *index;
} IndexExpr;

typedef struct {
    const char *type_name;
    FieldInit *fields;
    int count;
    Type **type_args;
    int type_arg_count;
} StructLitExpr;

typedef struct {
    const char *enum_name;
    const char *variant;
    Expr **args;
    int count;
    Type **type_args;
    int type_arg_count;
} EnumLitExpr;

struct Expr {
    ExprKind kind;
    Loc loc;
    Type *type;
    union {
        long long integer;
        bool boolean;
        const char *var_name;
        BinaryExpr binary;
        UnaryExpr unary;
        CallExpr call;
        MethodCallExpr method_call;
        FieldExpr field;
        IndexExpr index;
        StructLitExpr struct_lit;
        EnumLitExpr enum_lit;
        MatchExpr match_expr;
    } as;
};

typedef enum {
    STMT_LET = 0,
    STMT_ASSIGN,
    STMT_RETURN,
    STMT_EXPR,
    STMT_IF,
    STMT_WHILE,
    STMT_BLOCK
} StmtKind;

typedef struct Stmt Stmt;

typedef struct {
    const char *name;
    Type *type;
    int is_mut;
    Expr *init;
    Loc loc;
} LetStmt;

typedef struct {
    const char *name;
    Expr *value;
    Loc loc;
} AssignStmt;

typedef struct {
    Expr *value;
    Loc loc;
} ReturnStmt;

typedef struct {
    Expr *condition;
    Stmt *then_block;
    Stmt *else_stmt;
    Loc loc;
} IfStmt;

typedef struct {
    Expr *condition;
    Stmt *body;
    Loc loc;
} WhileStmt;

typedef struct {
    Stmt **items;
    int count;
} BlockStmt;

struct Stmt {
    StmtKind kind;
    Loc loc;
    union {
        LetStmt let;
        AssignStmt assign;
        ReturnStmt ret;
        Expr *expr;
        IfStmt if_stmt;
        WhileStmt while_stmt;
        BlockStmt block;
    } as;
};

typedef struct {
    const char *name;
    Type *type;
    int is_self;
    Loc loc;
} Param;

typedef struct {
    const char *name;
    Type *type;
    Loc loc;
} Field;

typedef struct {
    const char *name;
    const char *trait_name;
    Loc loc;
} TypeParam;

typedef struct {
    const char *name;
    Field *fields;
    int field_count;
    TypeParam *type_params;
    int type_param_count;
    Loc loc;
} StructDecl;

typedef struct {
    const char *name;
    Param *payload;
    int payload_count;
    Loc loc;
} EnumVariant;

typedef struct {
    const char *name;
    EnumVariant *variants;
    int variant_count;
    TypeParam *type_params;
    int type_param_count;
    Loc loc;
} EnumDecl;

typedef struct {
    const char *name;
    TypeParam *type_params;
    int type_param_count;
    Param *params;
    int param_count;
    Type *return_type;
    Stmt *body;
    Loc loc;
} FnDecl;

typedef struct {
    const char *name;
    FnDecl *methods;
    int method_count;
    Loc loc;
} TraitDecl;

typedef struct {
    const char *trait_name;
    Type *target;
    FnDecl *methods;
    int method_count;
    Loc loc;
} ImplDecl;

typedef struct {
    StructDecl *structs;
    int struct_count;
    EnumDecl *enums;
    int enum_count;
    FnDecl *functions;
    int function_count;
    TraitDecl *traits;
    int trait_count;
    ImplDecl *impls;
    int impl_count;
} Program;

/* ------------------------------------------------------------------------- */
/* Front end entry points                                                    */
/* ------------------------------------------------------------------------- */

Program *parse_program(const char *source, const char *filename);
void check_program(Program *program);
void emit_c_file(Program *program, const char *path);

#endif
