#include "flintc.h"

#include <string.h>

typedef struct Var {
    const char *name;
    Type *type;
    int is_mut;
    int moved;
    struct Var *next;
} Var;

typedef struct Scope {
    Var *vars;
    struct Scope *parent;
} Scope;

typedef struct {
    Program *program;
    Scope *scope;
    FnDecl *current_fn;
} Checker;

static StructDecl *find_struct(Program *program, const char *name) {
    for (int i = 0; i < program->struct_count; i++) {
        if (strcmp(program->structs[i].name, name) == 0) {
            return &program->structs[i];
        }
    }
    return NULL;
}

static EnumDecl *find_enum(Program *program, const char *name) {
    for (int i = 0; i < program->enum_count; i++) {
        if (strcmp(program->enums[i].name, name) == 0) {
            return &program->enums[i];
        }
    }
    return NULL;
}

static FnDecl *find_function(Program *program, const char *name) {
    for (int i = 0; i < program->function_count; i++) {
        if (strcmp(program->functions[i].name, name) == 0) {
            return &program->functions[i];
        }
    }
    return NULL;
}

static Field *find_field(StructDecl *decl, const char *name) {
    for (int i = 0; i < decl->field_count; i++) {
        if (strcmp(decl->fields[i].name, name) == 0) {
            return &decl->fields[i];
        }
    }
    return NULL;
}

static EnumVariant *find_variant(EnumDecl *decl, const char *name) {
    for (int i = 0; i < decl->variant_count; i++) {
        if (strcmp(decl->variants[i].name, name) == 0) {
            return &decl->variants[i];
        }
    }
    return NULL;
}

static Var *lookup_var(Scope *scope, const char *name) {
    for (Scope *current = scope; current; current = current->parent) {
        for (Var *var = current->vars; var; var = var->next) {
            if (strcmp(var->name, name) == 0) return var;
        }
    }
    return NULL;
}

static Var *lookup_current_var(Scope *scope, const char *name) {
    if (!scope) return NULL;
    for (Var *var = scope->vars; var; var = var->next) {
        if (strcmp(var->name, name) == 0) return var;
    }
    return NULL;
}

static void declare_var(Scope *scope, const char *name, Type *type, int is_mut, Loc loc) {
    if (lookup_current_var(scope, name)) {
        fail_at(loc, "duplicate variable '%s'", name);
    }
    Var *var = xcalloc(1, sizeof(Var));
    var->name = name;
    var->type = type;
    var->is_mut = is_mut;
    var->next = scope->vars;
    scope->vars = var;
}

static Type *resolve_type(Checker *checker, Type *type, Loc loc) {
    if (!type) return ty_error();
    switch (type->kind) {
        case TY_PRIMITIVE:
        case TY_VOID:
        case TY_ERROR:
            return type;
        case TY_NAMED:
            if (!find_struct(checker->program, type->name) &&
                !find_enum(checker->program, type->name)) {
                fail_at(loc, "unknown type '%s'", type->name);
            }
            return type;
        case TY_REFERENCE:
        case TY_POINTER:
        case TY_ARRAY:
            resolve_type(checker, type->element, loc);
            return type;
    }
    return type;
}

static bool is_assignable(Type *from, Type *to) {
    if (!from || !to) return false;
    if (from->kind == TY_ERROR || to->kind == TY_ERROR) return true;
    if (type_equal(from, to)) return true;
    return is_integer_type(from) && is_integer_type(to);
}

static bool is_copy_type(Type *type) {
    if (!type) return true;
    switch (type->kind) {
        case TY_PRIMITIVE:
        case TY_REFERENCE:
        case TY_POINTER:
        case TY_VOID:
        case TY_ERROR:
            return true;
        case TY_NAMED:
        case TY_ARRAY:
            return false;
    }
    return false;
}

static void mark_moved(Checker *checker, Expr *expr, Type *type) {
    if (!expr || is_copy_type(type)) return;
    if (expr->kind != EXPR_VAR) return;
    Var *var = lookup_var(checker->scope, expr->as.var_name);
    if (var) var->moved = 1;
}

