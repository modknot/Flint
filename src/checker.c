#include "flintc.h"

#include <string.h>

typedef struct Var {
    const char *name;
    Type *type;
    int is_mut;
    int moved;
    int depth;
    struct Var *next;
} Var;

typedef struct Scope {
    Var *vars;
    struct Scope *parent;
} Scope;

typedef struct Borrow {
    Var *source;
    Var *owner;
    int is_mut;
    int active;
    Loc loc;
    struct Borrow *next;
} Borrow;

typedef struct {
    const char *name;
    Type *type;
    const char *trait_name;
} GenericBinding;

typedef struct {
    GenericBinding *items;
    int count;
} GenericEnv;

typedef struct {
    Program *program;
    Scope *scope;
    Borrow *borrows;
    int depth;
    GenericEnv *generics;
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

static TraitDecl *find_trait(Program *program, const char *name) {
    for (int i = 0; i < program->trait_count; i++) {
        if (strcmp(program->traits[i].name, name) == 0) {
            return &program->traits[i];
        }
    }
    return NULL;
}

static bool type_implements(Program *program, Type *type, const char *trait_name) {
    for (int i = 0; i < program->impl_count; i++) {
        ImplDecl *impl = &program->impls[i];
        if (!impl->trait_name) continue;
        if (strcmp(impl->trait_name, trait_name) == 0 &&
            type_equal(impl->target, type)) {
            return true;
        }
    }
    return false;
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

static bool type_contains_reference(Type *type) {
    if (!type) return false;
    if (type->kind == TY_REFERENCE) return true;
    if (type->kind == TY_ARRAY) return type_contains_reference(type->element);
    if (type->kind == TY_NAMED) {
        for (int i = 0; i < type->arg_count; i++) {
            if (type_contains_reference(type->args[i])) return true;
        }
    }
    return false;
}

static void borrow_flags(Checker *checker, Var *source, int *any, int *mutable) {
    *any = 0;
    *mutable = 0;
    for (Borrow *borrow = checker->borrows; borrow; borrow = borrow->next) {
        if (!borrow->active || borrow->source != source) continue;
        *any = 1;
        if (borrow->is_mut) *mutable = 1;
    }
}

static void borrow_add(Checker *checker, Var *source, int is_mut, Loc loc) {
    Borrow *borrow = xcalloc(1, sizeof(Borrow));
    borrow->source = source;
    borrow->is_mut = is_mut;
    borrow->active = 1;
    borrow->loc = loc;
    borrow->next = checker->borrows;
    checker->borrows = borrow;
}

static Var *root_var(Checker *checker, Expr *expr) {
    if (!expr) return NULL;
    if (expr->kind == EXPR_VAR) {
        return lookup_var(checker->scope, expr->as.var_name);
    }
    if (expr->kind == EXPR_FIELD) {
        return root_var(checker, expr->as.field.base);
    }
    if (expr->kind == EXPR_INDEX) {
        return root_var(checker, expr->as.index.base);
    }
    return NULL;
}

static void adopt_temporary_borrows(Checker *checker, Var *owner) {
    for (Borrow *borrow = checker->borrows; borrow; borrow = borrow->next) {
        if (borrow->active && !borrow->owner) {
            borrow->owner = owner;
        }
    }
}

static void release_scope_borrows(Checker *checker, int depth) {
    for (Borrow *borrow = checker->borrows; borrow; borrow = borrow->next) {
        if (borrow->active && borrow->owner && borrow->owner->depth == depth) {
            borrow->active = 0;
        }
    }
}

static void release_temporary_borrows(Checker *checker) {
    for (Borrow *borrow = checker->borrows; borrow; borrow = borrow->next) {
        if (borrow->active && !borrow->owner) {
            borrow->active = 0;
        }
    }
}

static void release_all_borrows(Checker *checker) {
    for (Borrow *borrow = checker->borrows; borrow; borrow = borrow->next) {
        borrow->active = 0;
    }
}

static Type *generic_lookup(GenericEnv *env, const char *name) {
    if (!env) return NULL;
    for (int i = 0; i < env->count; i++) {
        if (strcmp(env->items[i].name, name) == 0) return env->items[i].type;
    }
    return NULL;
}

static GenericBinding *generic_binding_lookup(GenericEnv *env, const char *name) {
    if (!env) return NULL;
    for (int i = 0; i < env->count; i++) {
        if (strcmp(env->items[i].name, name) == 0) return &env->items[i];
    }
    return NULL;
}

static void validate_type_params(Checker *checker, TypeParam *params, int count,
                                 bool allow_bounds) {
    for (int i = 0; i < count; i++) {
        if (!params[i].trait_name) continue;
        if (!allow_bounds) {
            fail_at(params[i].loc,
                    "trait bounds on struct and enum type parameters are not implemented in v0.1");
        }
        if (!find_trait(checker->program, params[i].trait_name)) {
            fail_at(params[i].loc, "unknown trait '%s'", params[i].trait_name);
        }
    }
}

static GenericEnv make_param_env(TypeParam *params, int count) {
    GenericEnv env;
    memset(&env, 0, sizeof(env));
    if (count == 0) return env;
    env.items = xcalloc((size_t)count, sizeof(GenericBinding));
    env.count = count;
    for (int i = 0; i < count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(params[i].name, params[j].name) == 0) {
                fail_at(params[i].loc, "duplicate type parameter '%s'", params[i].name);
            }
        }
        env.items[i].name = params[i].name;
        env.items[i].type = ty_param(params[i].name);
        env.items[i].trait_name = params[i].trait_name;
    }
    return env;
}

