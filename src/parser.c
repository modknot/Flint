#include "flintc.h"

#include <string.h>

typedef struct {
    Token *tokens;
    int count;
    int pos;
    const char *filename;
} Parser;

static Token *parser_peek(Parser *parser) {
    return &parser->tokens[parser->pos];
}

static Token *parser_peek_n(Parser *parser, int offset) {
    int index = parser->pos + offset;
    if (index >= parser->count) index = parser->count - 1;
    return &parser->tokens[index];
}

static Token *parser_advance(Parser *parser) {
    Token *token = &parser->tokens[parser->pos];
    if (parser->pos + 1 < parser->count) parser->pos++;
    return token;
}

static bool parser_check(Parser *parser, TokenKind kind) {
    return parser_peek(parser)->kind == kind;
}

static bool parser_match(Parser *parser, TokenKind kind) {
    if (!parser_check(parser, kind)) return false;
    parser_advance(parser);
    return true;
}

static Token *parser_expect(Parser *parser, TokenKind kind, const char *what) {
    if (!parser_check(parser, kind)) {
        fail_at(parser_peek(parser)->loc, "expected %s, got %s", what,
                token_kind_name(parser_peek(parser)->kind));
    }
    return parser_advance(parser);
}

static Token *parser_expect_ident(Parser *parser, const char *what) {
    if (!parser_check(parser, TOK_IDENT)) {
        fail_at(parser_peek(parser)->loc, "expected %s, got %s", what,
                token_kind_name(parser_peek(parser)->kind));
    }
    return parser_advance(parser);
}

static const char *token_name(Token *token) {
    return xstrndup(token->text, (size_t)token->length);
}

static Expr *new_expr(ExprKind kind, Loc loc) {
    Expr *expr = xcalloc(1, sizeof(Expr));
    expr->kind = kind;
    expr->loc = loc;
    return expr;
}

static Stmt *new_stmt(StmtKind kind, Loc loc) {
    Stmt *stmt = xcalloc(1, sizeof(Stmt));
    stmt->kind = kind;
    stmt->loc = loc;
    return stmt;
}

static void push_expr_arg(Expr ***args, int *count, Expr *expr) {
    *args = xrealloc(*args, sizeof(Expr *) * (size_t)(*count + 1));
    (*args)[(*count)++] = expr;
}

static void push_field_init(FieldInit **fields, int *count, FieldInit field) {
    *fields = xrealloc(*fields, sizeof(FieldInit) * (size_t)(*count + 1));
    (*fields)[(*count)++] = field;
}

static void push_stmt(BlockStmt *block, Stmt *stmt) {
    block->items = xrealloc(block->items, sizeof(Stmt *) * (size_t)(block->count + 1));
    block->items[block->count++] = stmt;
}

static void push_field(Field **fields, int *count, Field field) {
    *fields = xrealloc(*fields, sizeof(Field) * (size_t)(*count + 1));
    (*fields)[(*count)++] = field;
}

static void push_param(Param **params, int *count, Param param) {
    *params = xrealloc(*params, sizeof(Param) * (size_t)(*count + 1));
    (*params)[(*count)++] = param;
}

static void push_type_param(TypeParam **params, int *count, TypeParam param) {
    *params = xrealloc(*params, sizeof(TypeParam) * (size_t)(*count + 1));
    (*params)[(*count)++] = param;
}

static void push_type_arg(Type ***args, int *count, Type *type) {
    *args = xrealloc(*args, sizeof(Type *) * (size_t)(*count + 1));
    (*args)[(*count)++] = type;
}

static void push_variant(EnumVariant **variants, int *count, EnumVariant variant) {
    *variants = xrealloc(*variants, sizeof(EnumVariant) * (size_t)(*count + 1));
    (*variants)[(*count)++] = variant;
}

static void push_match_arm(MatchExpr *match, MatchArm arm) {
    match->arms = xrealloc(match->arms, sizeof(MatchArm) * (size_t)(match->count + 1));
    match->arms[match->count++] = arm;
}

static void push_binding(char ***bindings, int *count, const char *name) {
    *bindings = xrealloc(*bindings, sizeof(char *) * (size_t)(*count + 1));
    (*bindings)[(*count)++] = (char *)name;
}

static void push_struct(Program *program, StructDecl decl) {
    program->structs = xrealloc(program->structs, sizeof(StructDecl) * (size_t)(program->struct_count + 1));
    program->structs[program->struct_count++] = decl;
}