static bool stmt_guarantees_return(Stmt *stmt);

static bool block_guarantees_return(Stmt *block) {
    if (!block || block->kind != STMT_BLOCK) return false;
    for (int i = 0; i < block->as.block.count; i++) {
        Stmt *stmt = block->as.block.items[i];
        if (stmt_guarantees_return(stmt)) return true;
    }
    return false;
}

static bool stmt_guarantees_return(Stmt *stmt) {
    if (!stmt) return false;
    switch (stmt->kind) {
        case STMT_RETURN:
            return true;
        case STMT_BLOCK:
            return block_guarantees_return(stmt);
        case STMT_IF:
            return stmt->as.if_stmt.else_stmt != NULL &&
                   stmt_guarantees_return(stmt->as.if_stmt.then_block) &&
                   stmt_guarantees_return(stmt->as.if_stmt.else_stmt);
        default:
            return false;
    }
}

static Type *check_expr(Checker *checker, Expr *expr);

static Type *check_match(Checker *checker, Expr *expr) {
    Type *scrutinee = check_expr(checker, expr->as.match_expr.scrutinee);
    if (scrutinee->kind != TY_NAMED) {
        fail_at(expr->as.match_expr.scrutinee->loc, "match scrutinee must be an enum");
    }
    EnumDecl *decl = find_enum(checker->program, scrutinee->name);
    if (!decl) {
        fail_at(expr->as.match_expr.scrutinee->loc, "match scrutinee must be an enum");
    }
    if (expr->as.match_expr.count == 0) {
        fail_at(expr->loc, "match expression must have at least one arm");
    }

    bool *covered = xcalloc((size_t)decl->variant_count, sizeof(bool));
    bool wildcard = false;
    Type *result = NULL;

    for (int i = 0; i < expr->as.match_expr.count; i++) {
        MatchArm *arm = &expr->as.match_expr.arms[i];
        Pattern *pattern = arm->pattern;

        Scope scope;
        memset(&scope, 0, sizeof(scope));
        scope.parent = checker->scope;
        checker->scope = &scope;

        if (pattern->kind == PAT_WILDCARD) {
            wildcard = true;
        } else if (pattern->kind == PAT_ENUM) {
            if (strcmp(pattern->as.enum_pattern.enum_name, decl->name) != 0) {
                fail_at(pattern->loc, "pattern enum '%s' does not match scrutinee enum '%s'",
                        pattern->as.enum_pattern.enum_name, decl->name);
            }
            EnumVariant *variant = find_variant(decl, pattern->as.enum_pattern.variant);
            if (!variant) {
                fail_at(pattern->loc, "unknown variant '%s' of enum '%s'",
                        pattern->as.enum_pattern.variant, decl->name);
            }
            if (variant->payload_count != pattern->as.enum_pattern.binding_count) {
                fail_at(pattern->loc, "variant '%s' expects %d bindings, got %d",
                        variant->name, variant->payload_count,
                        pattern->as.enum_pattern.binding_count);
            }
            for (int b = 0; b < pattern->as.enum_pattern.binding_count; b++) {
                const char *name = pattern->as.enum_pattern.bindings[b];
                if (strcmp(name, "_") == 0) continue;
                declare_var(checker->scope, name, variant->payload[b].type, 0, pattern->loc);
            }
            int variant_index = (int)(variant - decl->variants);
            covered[variant_index] = true;
        } else {
            fail_at(pattern->loc, "only enum and wildcard patterns are implemented in v0.1");
        }

        Type *body = check_expr(checker, arm->body);
        if (result == NULL) {
            result = body;
        } else if (!is_assignable(body, result)) {
            fail_at(arm->body->loc, "match arm type mismatch");
        }
        checker->scope = scope.parent;
    }

    if (!wildcard) {
        for (int i = 0; i < decl->variant_count; i++) {
            if (!covered[i]) {
                fail_at(expr->loc, "match is not exhaustive: missing variant '%s'",
                        decl->variants[i].name);
            }
        }
    }

    return result ? result : ty_error();
}