static GenericEnv bind_type_args(TypeParam *params, int param_count,
                                 Type **args, int arg_count, Loc loc,
                                 const char *what) {
    GenericEnv env;
    memset(&env, 0, sizeof(env));
    if (param_count != arg_count) {
        if (param_count == 0) {
            fail_at(loc, "%s is not generic", what);
        }
        fail_at(loc, "%s expects %d type argument%s, got %d",
                what, param_count, param_count == 1 ? "" : "s", arg_count);
    }
    if (param_count == 0) return env;
    env.items = xcalloc((size_t)param_count, sizeof(GenericBinding));
    env.count = param_count;
    for (int i = 0; i < param_count; i++) {
        env.items[i].name = params[i].name;
        env.items[i].type = args[i];
        env.items[i].trait_name = params[i].trait_name;
    }
    return env;
}

static GenericEnv make_self_env(Type *self_type) {
    GenericEnv env;
    memset(&env, 0, sizeof(env));
    env.items = xcalloc(1, sizeof(GenericBinding));
    env.count = 1;
    env.items[0].name = "Self";
    env.items[0].type = self_type;
    return env;
}

static FnDecl *find_method_in_trait(TraitDecl *trait, const char *name) {
    if (!trait) return NULL;
    for (int i = 0; i < trait->method_count; i++) {
        if (strcmp(trait->methods[i].name, name) == 0) {
            return &trait->methods[i];
        }
    }
    return NULL;
}

static Var *declare_var(Checker *checker, Scope *scope, const char *name,
                        Type *type, int is_mut, Loc loc) {
    if (lookup_current_var(scope, name)) {
        fail_at(loc, "duplicate variable '%s'", name);
    }
    Var *var = xcalloc(1, sizeof(Var));
    var->name = name;
    var->type = type;
    var->is_mut = is_mut;
    var->depth = checker->depth;
    var->next = scope->vars;
    scope->vars = var;
    return var;
}

static Type *resolve_type(Checker *checker, Type *type, Loc loc) {
    if (!type) return ty_error();
    switch (type->kind) {
        case TY_PRIMITIVE:
        case TY_VOID:
        case TY_ERROR:
            return type;
        case TY_PARAM: {
            Type *bound = generic_lookup(checker->generics, type->name);
            return bound ? bound : type;
        }
        case TY_NAMED: {
            Type *bound = generic_lookup(checker->generics, type->name);
            if (bound) {
                if (type->arg_count != 0) {
                    fail_at(loc, "type parameter '%s' cannot take type arguments",
                            type->name);
                }
                return bound;
            }
            StructDecl *structure = find_struct(checker->program, type->name);
            EnumDecl *enumeration = find_enum(checker->program, type->name);
            if (!structure && !enumeration) {
                fail_at(loc, "unknown type '%s'", type->name);
            }
            int expected = structure ? structure->type_param_count
                                     : enumeration->type_param_count;
            if (expected != type->arg_count) {
                if (expected == 0) {
                    fail_at(loc, "type '%s' is not generic", type->name);
                }
                fail_at(loc, "generic type '%s' expects %d type argument%s, got %d",
                        type->name, expected, expected == 1 ? "" : "s",
                        type->arg_count);
            }
            for (int i = 0; i < type->arg_count; i++) {
                type->args[i] = resolve_type(checker, type->args[i], loc);
            }
            return type;
        }
        case TY_REFERENCE:
        case TY_POINTER:
        case TY_ARRAY:
            type->element = resolve_type(checker, type->element, loc);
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
        case TY_PARAM:
        case TY_ARRAY:
            return false;
    }
    return false;
}