static void push_enum(Program *program, EnumDecl decl) {
    program->enums = xrealloc(program->enums, sizeof(EnumDecl) * (size_t)(program->enum_count + 1));
    program->enums[program->enum_count++] = decl;
}

static void push_function(Program *program, FnDecl decl) {
    program->functions = xrealloc(program->functions, sizeof(FnDecl) * (size_t)(program->function_count + 1));
    program->functions[program->function_count++] = decl;
}

static void push_trait(Program *program, TraitDecl decl) {
    program->traits = xrealloc(program->traits, sizeof(TraitDecl) * (size_t)(program->trait_count + 1));
    program->traits[program->trait_count++] = decl;
}

static void push_impl(Program *program, ImplDecl decl) {
    program->impls = xrealloc(program->impls, sizeof(ImplDecl) * (size_t)(program->impl_count + 1));
    program->impls[program->impl_count++] = decl;
}

static void push_method(FnDecl **methods, int *count, FnDecl method) {
    *methods = xrealloc(*methods, sizeof(FnDecl) * (size_t)(*count + 1));
    (*methods)[(*count)++] = method;
}

static Type *parse_type(Parser *parser);

static Expr *parse_expr(Parser *parser, int min_precedence, bool allow_struct_lit);

static void parse_type_param_list(Parser *parser, TypeParam **params, int *count) {
    if (!parser_match(parser, TOK_LT)) return;
    if (parser_check(parser, TOK_GT)) {
        fail_at(parser_peek(parser)->loc, "expected a type parameter");
    }
    while (true) {
        Token *name = parser_expect_ident(parser, "type parameter name");
        TypeParam param;
        memset(&param, 0, sizeof(param));
        param.name = token_name(name);
        param.loc = name->loc;
        if (parser_match(parser, TOK_COLON)) {
            Token *bound = parser_expect_ident(parser, "trait name");
            param.trait_name = token_name(bound);
        }
        push_type_param(params, count, param);
        if (!parser_match(parser, TOK_COMMA)) break;
        if (parser_check(parser, TOK_GT)) break;
    }
    parser_expect(parser, TOK_GT, "'>'");
}

static void parse_type_arg_list(Parser *parser, Type ***args, int *count) {
    parser_expect(parser, TOK_LT, "'<'");
    if (parser_check(parser, TOK_GT)) {
        fail_at(parser_peek(parser)->loc, "expected a type argument");
    }
    while (true) {
        push_type_arg(args, count, parse_type(parser));
        if (!parser_match(parser, TOK_COMMA)) break;
        if (parser_check(parser, TOK_GT)) break;
    }
    parser_expect(parser, TOK_GT, "'>'");
}

static Type *parse_type(Parser *parser) {
    if (parser_match(parser, TOK_AMP)) {
        int is_mut = parser_match(parser, TOK_KW_MUT);
        return ty_reference(parse_type(parser), is_mut);
    }
    if (parser_match(parser, TOK_STAR)) {
        int is_mut = parser_match(parser, TOK_KW_MUT);
        return ty_pointer(parse_type(parser), is_mut);
    }
    if (parser_match(parser, TOK_LBRACKET)) {
        Type *element = parse_type(parser);
        parser_expect(parser, TOK_SEMI, "';'");
        Token *length = parser_expect(parser, TOK_INT, "array length");
        parser_expect(parser, TOK_RBRACKET, "']'");
        return ty_array(element, length->integer);
    }
    if (parser_check(parser, TOK_IDENT)) {
        Token *token = parser_advance(parser);
        const char *name = token_name(token);
        if (strcmp(name, "void") == 0) return ty_void();
        if (is_primitive_name(name)) return ty_primitive(name);
        if (parser_check(parser, TOK_LT)) {
            Type **args = NULL;
            int arg_count = 0;
            parse_type_arg_list(parser, &args, &arg_count);
            return ty_named_args(name, args, arg_count);
        }
        return ty_named(name);
    }
    fail_at(parser_peek(parser)->loc, "expected a type, got %s",
            token_kind_name(parser_peek(parser)->kind));
    return ty_error();
}

static Stmt *parse_block(Parser *parser);

static void parse_call_args(Parser *parser, Expr ***args, int *count) {
    parser_expect(parser, TOK_LPAREN, "'('");
    *count = 0;
    if (!parser_check(parser, TOK_RPAREN)) {
        while (true) {
            push_expr_arg(args, count, parse_expr(parser, 1, true));
            if (!parser_match(parser, TOK_COMMA)) break;
            if (parser_check(parser, TOK_RPAREN)) break;
        }
    }
    parser_expect(parser, TOK_RPAREN, "')'");
}