static Type *check_binary(Checker *checker, Expr *expr) {
    Type *left = check_expr(checker, expr->as.binary.left);
    Type *right = check_expr(checker, expr->as.binary.right);
    TokenKind op = expr->as.binary.op;

    if (op == TOK_ANDAND || op == TOK_OROR) {
        if (!is_bool_type(left) || !is_bool_type(right)) {
            fail_at(expr->loc, "logical operator requires bool operands");
        }
        return ty_primitive("bool");
    }
    if (op == TOK_EQEQ || op == TOK_NE) {
        if (!type_equal(left, right)) {
            fail_at(expr->loc, "operand types must match");
        }
        return ty_primitive("bool");
    }
    if (op == TOK_LT || op == TOK_LE || op == TOK_GT || op == TOK_GE) {
        if (!is_integer_type(left) || !is_integer_type(right)) {
            fail_at(expr->loc, "comparison requires integer operands");
        }
        if (!type_equal(left, right)) {
            fail_at(expr->loc, "operand types must match");
        }
        return ty_primitive("bool");
    }
    if (op == TOK_PLUS || op == TOK_MINUS || op == TOK_STAR ||
        op == TOK_SLASH || op == TOK_PERCENT) {
        if (!is_integer_type(left) || !is_integer_type(right)) {
            fail_at(expr->loc, "arithmetic operator requires integer operands");
        }
        if (!type_equal(left, right)) {
            fail_at(expr->loc, "operand types must match");
        }
        return left;
    }
    fail_at(expr->loc, "unsupported binary operator");
    return ty_error();
}

static Type *check_unary(Checker *checker, Expr *expr) {
    Type *operand = check_expr(checker, expr->as.unary.operand);
    switch (expr->as.unary.op) {
        case TOK_MINUS:
            if (!is_integer_type(operand)) {
                fail_at(expr->loc, "unary '-' requires an integer operand");
            }
            return operand;
        case TOK_BANG:
            if (!is_bool_type(operand)) {
                fail_at(expr->loc, "unary '!' requires a bool operand");
            }
            return ty_primitive("bool");
        case TOK_STAR:
            if (operand->kind != TY_POINTER && operand->kind != TY_REFERENCE) {
                fail_at(expr->loc, "cannot dereference a non-pointer value");
            }
            return operand->element;
        case TOK_AMP:
            return ty_reference(operand, expr->as.unary.is_mut);
        default:
            fail_at(expr->loc, "unsupported unary operator");
            return ty_error();
    }
}

static Type *check_call(Checker *checker, Expr *expr) {
    FnDecl *fn = find_function(checker->program, expr->as.call.name);
    if (!fn) {
        fail_at(expr->loc, "unknown function '%s'", expr->as.call.name);
    }
    if (fn->param_count != expr->as.call.count) {
        fail_at(expr->loc, "function '%s' expects %d arguments, got %d",
                fn->name, fn->param_count, expr->as.call.count);
    }
    for (int i = 0; i < expr->as.call.count; i++) {
        Type *arg = check_expr(checker, expr->as.call.args[i]);
        if (!is_assignable(arg, fn->params[i].type)) {
            fail_at(expr->as.call.args[i]->loc, "argument %d of '%s' has type mismatch",
                    i + 1, fn->name);
        }
        mark_moved(checker, expr->as.call.args[i], arg);
    }
    return fn->return_type;
}

static Type *check_field(Checker *checker, Expr *expr) {
    Type *base = check_expr(checker, expr->as.field.base);
    if (base->kind != TY_NAMED) {
        fail_at(expr->loc, "field access requires a struct");
    }
    StructDecl *decl = find_struct(checker->program, base->name);
    if (!decl) {
        fail_at(expr->loc, "field access requires a struct, got '%s'", base->name);
    }
    Field *field = find_field(decl, expr->as.field.field);
    if (!field) {
        fail_at(expr->loc, "unknown field '%s' on struct '%s'",
                expr->as.field.field, decl->name);
    }
    return field->type;
}