static Type *substitute_type(Type *type, GenericEnv *env) {
    if (!type) return type;
    switch (type->kind) {
        case TY_PARAM: {
            Type *bound = generic_lookup(env, type->name);
            return bound ? bound : type;
        }
        case TY_NAMED: {
            if (type->arg_count == 0) {
                Type *bound = generic_lookup(env, type->name);
                if (bound) return bound;
                return type;
            }
            Type **args = xcalloc((size_t)type->arg_count, sizeof(Type *));
            for (int i = 0; i < type->arg_count; i++) {
                args[i] = substitute_type(type->args[i], env);
            }
            return ty_named_args(type->name, args, type->arg_count);
        }
        case TY_REFERENCE:
            return ty_reference(substitute_type(type->element, env), type->is_mut);
        case TY_POINTER:
            return ty_pointer(substitute_type(type->element, env), type->is_mut);
        case TY_ARRAY:
            return ty_array(substitute_type(type->element, env), type->length);
        case TY_PRIMITIVE:
        case TY_VOID:
        case TY_ERROR:
            return type;
    }
    return type;
}

static void mark_moved(Checker *checker, Expr *expr, Type *type) {
    if (!expr || is_copy_type(type)) return;
    if (expr->kind != EXPR_VAR) return;
    Var *var = lookup_var(checker->scope, expr->as.var_name);
    if (!var) return;
    int any = 0;
    int borrowed_mut = 0;
    borrow_flags(checker, var, &any, &borrowed_mut);
    if (any) {
        fail_at(expr->loc, "cannot move '%s' while it is borrowed", var->name);
    }
    var->moved = 1;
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
    GenericEnv enum_env = bind_type_args(decl->type_params, decl->type_param_count,
                                         scrutinee->args, scrutinee->arg_count,
                                         expr->as.match_expr.scrutinee->loc,
                                         "generic enum");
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
        checker->depth++;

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
                Type *payload_type = substitute_type(variant->payload[b].type,
                                                     &enum_env);
                declare_var(checker, checker->scope, name, payload_type, 0, pattern->loc);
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
        release_scope_borrows(checker, checker->depth);
        checker->depth--;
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

static bool is_mutable_place(Checker *checker, Expr *expr);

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
        case TOK_AMP: {
            Var *source = root_var(checker, expr->as.unary.operand);
            if (!source) {
                fail_at(expr->loc, "borrow requires a variable in v0.1");
            }
            int any = 0;
            int borrowed_mut = 0;
            borrow_flags(checker, source, &any, &borrowed_mut);
            if (expr->as.unary.is_mut) {
                if (any) {
                    fail_at(expr->loc,
                            "cannot borrow '%s' as mutable because it is already borrowed",
                            source->name);
                }
                if (!is_mutable_place(checker, expr->as.unary.operand)) {
                    fail_at(expr->loc, "cannot mutably borrow immutable value '%s'",
                            source->name);
                }
            } else if (borrowed_mut) {
                fail_at(expr->loc,
                        "cannot borrow '%s' as shared because it is already mutably borrowed",
                        source->name);
            }
            borrow_add(checker, source, expr->as.unary.is_mut, expr->loc);
            return ty_reference(operand, expr->as.unary.is_mut);
        }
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

    GenericEnv fn_env;
    memset(&fn_env, 0, sizeof(fn_env));
    Type **type_args = NULL;
    if (fn->type_param_count > 0) {
        if (expr->as.call.type_arg_count == 0) {
            fail_at(expr->loc,
                    "generic function '%s' requires %d type argument%s; use '%s::<...>(...)'",
                    fn->name, fn->type_param_count,
                    fn->type_param_count == 1 ? "" : "s", fn->name);
        }
        type_args = xcalloc((size_t)expr->as.call.type_arg_count,
                            sizeof(Type *));
        for (int i = 0; i < expr->as.call.type_arg_count; i++) {
            type_args[i] = resolve_type(checker, expr->as.call.type_args[i],
                                        expr->loc);
        }
        fn_env = bind_type_args(fn->type_params, fn->type_param_count,
                                type_args, expr->as.call.type_arg_count,
                                expr->loc, "generic function");
        for (int i = 0; i < fn->type_param_count; i++) {
            const char *bound = fn->type_params[i].trait_name;
            if (!bound) continue;
            if (type_args[i]->kind == TY_PARAM) {
                fail_at(expr->loc,
                        "cannot prove trait bound '%s' for type parameter '%s' in v0.1",
                        bound, type_label(type_args[i]));
            }
            if (!type_implements(checker->program, type_args[i], bound)) {
                fail_at(expr->loc, "type '%s' does not implement trait '%s'",
                        type_label(type_args[i]), bound);
            }
        }
    } else if (expr->as.call.type_arg_count > 0) {
        fail_at(expr->loc, "function '%s' is not generic", fn->name);
    }

    for (int i = 0; i < expr->as.call.count; i++) {
        Type *arg = check_expr(checker, expr->as.call.args[i]);
        Type *expected = substitute_type(fn->params[i].type, &fn_env);
        if (!is_assignable(arg, expected)) {
            fail_at(expr->as.call.args[i]->loc, "argument %d of '%s' has type mismatch",
                    i + 1, fn->name);
        }
        mark_moved(checker, expr->as.call.args[i], arg);
    }
    return substitute_type(fn->return_type, &fn_env);
}