static bool token_is_underscore(Token *token) {
    return token->length == 1 && token->text[0] == '_';
}

static bool token_is_self(Token *token) {
    return token->length == 4 && memcmp(token->text, "self", 4) == 0;
}

static bool parser_at_self_param(Parser *parser, int *is_ref, int *is_mut) {
    int offset = 0;
    *is_ref = 0;
    *is_mut = 0;
    if (parser_peek(parser)->kind == TOK_AMP) {
        *is_ref = 1;
        offset = 1;
        if (parser_peek_n(parser, 1)->kind == TOK_KW_MUT) {
            *is_mut = 1;
            offset = 2;
        }
    }
    Token *token = parser_peek_n(parser, offset);
    return token->kind == TOK_IDENT && token_is_self(token);
}

static Pattern *new_pattern(PatternKind kind, Loc loc) {
    Pattern *pattern = xcalloc(1, sizeof(Pattern));
    pattern->kind = kind;
    pattern->loc = loc;
    return pattern;
}

static void parse_pattern_bindings(Parser *parser, Pattern *pattern) {
    if (!parser_match(parser, TOK_LPAREN)) return;
    if (!parser_check(parser, TOK_RPAREN)) {
        while (true) {
            Token *binding = parser_peek(parser);
            if (binding->kind != TOK_IDENT) {
                fail_at(binding->loc, "expected a payload binding or '_'");
            }
            parser_advance(parser);
            push_binding(&pattern->as.enum_pattern.bindings,
                         &pattern->as.enum_pattern.binding_count,
                         token_name(binding));
            if (!parser_match(parser, TOK_COMMA)) break;
            if (parser_check(parser, TOK_RPAREN)) break;
        }
    }
    parser_expect(parser, TOK_RPAREN, "')'");
}

static Pattern *parse_pattern(Parser *parser) {
    Token *token = parser_peek(parser);
    if (token->kind == TOK_INT) {
        parser_advance(parser);
        Pattern *pattern = new_pattern(PAT_INT, token->loc);
        pattern->as.integer = token->integer;
        return pattern;
    }
    if (token->kind == TOK_KW_TRUE || token->kind == TOK_KW_FALSE) {
        parser_advance(parser);
        Pattern *pattern = new_pattern(PAT_BOOL, token->loc);
        pattern->as.boolean = token->kind == TOK_KW_TRUE;
        return pattern;
    }
    if (token->kind == TOK_IDENT && token_is_underscore(token)) {
        parser_advance(parser);
        return new_pattern(PAT_WILDCARD, token->loc);
    }
    if (token->kind == TOK_IDENT) {
        parser_advance(parser);
        if (!parser_check(parser, TOK_COLON_COLON)) {
            fail_at(token->loc, "binding patterns outside enum variants are not implemented");
        }
        parser_expect(parser, TOK_COLON_COLON, "'::'");
        Token *variant = parser_expect_ident(parser, "enum variant");
        Pattern *pattern = new_pattern(PAT_ENUM, token->loc);
        pattern->as.enum_pattern.enum_name = token_name(token);
        pattern->as.enum_pattern.variant = token_name(variant);
        parse_pattern_bindings(parser, pattern);
        return pattern;
    }
    fail_at(token->loc, "expected a pattern, got %s", token_kind_name(token->kind));
    return NULL;
}