static Type *check_index(Checker *checker, Expr *expr) {
    Type *base = check_expr(checker, expr->as.index.base);
    Type *index = check_expr(checker, expr->as.index.index);
    if (base->kind != TY_ARRAY) {
        fail_at(expr->loc, "indexing requires an array");
    }
    if (!is_integer_type(index)) {
        fail_at(expr->loc, "array index must be an integer");
    }
    return base->element;
}

static Type *check_struct_lit(Checker *checker, Expr *expr) {
    StructDecl *decl = find_struct(checker->program, expr->as.struct_lit.type_name);
    if (!decl) {
        fail_at(expr->loc, "unknown type '%s'", expr->as.struct_lit.type_name);
    }
    bool *seen = xcalloc((size_t)decl->field_count, sizeof(bool));
    for (int i = 0; i < expr->as.struct_lit.count; i++) {
        FieldInit *init = &expr->as.struct_lit.fields[i];
        Field *field = find_field(decl, init->name);
        if (!field) {
            fail_at(init->loc, "unknown field '%s' on struct '%s'", init->name, decl->name);
        }
        int field_index = (int)(field - decl->fields);
        if (seen[field_index]) {
            fail_at(init->loc, "duplicate field '%s' in struct literal", init->name);
        }
        seen[field_index] = true;
        Type *value = check_expr(checker, init->value);
        if (!is_assignable(value, field->type)) {
            fail_at(init->value->loc, "field '%s' has type mismatch", init->name);
        }
        mark_moved(checker, init->value, value);
    }
    for (int i = 0; i < decl->field_count; i++) {
        if (!seen[i]) {
            fail_at(expr->loc, "missing field '%s' in struct literal", decl->fields[i].name);
        }
    }
    return ty_named(decl->name);
}

static Type *check_enum_lit(Checker *checker, Expr *expr) {
    EnumDecl *decl = find_enum(checker->program, expr->as.enum_lit.enum_name);
    if (!decl) {
        fail_at(expr->loc, "unknown type '%s'", expr->as.enum_lit.enum_name);
    }
    EnumVariant *variant = find_variant(decl, expr->as.enum_lit.variant);
    if (!variant) {
        fail_at(expr->loc, "unknown variant '%s' of enum '%s'",
                expr->as.enum_lit.variant, decl->name);
    }
    if (variant->payload_count != expr->as.enum_lit.count) {
        fail_at(expr->loc, "variant '%s' expects %d values, got %d",
                variant->name, variant->payload_count, expr->as.enum_lit.count);
    }
    for (int i = 0; i < expr->as.enum_lit.count; i++) {
        Type *arg = check_expr(checker, expr->as.enum_lit.args[i]);
        if (!is_assignable(arg, variant->payload[i].type)) {
            fail_at(expr->as.enum_lit.args[i]->loc,
                    "payload %d of variant '%s' has type mismatch", i + 1, variant->name);
        }
        mark_moved(checker, expr->as.enum_lit.args[i], arg);
    }
    return ty_named(decl->name);
}

static Type *check_expr(Checker *checker, Expr *expr) {
    Type *type = ty_error();
    switch (expr->kind) {
        case EXPR_INT:
            type = ty_primitive("i64");
            break;
        case EXPR_BOOL:
            type = ty_primitive("bool");
            break;
        case EXPR_VAR: {
            Var *var = lookup_var(checker->scope, expr->as.var_name);
            if (!var) {
                fail_at(expr->loc, "undefined variable '%s'", expr->as.var_name);
            }
            if (var->moved) {
                fail_at(expr->loc, "use of moved value '%s'", expr->as.var_name);
            }
            type = var->type;
            break;
        }
        case EXPR_BINARY:
            type = check_binary(checker, expr);
            break;
        case EXPR_UNARY:
            type = check_unary(checker, expr);
            break;
        case EXPR_CALL:
            type = check_call(checker, expr);
            break;
        case EXPR_FIELD:
            type = check_field(checker, expr);
            break;
        case EXPR_INDEX:
            type = check_index(checker, expr);
            break;
        case EXPR_STRUCT_LIT:
            type = check_struct_lit(checker, expr);
            break;
        case EXPR_ENUM_LIT:
            type = check_enum_lit(checker, expr);
            break;
        case EXPR_MATCH:
            type = check_match(checker, expr);
            break;
    }
    expr->type = type;
    return type;
}