static bool is_mutable_place(Checker *checker, Expr *expr) {
    if (!expr) return false;
    if (expr->kind == EXPR_VAR) {
        Var *var = lookup_var(checker->scope, expr->as.var_name);
        if (!var) return false;
        if (var->is_mut) return true;
        return var->type && var->type->kind == TY_REFERENCE && var->type->is_mut;
    }
    if (expr->kind == EXPR_FIELD) {
        return is_mutable_place(checker, expr->as.field.base);
    }
    return false;
}

static Type *check_method_call(Checker *checker, Expr *expr) {
    Type *actual_receiver = check_expr(checker, expr->as.method_call.base);
    Type *lookup_type = actual_receiver;
    int receiver_is_ref = 0;
    int receiver_ref_mut = 0;
    if (actual_receiver->kind == TY_REFERENCE) {
        receiver_is_ref = 1;
        receiver_ref_mut = actual_receiver->is_mut;
        lookup_type = actual_receiver->element;
    }

    FnDecl *method = NULL;
    if (lookup_type->kind == TY_PARAM) {
        GenericBinding *binding = generic_binding_lookup(checker->generics,
                                                         lookup_type->name);
        if (!binding || !binding->trait_name) {
            fail_at(expr->loc, "type parameter '%s' has no trait bound for method '%s'",
                    lookup_type->name, expr->as.method_call.method);
        }
        TraitDecl *trait = find_trait(checker->program, binding->trait_name);
        if (!trait) {
            fail_at(expr->loc, "unknown trait '%s'", binding->trait_name);
        }
        method = find_method_in_trait(trait, expr->as.method_call.method);
        if (!method) {
            fail_at(expr->loc, "trait '%s' has no method '%s'",
                    trait->name, expr->as.method_call.method);
        }
    } else if (lookup_type->kind == TY_NAMED || lookup_type->kind == TY_PRIMITIVE) {
        FnDecl *inherent_method = NULL;
        FnDecl *trait_method = NULL;
        int inherent_matches = 0;
        int trait_matches = 0;
        for (int i = 0; i < checker->program->impl_count; i++) {
            ImplDecl *candidate = &checker->program->impls[i];
            if (!type_equal(candidate->target, lookup_type)) continue;
            for (int m = 0; m < candidate->method_count; m++) {
                if (strcmp(candidate->methods[m].name,
                           expr->as.method_call.method) != 0) {
                    continue;
                }
                if (!candidate->trait_name) {
                    inherent_matches++;
                    inherent_method = &candidate->methods[m];
                } else {
                    trait_matches++;
                    trait_method = &candidate->methods[m];
                }
            }
        }
        if (inherent_matches > 0) {
            if (inherent_matches > 1) {
                fail_at(expr->loc, "ambiguous inherent method '%s' for type '%s'",
                        expr->as.method_call.method, type_label(lookup_type));
            }
            method = inherent_method;
        } else if (trait_matches > 0) {
            if (trait_matches > 1) {
                fail_at(expr->loc, "ambiguous method '%s' for type '%s'",
                        expr->as.method_call.method, type_label(lookup_type));
            }
            method = trait_method;
        } else {
            fail_at(expr->loc, "no method '%s' for type '%s'",
                    expr->as.method_call.method, type_label(lookup_type));
        }
    } else {
        fail_at(expr->loc, "method call requires a struct, enum, or primitive receiver");
    }

    if (!method || method->param_count == 0 || !method->params[0].is_self) {
        fail_at(expr->loc, "method '%s' must take self as its first parameter",
                expr->as.method_call.method);
    }

    GenericEnv self_env = make_self_env(lookup_type);
    Type *self_type = substitute_type(method->params[0].type, &self_env);
    int by_value = 0;
    if (self_type->kind == TY_REFERENCE) {
        if (!type_equal(self_type->element, lookup_type)) {
            fail_at(expr->loc, "receiver type mismatch for method '%s'",
                    expr->as.method_call.method);
        }
        if (self_type->is_mut) {
            if (receiver_is_ref) {
                if (!receiver_ref_mut) {
                    fail_at(expr->loc,
                            "method '%s' requires a mutable receiver",
                            expr->as.method_call.method);
                }
            } else if (!is_mutable_place(checker, expr->as.method_call.base)) {
                fail_at(expr->loc,
                        "method '%s' requires a mutable receiver",
                        expr->as.method_call.method);
            } else {
                Var *source = root_var(checker, expr->as.method_call.base);
                int any = 0;
                int borrowed_mut = 0;
                if (source) borrow_flags(checker, source, &any, &borrowed_mut);
                if (any) {
                    fail_at(expr->loc,
                            "cannot borrow '%s' as mutable because it is already borrowed",
                            source ? source->name : "receiver");
                }
            }
        }
    } else {
        if (!type_equal(self_type, lookup_type)) {
            fail_at(expr->loc, "receiver type mismatch for method '%s'",
                    expr->as.method_call.method);
        }
        if (receiver_is_ref) {
            fail_at(expr->loc,
                    "method '%s' takes self by value and cannot be called through a reference",
                    expr->as.method_call.method);
        }
        by_value = 1;
    }

    int expected_args = method->param_count - 1;
    if (expr->as.method_call.count != expected_args) {
        fail_at(expr->loc, "method '%s' expects %d argument%s, got %d",
                expr->as.method_call.method, expected_args,
                expected_args == 1 ? "" : "s", expr->as.method_call.count);
    }
    for (int i = 0; i < expr->as.method_call.count; i++) {
        Type *arg = check_expr(checker, expr->as.method_call.args[i]);
        Type *expected = substitute_type(method->params[i + 1].type, &self_env);
        if (!is_assignable(arg, expected)) {
            fail_at(expr->as.method_call.args[i]->loc,
                    "argument %d of method '%s' has type mismatch",
                    i + 1, expr->as.method_call.method);
        }
        mark_moved(checker, expr->as.method_call.args[i], arg);
    }
    if (by_value) {
        mark_moved(checker, expr->as.method_call.base, lookup_type);
    }
    return substitute_type(method->return_type, &self_env);
}