static Expr *parse_match_expr(Parser *parser) {
    Token *keyword = parser_expect(parser, TOK_KW_MATCH, "'match'");
    Expr *scrutinee = parse_expr(parser, 1, false);
    parser_expect(parser, TOK_LBRACE, "'{'");
    Expr *expr = new_expr(EXPR_MATCH, keyword->loc);
    expr->as.match_expr.scrutinee = scrutinee;
    expr->as.match_expr.arms = NULL;
    expr->as.match_expr.count = 0;
    while (!parser_check(parser, TOK_RBRACE)) {
        if (parser_check(parser, TOK_EOF)) {
            fail_at(parser_peek(parser)->loc, "unterminated match expression");
        }
        Pattern *pattern = parse_pattern(parser);
        parser_expect(parser, TOK_FAT_ARROW, "'=>'");
        Expr *body = parse_expr(parser, 1, true);
        MatchArm arm;
        arm.pattern = pattern;
        arm.body = body;
        arm.loc = pattern->loc;
        push_match_arm(&expr->as.match_expr, arm);
        if (!parser_match(parser, TOK_COMMA)) {
            if (parser_check(parser, TOK_RBRACE)) break;
            fail_at(parser_peek(parser)->loc, "expected ',' or '}' after match arm");
        }
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    return expr;
}

static Expr *parse_call_body(Parser *parser, Loc loc, const char *name,
                             Type **type_args, int type_arg_count) {
    Expr *expr = new_expr(EXPR_CALL, loc);
    expr->as.call.name = name;
    expr->as.call.type_args = type_args;
    expr->as.call.type_arg_count = type_arg_count;
    Expr **args = NULL;
    int count = 0;
    parse_call_args(parser, &args, &count);
    expr->as.call.args = args;
    expr->as.call.count = count;
    return expr;
}

static Expr *parse_struct_lit_body(Parser *parser, Loc loc, const char *name,
                                   Type **type_args, int type_arg_count) {
    parser_expect(parser, TOK_LBRACE, "'{'");
    Expr *expr = new_expr(EXPR_STRUCT_LIT, loc);
    expr->as.struct_lit.type_name = name;
    expr->as.struct_lit.type_args = type_args;
    expr->as.struct_lit.type_arg_count = type_arg_count;
    FieldInit *fields = NULL;
    int count = 0;
    if (!parser_check(parser, TOK_RBRACE)) {
        while (true) {
            Token *field = parser_expect_ident(parser, "field name");
            parser_expect(parser, TOK_COLON, "':'");
            Expr *value = parse_expr(parser, 1, true);
            FieldInit init;
            init.name = token_name(field);
            init.value = value;
            init.loc = field->loc;
            push_field_init(&fields, &count, init);
            if (!parser_match(parser, TOK_COMMA)) break;
            if (parser_check(parser, TOK_RBRACE)) break;
        }
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    expr->as.struct_lit.fields = fields;
    expr->as.struct_lit.count = count;
    return expr;
}

static Expr *parse_enum_lit_body(Parser *parser, Loc loc, const char *name,
                                 Type **type_args, int type_arg_count) {
    Token *variant = parser_expect_ident(parser, "enum variant");
    Expr *expr = new_expr(EXPR_ENUM_LIT, loc);
    expr->as.enum_lit.enum_name = name;
    expr->as.enum_lit.variant = token_name(variant);
    expr->as.enum_lit.type_args = type_args;
    expr->as.enum_lit.type_arg_count = type_arg_count;
    if (parser_check(parser, TOK_LPAREN)) {
        Expr **args = NULL;
        int count = 0;
        parse_call_args(parser, &args, &count);
        expr->as.enum_lit.args = args;
        expr->as.enum_lit.count = count;
    }
    return expr;
}

static Expr *parse_primary(Parser *parser, bool allow_struct_lit) {
    Token *token = parser_peek(parser);
    if (token->kind == TOK_KW_MATCH) {
        return parse_match_expr(parser);
    }
    if (token->kind == TOK_INT) {
        parser_advance(parser);
        Expr *expr = new_expr(EXPR_INT, token->loc);
        expr->as.integer = token->integer;
        return expr;
    }
    if (token->kind == TOK_KW_TRUE || token->kind == TOK_KW_FALSE) {
        parser_advance(parser);
        Expr *expr = new_expr(EXPR_BOOL, token->loc);
        expr->as.boolean = token->kind == TOK_KW_TRUE;
        return expr;
    }
    if (token->kind == TOK_LPAREN) {
        parser_advance(parser);
        Expr *expr = parse_expr(parser, 1, true);
        parser_expect(parser, TOK_RPAREN, "')'");
        return expr;
    }
    if (token->kind == TOK_IDENT) {
        parser_advance(parser);
        const char *name = token_name(token);

        if (parser_match(parser, TOK_COLON_COLON)) {
            Type **type_args = NULL;
            int type_arg_count = 0;
            if (parser_check(parser, TOK_LT)) {
                parse_type_arg_list(parser, &type_args, &type_arg_count);
                if (allow_struct_lit && parser_check(parser, TOK_LBRACE)) {
                    return parse_struct_lit_body(parser, token->loc, name,
                                                 type_args, type_arg_count);
                }
                if (parser_check(parser, TOK_LPAREN)) {
                    return parse_call_body(parser, token->loc, name,
                                           type_args, type_arg_count);
                }
                parser_expect(parser, TOK_COLON_COLON, "'::'");
            }
            return parse_enum_lit_body(parser, token->loc, name,
                                       type_args, type_arg_count);
        }

        if (parser_check(parser, TOK_LPAREN)) {
            return parse_call_body(parser, token->loc, name, NULL, 0);
        }

        if (allow_struct_lit && parser_check(parser, TOK_LBRACE)) {
            return parse_struct_lit_body(parser, token->loc, name, NULL, 0);
        }

        Expr *expr = new_expr(EXPR_VAR, token->loc);
        expr->as.var_name = name;
        return expr;
    }
    fail_at(token->loc, "expected an expression, got %s", token_kind_name(token->kind));
    return NULL;
}

static Expr *parse_unary(Parser *parser, bool allow_struct_lit) {
    Token *token = parser_peek(parser);
    if (token->kind == TOK_MINUS || token->kind == TOK_BANG ||
        token->kind == TOK_STAR || token->kind == TOK_AMP) {
        parser_advance(parser);
        int is_mut = 0;
        if (token->kind == TOK_AMP) is_mut = parser_match(parser, TOK_KW_MUT);
        Expr *expr = new_expr(EXPR_UNARY, token->loc);
        expr->as.unary.op = token->kind;
        expr->as.unary.operand = parse_unary(parser, allow_struct_lit);
        expr->as.unary.is_mut = is_mut;
        return expr;
    }

    Expr *expr = parse_primary(parser, allow_struct_lit);
    while (true) {
        if (parser_check(parser, TOK_DOT)) {
            parser_advance(parser);
            Token *field = parser_expect_ident(parser, "field or method name");
            if (parser_check(parser, TOK_LPAREN)) {
                Expr *call = new_expr(EXPR_METHOD_CALL, field->loc);
                call->as.method_call.base = expr;
                call->as.method_call.method = token_name(field);
                Expr **args = NULL;
                int count = 0;
                parse_call_args(parser, &args, &count);
                call->as.method_call.args = args;
                call->as.method_call.count = count;
                expr = call;
                continue;
            }
            Expr *field_expr = new_expr(EXPR_FIELD, field->loc);
            field_expr->as.field.base = expr;
            field_expr->as.field.field = token_name(field);
            expr = field_expr;
            continue;
        }
        if (parser_check(parser, TOK_LBRACKET)) {
            parser_advance(parser);
            Expr *index = parse_expr(parser, 1, true);
            parser_expect(parser, TOK_RBRACKET, "']'");
            Expr *index_expr = new_expr(EXPR_INDEX, expr->loc);
            index_expr->as.index.base = expr;
            index_expr->as.index.index = index;
            expr = index_expr;
            continue;
        }
        break;
    }
    return expr;
}

static int binary_precedence(TokenKind kind) {
    switch (kind) {
        case TOK_OROR: return 1;
        case TOK_ANDAND: return 2;
        case TOK_EQEQ:
        case TOK_NE:
        case TOK_LT:
        case TOK_LE:
        case TOK_GT:
        case TOK_GE: return 3;
        case TOK_PLUS:
        case TOK_MINUS: return 4;
        case TOK_STAR:
        case TOK_SLASH:
        case TOK_PERCENT: return 5;
        default: return 0;
    }
}

static Expr *parse_expr(Parser *parser, int min_precedence, bool allow_struct_lit) {
    Expr *left = parse_unary(parser, allow_struct_lit);
    while (true) {
        Token *op = parser_peek(parser);
        int precedence = binary_precedence(op->kind);
        if (precedence == 0 || precedence < min_precedence) break;
        parser_advance(parser);
        Expr *right = parse_expr(parser, precedence + 1, allow_struct_lit);
        Expr *binary = new_expr(EXPR_BINARY, op->loc);
        binary->as.binary.op = op->kind;
        binary->as.binary.left = left;
        binary->as.binary.right = right;
        left = binary;
    }
    return left;
}

static Stmt *parse_block(Parser *parser) {
    Token *brace = parser_expect(parser, TOK_LBRACE, "'{'");
    Stmt *stmt = new_stmt(STMT_BLOCK, brace->loc);
    stmt->as.block.items = NULL;
    stmt->as.block.count = 0;
    while (!parser_check(parser, TOK_RBRACE)) {
        if (parser_check(parser, TOK_EOF)) {
            fail_at(parser_peek(parser)->loc, "unterminated block");
        }

        Token *token = parser_peek(parser);
        if (parser_check(parser, TOK_KW_LET)) {
            parser_advance(parser);
            int is_mut = parser_match(parser, TOK_KW_MUT);
            Token *name = parser_expect_ident(parser, "variable name");
            parser_expect(parser, TOK_COLON, "':'");
            Type *type = parse_type(parser);
            parser_expect(parser, TOK_EQ, "'='");
            Expr *init = parse_expr(parser, 1, true);
            parser_expect(parser, TOK_SEMI, "';'");
            Stmt *let = new_stmt(STMT_LET, token->loc);
            let->as.let.name = token_name(name);
            let->as.let.type = type;
            let->as.let.is_mut = is_mut;
            let->as.let.init = init;
            let->as.let.loc = token->loc;
            push_stmt(&stmt->as.block, let);
            continue;
        }

        if (parser_check(parser, TOK_KW_RETURN)) {
            parser_advance(parser);
            Expr *value = NULL;
            if (!parser_check(parser, TOK_SEMI)) {
                value = parse_expr(parser, 1, true);
            }
            parser_expect(parser, TOK_SEMI, "';'");
            Stmt *ret = new_stmt(STMT_RETURN, token->loc);
            ret->as.ret.value = value;
            ret->as.ret.loc = token->loc;
            push_stmt(&stmt->as.block, ret);
            continue;
        }

        if (parser_check(parser, TOK_KW_IF)) {
            parser_advance(parser);
            Expr *condition = parse_expr(parser, 1, false);
            Stmt *then_block = parse_block(parser);
            Stmt *else_stmt = NULL;
            if (parser_match(parser, TOK_KW_ELSE)) {
                if (parser_check(parser, TOK_KW_IF)) {
                    parser_advance(parser);
                    Expr *else_condition = parse_expr(parser, 1, false);
                    Stmt *else_then = parse_block(parser);
                    Stmt *else_else = NULL;
                    if (parser_match(parser, TOK_KW_ELSE)) {
                        if (parser_check(parser, TOK_KW_IF)) {
                            fail_at(parser_peek(parser)->loc, "else-if chains deeper than one are not implemented");
                        }
                        else_else = parse_block(parser);
                    }
                    Stmt *nested = new_stmt(STMT_IF, token->loc);
                    nested->as.if_stmt.condition = else_condition;
                    nested->as.if_stmt.then_block = else_then;
                    nested->as.if_stmt.else_stmt = else_else;
                    nested->as.if_stmt.loc = token->loc;
                    else_stmt = nested;
                } else {
                    else_stmt = parse_block(parser);
                }
            }
            Stmt *if_stmt = new_stmt(STMT_IF, token->loc);
            if_stmt->as.if_stmt.condition = condition;
            if_stmt->as.if_stmt.then_block = then_block;
            if_stmt->as.if_stmt.else_stmt = else_stmt;
            if_stmt->as.if_stmt.loc = token->loc;
            push_stmt(&stmt->as.block, if_stmt);
            continue;
        }

        if (parser_check(parser, TOK_KW_WHILE)) {
            parser_advance(parser);
            Expr *condition = parse_expr(parser, 1, false);
            Stmt *body = parse_block(parser);
            Stmt *while_stmt = new_stmt(STMT_WHILE, token->loc);
            while_stmt->as.while_stmt.condition = condition;
            while_stmt->as.while_stmt.body = body;
            while_stmt->as.while_stmt.loc = token->loc;
            push_stmt(&stmt->as.block, while_stmt);
            continue;
        }

        if (parser_check(parser, TOK_LBRACE)) {
            push_stmt(&stmt->as.block, parse_block(parser));
            continue;
        }

        if (parser_check(parser, TOK_IDENT) && parser_peek_n(parser, 1)->kind == TOK_EQ) {
            Token *name = parser_advance(parser);
            parser_expect(parser, TOK_EQ, "'='");
            Expr *value = parse_expr(parser, 1, true);
            parser_expect(parser, TOK_SEMI, "';'");
            Stmt *assign = new_stmt(STMT_ASSIGN, name->loc);
            assign->as.assign.name = token_name(name);
            assign->as.assign.value = value;
            assign->as.assign.loc = name->loc;
            push_stmt(&stmt->as.block, assign);
            continue;
        }

        Expr *expr = parse_expr(parser, 1, true);
        parser_expect(parser, TOK_SEMI, "';'");
        Stmt *expr_stmt = new_stmt(STMT_EXPR, token->loc);
        expr_stmt->as.expr = expr;
        push_stmt(&stmt->as.block, expr_stmt);
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    return stmt;
}

static StructDecl parse_struct(Parser *parser) {
    Token *keyword = parser_expect(parser, TOK_KW_STRUCT, "'struct'");
    Token *name = parser_expect_ident(parser, "struct name");
    StructDecl decl;
    memset(&decl, 0, sizeof(decl));
    decl.name = token_name(name);
    decl.loc = keyword->loc;
    parse_type_param_list(parser, &decl.type_params, &decl.type_param_count);
    parser_expect(parser, TOK_LBRACE, "'{'");
    while (!parser_check(parser, TOK_RBRACE)) {
        Token *field = parser_expect_ident(parser, "field name");
        parser_expect(parser, TOK_COLON, "':'");
        Type *type = parse_type(parser);
        Field item;
        item.name = token_name(field);
        item.type = type;
        item.loc = field->loc;
        push_field(&decl.fields, &decl.field_count, item);
        if (!parser_match(parser, TOK_COMMA)) break;
        if (parser_check(parser, TOK_RBRACE)) break;
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    parser_match(parser, TOK_SEMI);
    return decl;
}

static EnumDecl parse_enum(Parser *parser) {
    Token *keyword = parser_expect(parser, TOK_KW_ENUM, "'enum'");
    Token *name = parser_expect_ident(parser, "enum name");
    EnumDecl decl;
    memset(&decl, 0, sizeof(decl));
    decl.name = token_name(name);
    decl.loc = keyword->loc;
    parse_type_param_list(parser, &decl.type_params, &decl.type_param_count);
    parser_expect(parser, TOK_LBRACE, "'{'");
    while (!parser_check(parser, TOK_RBRACE)) {
        Token *variant_name = parser_expect_ident(parser, "enum variant");
        EnumVariant variant;
        memset(&variant, 0, sizeof(variant));
        variant.name = token_name(variant_name);
        variant.loc = variant_name->loc;
        if (parser_match(parser, TOK_LPAREN)) {
            if (!parser_check(parser, TOK_RPAREN)) {
                while (true) {
                    Param payload;
                    memset(&payload, 0, sizeof(payload));
                    if (parser_check(parser, TOK_IDENT) &&
                        parser_peek_n(parser, 1)->kind == TOK_COLON) {
                        Token *payload_name = parser_advance(parser);
                        parser_expect(parser, TOK_COLON, "':'");
                        payload.name = token_name(payload_name);
                        payload.loc = payload_name->loc;
                        payload.type = parse_type(parser);
                    } else {
                        payload.name = "";
                        payload.loc = parser_peek(parser)->loc;
                        payload.type = parse_type(parser);
                    }
                    push_param(&variant.payload, &variant.payload_count, payload);
                    if (!parser_match(parser, TOK_COMMA)) break;
                    if (parser_check(parser, TOK_RPAREN)) break;
                }
            }
            parser_expect(parser, TOK_RPAREN, "')'");
        }
        push_variant(&decl.variants, &decl.variant_count, variant);
        if (!parser_match(parser, TOK_COMMA)) break;
        if (parser_check(parser, TOK_RBRACE)) break;
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    parser_match(parser, TOK_SEMI);
    return decl;
}

static FnDecl parse_function_common(Parser *parser, bool allow_signature) {
    Token *keyword = parser_expect(parser, TOK_KW_FN, "'fn'");
    Token *name = parser_expect_ident(parser, "function name");
    FnDecl decl;
    memset(&decl, 0, sizeof(decl));
    decl.name = token_name(name);
    decl.loc = keyword->loc;
    parse_type_param_list(parser, &decl.type_params, &decl.type_param_count);
    parser_expect(parser, TOK_LPAREN, "'('");
    if (!parser_check(parser, TOK_RPAREN)) {
        while (true) {
            Param param;
            memset(&param, 0, sizeof(param));
            int self_ref = 0;
            int self_mut = 0;
            if (parser_at_self_param(parser, &self_ref, &self_mut)) {
                if (self_ref) parser_advance(parser);
                if (self_mut) parser_advance(parser);
                Token *self = parser_advance(parser);
                param.name = "self";
                param.type = self_ref ? ty_reference(ty_param("Self"), self_mut)
                                      : ty_param("Self");
                param.is_self = 1;
                param.loc = self->loc;
            } else {
                Token *param_name = parser_expect_ident(parser, "parameter name");
                parser_expect(parser, TOK_COLON, "':'");
                param.name = token_name(param_name);
                param.type = parse_type(parser);
                param.loc = param_name->loc;
            }
            push_param(&decl.params, &decl.param_count, param);
            if (!parser_match(parser, TOK_COMMA)) break;
            if (parser_check(parser, TOK_RPAREN)) break;
        }
    }
    parser_expect(parser, TOK_RPAREN, "')'");
    if (parser_match(parser, TOK_ARROW)) {
        decl.return_type = parse_type(parser);
    } else {
        decl.return_type = ty_void();
    }
    if (parser_check(parser, TOK_LBRACE)) {
        decl.body = parse_block(parser);
    } else if (allow_signature && parser_check(parser, TOK_SEMI)) {
        parser_advance(parser);
/* body intentionally absent for a trait method signature */
    } else {
        fail_at(parser_peek(parser)->loc, "expected function body");
    }
    return decl;
}

static FnDecl parse_function(Parser *parser) {
    return parse_function_common(parser, false);
}

static TraitDecl parse_trait(Parser *parser) {
    Token *keyword = parser_expect(parser, TOK_KW_TRAIT, "'trait'");
    Token *name = parser_expect_ident(parser, "trait name");
    TraitDecl decl;
    memset(&decl, 0, sizeof(decl));
    decl.name = token_name(name);
    decl.loc = keyword->loc;
    parser_expect(parser, TOK_LBRACE, "'{'");
    while (!parser_check(parser, TOK_RBRACE)) {
        FnDecl method = parse_function_common(parser, true);
        if (method.body) {
            fail_at(method.loc, "trait methods cannot have bodies in v0.1");
        }
        push_method(&decl.methods, &decl.method_count, method);
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    parser_match(parser, TOK_SEMI);
    return decl;
}

static ImplDecl parse_impl(Parser *parser) {
    Token *keyword = parser_expect(parser, TOK_KW_IMPL, "'impl'");
    ImplDecl decl;
    memset(&decl, 0, sizeof(decl));
    decl.loc = keyword->loc;

    int start = parser->pos;
    if (parser_check(parser, TOK_IDENT)) {
        parser_advance(parser);
        if (parser_match(parser, TOK_KW_FOR)) {
            decl.trait_name = token_name(&parser->tokens[start]);
            decl.target = parse_type(parser);
        } else {
            parser->pos = start;
            decl.trait_name = NULL;
            decl.target = parse_type(parser);
        }
    } else {
        parser->pos = start;
        decl.trait_name = NULL;
        decl.target = parse_type(parser);
    }

    parser_expect(parser, TOK_LBRACE, "'{'");
    while (!parser_check(parser, TOK_RBRACE)) {
        FnDecl method = parse_function_common(parser, false);
        push_method(&decl.methods, &decl.method_count, method);
    }
    parser_expect(parser, TOK_RBRACE, "'}'");
    parser_match(parser, TOK_SEMI);
    return decl;
}

static Program *parse_tokens(Parser *parser) {
    Program *program = xcalloc(1, sizeof(Program));
    while (!parser_check(parser, TOK_EOF)) {
        parser_match(parser, TOK_KW_PUB);
        if (parser_check(parser, TOK_KW_STRUCT)) {
            StructDecl decl = parse_struct(parser);
            push_struct(program, decl);
            continue;
        }
        if (parser_check(parser, TOK_KW_ENUM)) {
            EnumDecl decl = parse_enum(parser);
            push_enum(program, decl);
            continue;
        }
        if (parser_check(parser, TOK_KW_FN)) {
            FnDecl decl = parse_function(parser);
            push_function(program, decl);
            continue;
        }
        if (parser_check(parser, TOK_KW_TRAIT)) {
            TraitDecl decl = parse_trait(parser);
            push_trait(program, decl);
            continue;
        }
        if (parser_check(parser, TOK_KW_IMPL)) {
            ImplDecl decl = parse_impl(parser);
            push_impl(program, decl);
            continue;
        }
        Token *token = parser_peek(parser);
        if (token->kind == TOK_KW_MATCH ||
            token->kind == TOK_KW_MOD ||
            token->kind == TOK_KW_USE || token->kind == TOK_KW_UNSAFE ||
            token->kind == TOK_KW_EXTERN || token->kind == TOK_KW_FOR) {
            fail_at(token->loc, "%s is reserved but not implemented in v0.1",
                    token_kind_name(token->kind));
        }
        fail_at(token->loc, "expected a declaration, got %s", token_kind_name(token->kind));
    }
    return program;
}

Program *parse_program(const char *source, const char *filename) {
    g_file = filename;
    int count = 0;
    Token *tokens = lex_source(source, &count);
    Parser parser;
    parser.tokens = tokens;
    parser.count = count;
    parser.pos = 0;
    parser.filename = filename;
    return parse_tokens(&parser);
}