static void check_block(Checker *checker, Stmt *block);

static void check_stmt(Checker *checker, Stmt *stmt) {
    switch (stmt->kind) {
        case STMT_LET: {
            Type *type = resolve_type(checker, stmt->as.let.type, stmt->as.let.loc);
            Type *init = check_expr(checker, stmt->as.let.init);
            if (!is_assignable(init, type)) {
                fail_at(stmt->as.let.init->loc,
                        "type mismatch: expected '%s', got '%s'",
                        type_label(type), type_label(init));
            }
            mark_moved(checker, stmt->as.let.init, init);
            declare_var(checker->scope, stmt->as.let.name, type, stmt->as.let.is_mut,
                        stmt->as.let.loc);
            break;
        }
        case STMT_ASSIGN: {
            Var *var = lookup_var(checker->scope, stmt->as.assign.name);
            if (!var) {
                fail_at(stmt->as.assign.loc, "undefined variable '%s'", stmt->as.assign.name);
            }
            if (!var->is_mut) {
                fail_at(stmt->as.assign.loc, "cannot assign to immutable variable '%s'",
                        stmt->as.assign.name);
            }
            if (var->moved) {
                fail_at(stmt->as.assign.loc, "cannot assign to moved variable '%s'",
                        stmt->as.assign.name);
            }
            Type *value = check_expr(checker, stmt->as.assign.value);
            if (!is_assignable(value, var->type)) {
                fail_at(stmt->as.assign.value->loc,
                        "assignment type mismatch: expected '%s', got '%s'",
                        type_label(var->type), type_label(value));
            }
            mark_moved(checker, stmt->as.assign.value, value);
            break;
        }
        case STMT_RETURN: {
            if (!checker->current_fn) {
                fail_at(stmt->loc, "return outside a function");
            }
            Type *ret = checker->current_fn->return_type;
            if (ret->kind == TY_VOID) {
                if (stmt->as.ret.value) {
                    fail_at(stmt->loc, "void function '%s' cannot return a value",
                            checker->current_fn->name);
                }
            } else {
                if (!stmt->as.ret.value) {
                    fail_at(stmt->loc, "function '%s' must return a value",
                            checker->current_fn->name);
                }
                Type *value = check_expr(checker, stmt->as.ret.value);
                if (!is_assignable(value, ret)) {
                    fail_at(stmt->as.ret.value->loc,
                            "return type mismatch: expected '%s', got '%s'",
                            type_label(ret), type_label(value));
                }
                mark_moved(checker, stmt->as.ret.value, value);
            }
            break;
        }
        case STMT_EXPR:
            check_expr(checker, stmt->as.expr);
            break;
        case STMT_IF: {
            Type *condition = check_expr(checker, stmt->as.if_stmt.condition);
            if (!is_bool_type(condition)) {
                fail_at(stmt->as.if_stmt.condition->loc, "if condition must be bool");
            }
            check_block(checker, stmt->as.if_stmt.then_block);
            if (stmt->as.if_stmt.else_stmt) {
                check_stmt(checker, stmt->as.if_stmt.else_stmt);
            }
            break;
        }
        case STMT_WHILE: {
            Type *condition = check_expr(checker, stmt->as.while_stmt.condition);
            if (!is_bool_type(condition)) {
                fail_at(stmt->as.while_stmt.condition->loc, "while condition must be bool");
            }
            check_block(checker, stmt->as.while_stmt.body);
            break;
        }
        case STMT_BLOCK:
            check_block(checker, stmt);
            break;
    }
}