static Type *check_field(Checker *checker, Expr *expr) {
    Type *base = check_expr(checker, expr->as.field.base);
    if (base->kind == TY_REFERENCE) {
        base = base->element;
    }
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
    GenericEnv struct_env = bind_type_args(decl->type_params, decl->type_param_count,
                                           base->args, base->arg_count, expr->loc,
                                           "generic struct");
    return substitute_type(field->type, &struct_env);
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
    if (decl->type_param_count == 0 && expr->as.struct_lit.type_arg_count > 0) {
        fail_at(expr->loc, "struct '%s' is not generic", decl->name);
    }
    if (decl->type_param_count != expr->as.struct_lit.type_arg_count) {
        fail_at(expr->loc, "generic struct '%s' expects %d type argument%s, got %d",
                decl->name, decl->type_param_count,
                decl->type_param_count == 1 ? "" : "s",
                expr->as.struct_lit.type_arg_count);
    }
    Type **type_args = NULL;
    if (expr->as.struct_lit.type_arg_count > 0) {
        type_args = xcalloc((size_t)expr->as.struct_lit.type_arg_count, sizeof(Type *));
        for (int i = 0; i < expr->as.struct_lit.type_arg_count; i++) {
            type_args[i] = resolve_type(checker, expr->as.struct_lit.type_args[i],
                                        expr->loc);
        }
    }
    GenericEnv struct_env = bind_type_args(decl->type_params, decl->type_param_count,
                                           type_args, expr->as.struct_lit.type_arg_count,
                                           expr->loc, "generic struct");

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
        Type *field_type = substitute_type(field->type, &struct_env);
        Type *value = check_expr(checker, init->value);
        if (!is_assignable(value, field_type)) {
            fail_at(init->value->loc, "field '%s' has type mismatch", init->name);
        }
        mark_moved(checker, init->value, value);
    }
    for (int i = 0; i < decl->field_count; i++) {
        if (!seen[i]) {
            fail_at(expr->loc, "missing field '%s' in struct literal", decl->fields[i].name);
        }
    }
    return ty_named_args(decl->name, type_args, expr->as.struct_lit.type_arg_count);
}

static Type *check_enum_lit(Checker *checker, Expr *expr) {
    EnumDecl *decl = find_enum(checker->program, expr->as.enum_lit.enum_name);
    if (!decl) {
        fail_at(expr->loc, "unknown type '%s'", expr->as.enum_lit.enum_name);
    }
    if (decl->type_param_count == 0 && expr->as.enum_lit.type_arg_count > 0) {
        fail_at(expr->loc, "enum '%s' is not generic", decl->name);
    }
    if (decl->type_param_count != expr->as.enum_lit.type_arg_count) {
        fail_at(expr->loc, "generic enum '%s' expects %d type argument%s, got %d",
                decl->name, decl->type_param_count,
                decl->type_param_count == 1 ? "" : "s",
                expr->as.enum_lit.type_arg_count);
    }
    Type **type_args = NULL;
    if (expr->as.enum_lit.type_arg_count > 0) {
        type_args = xcalloc((size_t)expr->as.enum_lit.type_arg_count, sizeof(Type *));
        for (int i = 0; i < expr->as.enum_lit.type_arg_count; i++) {
            type_args[i] = resolve_type(checker, expr->as.enum_lit.type_args[i],
                                        expr->loc);
        }
    }
    GenericEnv enum_env = bind_type_args(decl->type_params, decl->type_param_count,
                                         type_args, expr->as.enum_lit.type_arg_count,
                                         expr->loc, "generic enum");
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
        Type *expected = substitute_type(variant->payload[i].type, &enum_env);
        Type *arg = check_expr(checker, expr->as.enum_lit.args[i]);
        if (!is_assignable(arg, expected)) {
            fail_at(expr->as.enum_lit.args[i]->loc,
                    "payload %d of variant '%s' has type mismatch", i + 1, variant->name);
        }
        mark_moved(checker, expr->as.enum_lit.args[i], arg);
    }
    return ty_named_args(decl->name, type_args, expr->as.enum_lit.type_arg_count);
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
            int any = 0;
            int borrowed_mut = 0;
            borrow_flags(checker, var, &any, &borrowed_mut);
            if (borrowed_mut) {
                fail_at(expr->loc, "cannot use '%s' while it is mutably borrowed",
                        expr->as.var_name);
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
        case EXPR_METHOD_CALL:
            type = check_method_call(checker, expr);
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
            Var *declared = declare_var(checker, checker->scope, stmt->as.let.name,
                                        type, stmt->as.let.is_mut, stmt->as.let.loc);
            if (type_contains_reference(type)) {
                adopt_temporary_borrows(checker, declared);
            } else {
                release_temporary_borrows(checker);
            }
            break;
        }
        case STMT_ASSIGN: {
            Var *var = lookup_var(checker->scope, stmt->as.assign.name);
            if (!var) {
                fail_at(stmt->as.assign.loc, "undefined variable '%s'", stmt->as.assign.name);
            }
            if (type_contains_reference(var->type)) {
                fail_at(stmt->as.assign.loc,
                        "assignment to a reference variable is not supported in v0.1");
            }
            int any = 0;
            int borrowed_mut = 0;
            borrow_flags(checker, var, &any, &borrowed_mut);
            if (any) {
                fail_at(stmt->as.assign.loc,
                        "cannot assign to '%s' while it is borrowed",
                        stmt->as.assign.name);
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
                if (type_contains_reference(value)) {
                    fail_at(stmt->as.ret.value->loc,
                            "cannot return a reference from a function in v0.1");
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
            release_temporary_borrows(checker);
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
            release_temporary_borrows(checker);
            check_block(checker, stmt->as.while_stmt.body);
            break;
        }
        case STMT_BLOCK:
            check_block(checker, stmt);
            break;
    }
    release_temporary_borrows(checker);
}

static void check_block(Checker *checker, Stmt *block) {
    if (!block || block->kind != STMT_BLOCK) {
        fail_at(block ? block->loc : (Loc){0, 0}, "expected a block");
    }
    Scope scope;
    memset(&scope, 0, sizeof(scope));
    scope.parent = checker->scope;
    checker->scope = &scope;
    checker->depth++;
    for (int i = 0; i < block->as.block.count; i++) {
        check_stmt(checker, block->as.block.items[i]);
    }
    release_scope_borrows(checker, checker->depth);
    checker->depth--;
    checker->scope = scope.parent;
}

static void check_function(Checker *checker, FnDecl *fn) {
    release_all_borrows(checker);
    checker->current_fn = fn;
    checker->depth = 0;
    GenericEnv env = make_param_env(fn->type_params, fn->type_param_count);
    checker->generics = &env;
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
        Type *param_type = resolve_type(checker, fn->params[i].type,
                                        fn->params[i].loc);
        declare_var(checker, checker->scope, fn->params[i].name, param_type,
                    fn->params[i].is_self ? 0 : 1,
                    fn->params[i].loc);
    }

    check_block(checker, fn->body);
    Type *return_type = resolve_type(checker, fn->return_type, fn->loc);
    if (return_type->kind != TY_VOID && !block_guarantees_return(fn->body)) {
        fail_at(fn->loc, "function '%s' must return a value on every path", fn->name);
    }
    release_all_borrows(checker);

    checker->scope = scope.parent;
    checker->generics = NULL;
    checker->current_fn = NULL;
}