static void check_block(Checker *checker, Stmt *block) {
    if (!block || block->kind != STMT_BLOCK) {
        fail_at(block ? block->loc : (Loc){0, 0}, "expected a block");
    }
    Scope scope;
    memset(&scope, 0, sizeof(scope));
    scope.parent = checker->scope;
    checker->scope = &scope;
    for (int i = 0; i < block->as.block.count; i++) {
        check_stmt(checker, block->as.block.items[i]);
    }
    checker->scope = scope.parent;
}

static void check_function(Checker *checker, FnDecl *fn) {
    checker->current_fn = fn;
    Scope scope;
    memset(&scope, 0, sizeof(scope));
    scope.parent = checker->scope;
    checker->scope = &scope;

    for (int i = 0; i < fn->param_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(fn->params[i].name, fn->params[j].name) == 0) {
                fail_at(fn->params[i].loc, "duplicate parameter '%s'", fn->params[i].name);
            }
        }
        declare_var(checker->scope, fn->params[i].name, fn->params[i].type, 1,
                    fn->params[i].loc);
    }

    check_block(checker, fn->body);
    if (fn->return_type->kind != TY_VOID && !block_guarantees_return(fn->body)) {
        fail_at(fn->loc, "function '%s' must return a value on every path", fn->name);
    }

    checker->scope = scope.parent;
    checker->current_fn = NULL;
}

static void check_declarations(Checker *checker) {
    Program *program = checker->program;

    for (int i = 0; i < program->function_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(program->functions[i].name, program->functions[j].name) == 0) {
                fail_at(program->functions[i].loc, "duplicate function '%s'",
                        program->functions[i].name);
            }
        }
    }
    for (int i = 0; i < program->struct_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(program->structs[i].name, program->structs[j].name) == 0) {
                fail_at(program->structs[i].loc, "duplicate struct '%s'",
                        program->structs[i].name);
            }
        }
    }
    for (int i = 0; i < program->enum_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(program->enums[i].name, program->enums[j].name) == 0) {
                fail_at(program->enums[i].loc, "duplicate enum '%s'",
                        program->enums[i].name);
            }
        }
    }

    for (int i = 0; i < program->struct_count; i++) {
        StructDecl *decl = &program->structs[i];
        for (int j = 0; j < decl->field_count; j++) {
            for (int k = 0; k < j; k++) {
                if (strcmp(decl->fields[j].name, decl->fields[k].name) == 0) {
                    fail_at(decl->fields[j].loc, "duplicate field '%s'", decl->fields[j].name);
                }
            }
            resolve_type(checker, decl->fields[j].type, decl->fields[j].loc);
        }
    }

    for (int i = 0; i < program->enum_count; i++) {
        EnumDecl *decl = &program->enums[i];
        for (int j = 0; j < decl->variant_count; j++) {
            for (int k = 0; k < j; k++) {
                if (strcmp(decl->variants[j].name, decl->variants[k].name) == 0) {
                    fail_at(decl->variants[j].loc, "duplicate variant '%s'",
                            decl->variants[j].name);
                }
            }
            for (int p = 0; p < decl->variants[j].payload_count; p++) {
                resolve_type(checker, decl->variants[j].payload[p].type,
                             decl->variants[j].payload[p].loc);
            }
        }
    }

    for (int i = 0; i < program->function_count; i++) {
        FnDecl *fn = &program->functions[i];
        for (int p = 0; p < fn->param_count; p++) {
            resolve_type(checker, fn->params[p].type, fn->params[p].loc);
        }
        resolve_type(checker, fn->return_type, fn->loc);
    }
}

void check_program(Program *program) {
    Checker checker;
    memset(&checker, 0, sizeof(checker));
    checker.program = program;
    checker.scope = NULL;
    checker.current_fn = NULL;

    check_declarations(&checker);
    for (int i = 0; i < program->function_count; i++) {
        check_function(&checker, &program->functions[i]);
    }
}