static void check_method_signature(Checker *checker, FnDecl *method,
                                   Type *self_type, int is_trait) {
    if (method->type_param_count > 0) {
        fail_at(method->loc, "generic methods are not implemented in v0.1");
    }
    if (method->param_count == 0 || !method->params[0].is_self) {
        fail_at(method->loc, "method '%s' must take self as its first parameter",
                method->name);
    }
    if (is_trait && method->body) {
        fail_at(method->loc, "trait methods cannot have bodies in v0.1");
    }
    if (!is_trait && !method->body) {
        fail_at(method->loc, "impl method '%s' requires a body", method->name);
    }

    GenericEnv env = make_self_env(self_type);
    checker->generics = &env;
    for (int i = 0; i < method->param_count; i++) {
        if (method->params[i].is_self && i != 0) {
            fail_at(method->params[i].loc,
                    "self must be the first parameter of a method");
        }
        for (int j = 0; j < i; j++) {
            if (strcmp(method->params[i].name, method->params[j].name) == 0) {
                fail_at(method->params[i].loc, "duplicate parameter '%s'",
                        method->params[i].name);
            }
        }
        method->params[i].type = resolve_type(checker, method->params[i].type,
                                              method->params[i].loc);
    }
    method->return_type = resolve_type(checker, method->return_type, method->loc);
    checker->generics = NULL;
}

static void check_trait_methods(Checker *checker, TraitDecl *trait) {
    for (int i = 0; i < trait->method_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(trait->methods[i].name, trait->methods[j].name) == 0) {
                fail_at(trait->methods[i].loc, "duplicate method '%s' in trait '%s'",
                        trait->methods[i].name, trait->name);
            }
        }
        check_method_signature(checker, &trait->methods[i],
                               ty_param("Self"), 1);
    }
}

static void check_impl_methods(Checker *checker, ImplDecl *impl, TraitDecl *trait) {
    for (int i = 0; i < impl->method_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(impl->methods[i].name, impl->methods[j].name) == 0) {
                fail_at(impl->methods[i].loc, "duplicate method '%s' in impl",
                        impl->methods[i].name);
            }
        }
        FnDecl *trait_method = find_method_in_trait(trait, impl->methods[i].name);
        if (!trait_method) {
            fail_at(impl->methods[i].loc,
                    "trait '%s' has no method '%s'",
                    trait->name, impl->methods[i].name);
        }
        check_method_signature(checker, &impl->methods[i], impl->target, 0);
        if (impl->methods[i].param_count != trait_method->param_count) {
            fail_at(impl->methods[i].loc,
                    "method '%s' does not match trait '%s' parameter count",
                    impl->methods[i].name, trait->name);
        }
        GenericEnv trait_env = make_self_env(impl->target);
        for (int p = 0; p < trait_method->param_count; p++) {
            Type *expected = substitute_type(trait_method->params[p].type,
                                             &trait_env);
            if (!type_equal(impl->methods[i].params[p].type, expected)) {
                fail_at(impl->methods[i].params[p].loc,
                        "method '%s' parameter %d does not match trait '%s'",
                        impl->methods[i].name, p + 1, trait->name);
            }
        }
        Type *expected_return = substitute_type(trait_method->return_type,
                                                &trait_env);
        if (!type_equal(impl->methods[i].return_type, expected_return)) {
            fail_at(impl->methods[i].loc,
                    "method '%s' return type does not match trait '%s'",
                    impl->methods[i].name, trait->name);
        }
    }

    for (int i = 0; i < trait->method_count; i++) {
        int found = 0;
        for (int j = 0; j < impl->method_count; j++) {
            if (strcmp(trait->methods[i].name, impl->methods[j].name) == 0) {
                found = 1;
                break;
            }
        }
        if (!found) {
            fail_at(impl->loc, "impl of trait '%s' is missing method '%s'",
                    trait->name, trait->methods[i].name);
        }
    }
}

static void check_inherent_impl_methods(Checker *checker, ImplDecl *impl) {
    for (int i = 0; i < impl->method_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(impl->methods[i].name, impl->methods[j].name) == 0) {
                fail_at(impl->methods[i].loc, "duplicate method '%s' in inherent impl",
                        impl->methods[i].name);
            }
        }
        check_method_signature(checker, &impl->methods[i], impl->target, 0);
    }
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
        validate_type_params(checker, decl->type_params, decl->type_param_count, false);
        GenericEnv env = make_param_env(decl->type_params, decl->type_param_count);
        checker->generics = &env;
        for (int j = 0; j < decl->field_count; j++) {
            for (int k = 0; k < j; k++) {
                if (strcmp(decl->fields[j].name, decl->fields[k].name) == 0) {
                    fail_at(decl->fields[j].loc, "duplicate field '%s'", decl->fields[j].name);
                }
            }
            decl->fields[j].type = resolve_type(checker, decl->fields[j].type,
                                                decl->fields[j].loc);
            if (type_contains_reference(decl->fields[j].type)) {
                fail_at(decl->fields[j].loc,
                        "reference fields are not supported in v0.1");
            }
        }
        checker->generics = NULL;
    }

    for (int i = 0; i < program->enum_count; i++) {
        EnumDecl *decl = &program->enums[i];
        validate_type_params(checker, decl->type_params, decl->type_param_count, false);
        GenericEnv env = make_param_env(decl->type_params, decl->type_param_count);
        checker->generics = &env;
        for (int j = 0; j < decl->variant_count; j++) {
            for (int k = 0; k < j; k++) {
                if (strcmp(decl->variants[j].name, decl->variants[k].name) == 0) {
                    fail_at(decl->variants[j].loc, "duplicate variant '%s'",
                            decl->variants[j].name);
                }
            }
            for (int p = 0; p < decl->variants[j].payload_count; p++) {
                decl->variants[j].payload[p].type =
                    resolve_type(checker, decl->variants[j].payload[p].type,
                                 decl->variants[j].payload[p].loc);
                if (type_contains_reference(decl->variants[j].payload[p].type)) {
                    fail_at(decl->variants[j].payload[p].loc,
                            "reference payloads are not supported in v0.1");
                }
            }
        }
        checker->generics = NULL;
    }

    for (int i = 0; i < program->function_count; i++) {
        FnDecl *fn = &program->functions[i];
        validate_type_params(checker, fn->type_params, fn->type_param_count, true);
        GenericEnv env = make_param_env(fn->type_params, fn->type_param_count);
        checker->generics = &env;
        for (int p = 0; p < fn->param_count; p++) {
            if (fn->params[p].is_self) {
                fail_at(fn->params[p].loc,
                        "self parameter is only allowed in trait and impl methods");
            }
            fn->params[p].type = resolve_type(checker, fn->params[p].type,
                                              fn->params[p].loc);
        }
        fn->return_type = resolve_type(checker, fn->return_type, fn->loc);
        checker->generics = NULL;
    }

    for (int i = 0; i < program->trait_count; i++) {
        for (int j = 0; j < i; j++) {
            if (strcmp(program->traits[i].name, program->traits[j].name) == 0) {
                fail_at(program->traits[i].loc, "duplicate trait '%s'",
                        program->traits[i].name);
            }
        }
        check_trait_methods(checker, &program->traits[i]);
    }

    for (int i = 0; i < program->impl_count; i++) {
        ImplDecl *impl = &program->impls[i];
        TraitDecl *trait = NULL;
        if (impl->trait_name) {
            trait = find_trait(program, impl->trait_name);
            if (!trait) {
                fail_at(impl->loc, "unknown trait '%s'", impl->trait_name);
            }
        }
        impl->target = resolve_type(checker, impl->target, impl->loc);
        if (impl->target->kind == TY_PARAM) {
            fail_at(impl->loc, "impl target cannot be a bare type parameter");
        }
        for (int j = 0; j < i; j++) {
            ImplDecl *previous = &program->impls[j];
            if (impl->trait_name && previous->trait_name &&
                strcmp(previous->trait_name, impl->trait_name) == 0 &&
                type_equal(previous->target, impl->target)) {
                fail_at(impl->loc, "duplicate impl of trait '%s' for '%s'",
                        impl->trait_name, type_label(impl->target));
            }
            if (!impl->trait_name && !previous->trait_name &&
                type_equal(previous->target, impl->target)) {
                fail_at(impl->loc, "duplicate inherent impl for '%s'",
                        type_label(impl->target));
            }
        }
        if (trait) {
            check_impl_methods(checker, impl, trait);
        } else {
            check_inherent_impl_methods(checker, impl);
        }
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
    for (int i = 0; i < program->impl_count; i++) {
        ImplDecl *impl = &program->impls[i];
        for (int m = 0; m < impl->method_count; m++) {
            check_function(&checker, &impl->methods[m]);
        }
    }
}
