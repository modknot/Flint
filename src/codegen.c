/*
 * C backend for the Flint core subset.
 *
 * This is the first code-generation step toward self-hosting. It deliberately
 * emits portable C instead of machine code so the same backend can be used on
 * Windows, Linux, and macOS. The host C compiler turns the generated C into a
 * native executable.
 *
 * Supported now:
 *   - primitive integers, bool, void
 *   - functions and calls
 *   - let, assignment, return, if/else, while, blocks
 *   - arithmetic, comparison, and logical operators
 *   - non-generic structs, struct literals, and field access
 *   - references and raw pointers, including dereference and address-of
 *
 * Not supported yet:
 *   - arrays, strings, enums, match, generics, traits, and methods
 *
 * Unsupported constructs fail with a diagnostic instead of producing invalid C.
 */

#include "flintc.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    FILE *out;
    Program *program;
    int in_main;
} Codegen;

static const char *c_name(const char *name) {
    size_t length = strlen(name);
    char *result = xmalloc(length + 4);
    memcpy(result, "fl_", 3);
    memcpy(result + 3, name, length + 1);
    return result;
}

static void emit_type(Codegen *codegen, Type *type, Loc loc) {
    if (!type) {
        fail_at(loc, "internal error: missing type in C backend");
    }
    switch (type->kind) {
        case TY_PRIMITIVE:
            if (strcmp(type->name, "i8") == 0) {
                fputs("int8_t", codegen->out);
            } else if (strcmp(type->name, "i16") == 0) {
                fputs("int16_t", codegen->out);
            } else if (strcmp(type->name, "i32") == 0) {
                fputs("int32_t", codegen->out);
            } else if (strcmp(type->name, "i64") == 0) {
                fputs("int64_t", codegen->out);
            } else if (strcmp(type->name, "u8") == 0) {
                fputs("uint8_t", codegen->out);
            } else if (strcmp(type->name, "u16") == 0) {
                fputs("uint16_t", codegen->out);
            } else if (strcmp(type->name, "u32") == 0) {
                fputs("uint32_t", codegen->out);
            } else if (strcmp(type->name, "u64") == 0) {
                fputs("uint64_t", codegen->out);
            } else if (strcmp(type->name, "bool") == 0) {
                fputs("bool", codegen->out);
            } else if (strcmp(type->name, "void") == 0) {
                fputs("void", codegen->out);
            } else {
                fail_at(loc, "C backend does not know primitive type '%s'", type->name);
            }
            break;
        case TY_NAMED:
            if (type->arg_count > 0) {
                fail_at(loc, "C backend does not support generic types yet");
            }
            fputs(c_name(type->name), codegen->out);
            break;
        case TY_REFERENCE:
        case TY_POINTER:
            emit_type(codegen, type->element, loc);
            fputc('*', codegen->out);
            break;
        case TY_ARRAY:
            fail_at(loc, "C backend does not support arrays yet");
            break;
        case TY_PARAM:
            fail_at(loc, "C backend does not support type parameters yet");
            break;
        case TY_VOID:
            fputs("void", codegen->out);
            break;
        case TY_ERROR:
            fail_at(loc, "C backend cannot emit an error type");
            break;
    }
}

static StructDecl *find_struct_decl(Program *program, const char *name) {
    for (int i = 0; i < program->struct_count; i++) {
        if (strcmp(program->structs[i].name, name) == 0) {
            return &program->structs[i];
        }
    }
    return NULL;
}

static void emit_struct_definition(Codegen *codegen, StructDecl *decl,
                                   int *states, int index) {
    if (states[index] == 2) return;
    if (states[index] == 1) {
        fail_at(decl->loc, "struct '%s' contains itself by value", decl->name);
    }
    if (decl->type_param_count > 0) {
        fail_at(decl->loc, "C backend does not support generic structs yet");
    }
    states[index] = 1;

    for (int i = 0; i < decl->field_count; i++) {
        Type *field_type = decl->fields[i].type;
        if (field_type->kind == TY_NAMED) {
            StructDecl *dependency = find_struct_decl(codegen->program, field_type->name);
            if (dependency) {
                int dependency_index = (int)(dependency - codegen->program->structs);
                emit_struct_definition(codegen, dependency, states, dependency_index);
            }
        }
    }

    const char *name = c_name(decl->name);
    fprintf(codegen->out, "struct %s {\n", name);
    if (decl->field_count == 0) {
        fputs("    char fl_empty;\n", codegen->out);
    }
    for (int i = 0; i < decl->field_count; i++) {
        fputs("    ", codegen->out);
        emit_type(codegen, decl->fields[i].type, decl->fields[i].loc);
        fprintf(codegen->out, " %s;\n", c_name(decl->fields[i].name));
    }
    fputs("};\n\n", codegen->out);
    states[index] = 2;
}

static void emit_structs(Codegen *codegen) {
    for (int i = 0; i < codegen->program->struct_count; i++) {
        fprintf(codegen->out, "typedef struct %s %s;\n",
                c_name(codegen->program->structs[i].name),
                c_name(codegen->program->structs[i].name));
    }
    if (codegen->program->struct_count > 0) fputc('\n', codegen->out);

    int *states = xcalloc((size_t)codegen->program->struct_count, sizeof(int));
    for (int i = 0; i < codegen->program->struct_count; i++) {
        emit_struct_definition(codegen, &codegen->program->structs[i], states, i);
    }
}

static FnDecl *find_function_decl(Program *program, const char *name) {
    for (int i = 0; i < program->function_count; i++) {
        if (strcmp(program->functions[i].name, name) == 0) {
            return &program->functions[i];
        }
    }
    return NULL;
}

static void emit_function_signature(Codegen *codegen, FnDecl *fn) {
    if (fn->type_param_count > 0) {
        fail_at(fn->loc, "C backend does not support generic functions yet");
    }

    int is_main = strcmp(fn->name, "main") == 0;
    if (is_main) {
        if (fn->param_count != 0) {
            fail_at(fn->loc, "C backend requires fn main() to have no parameters");
        }
        if (!is_integer_type(fn->return_type) && fn->return_type->kind != TY_VOID) {
            fail_at(fn->loc, "C backend requires fn main() to return an integer or void");
        }
        fputs("int main(void)", codegen->out);
        return;
    }

    fputs("static ", codegen->out);
    emit_type(codegen, fn->return_type, fn->loc);
    fprintf(codegen->out, " %s(", c_name(fn->name));
    if (fn->param_count == 0) {
        fputs("void", codegen->out);
    }
    for (int i = 0; i < fn->param_count; i++) {
        if (i > 0) fputs(", ", codegen->out);
        emit_type(codegen, fn->params[i].type, fn->params[i].loc);
        fprintf(codegen->out, " %s", c_name(fn->params[i].name));
    }
    fputc(')', codegen->out);
}

static void emit_expr(Codegen *codegen, Expr *expr);

static void emit_block_contents(Codegen *codegen, Stmt *block);

static void emit_stmt(Codegen *codegen, Stmt *stmt) {
    switch (stmt->kind) {
        case STMT_LET:
            emit_type(codegen, stmt->as.let.type, stmt->as.let.loc);
            fprintf(codegen->out, " %s = ", c_name(stmt->as.let.name));
            emit_expr(codegen, stmt->as.let.init);
            fputs(";\n", codegen->out);
            break;
        case STMT_ASSIGN:
            fprintf(codegen->out, "%s = ", c_name(stmt->as.assign.name));
            emit_expr(codegen, stmt->as.assign.value);
            fputs(";\n", codegen->out);
            break;
        case STMT_RETURN:
            fputs("return", codegen->out);
            if (stmt->as.ret.value) {
                if (codegen->in_main) {
                    fputs(" (int)(", codegen->out);
                    emit_expr(codegen, stmt->as.ret.value);
                    fputc(')', codegen->out);
                } else {
                    fputc(' ', codegen->out);
                    emit_expr(codegen, stmt->as.ret.value);
                }
            }
            fputs(";\n", codegen->out);
            break;
        case STMT_EXPR:
            emit_expr(codegen, stmt->as.expr);
            fputs(";\n", codegen->out);
            break;
        case STMT_IF:
            fputs("if (", codegen->out);
            emit_expr(codegen, stmt->as.if_stmt.condition);
            fputs(") ", codegen->out);
            emit_stmt(codegen, stmt->as.if_stmt.then_block);
            if (stmt->as.if_stmt.else_stmt) {
                fputs(" else ", codegen->out);
                emit_stmt(codegen, stmt->as.if_stmt.else_stmt);
            }
            fputc('\n', codegen->out);
            break;
        case STMT_WHILE:
            fputs("while (", codegen->out);
            emit_expr(codegen, stmt->as.while_stmt.condition);
            fputs(") ", codegen->out);
            emit_stmt(codegen, stmt->as.while_stmt.body);
            fputc('\n', codegen->out);
            break;
        case STMT_BLOCK:
            fputs("{\n", codegen->out);
            emit_block_contents(codegen, stmt);
            fputs("}\n", codegen->out);
            break;
    }
}

static void emit_block_contents(Codegen *codegen, Stmt *block) {
    for (int i = 0; i < block->as.block.count; i++) {
        emit_stmt(codegen, block->as.block.items[i]);
    }
}

static void emit_expr(Codegen *codegen, Expr *expr) {
    switch (expr->kind) {
        case EXPR_INT:
            fputc('(', codegen->out);
            emit_type(codegen, expr->type, expr->loc);
            fprintf(codegen->out, ")%lldLL", expr->as.integer);
            break;
        case EXPR_BOOL:
            fputs(expr->as.boolean ? "true" : "false", codegen->out);
            break;
        case EXPR_VAR:
            fputs(c_name(expr->as.var_name), codegen->out);
            break;
        case EXPR_BINARY:
            fputc('(', codegen->out);
            emit_expr(codegen, expr->as.binary.left);
            fputc(' ', codegen->out);
            switch (expr->as.binary.op) {
                case TOK_PLUS: fputc('+', codegen->out); break;
                case TOK_MINUS: fputc('-', codegen->out); break;
                case TOK_STAR: fputc('*', codegen->out); break;
                case TOK_SLASH: fputc('/', codegen->out); break;
                case TOK_PERCENT: fputc('%', codegen->out); break;
                case TOK_EQEQ: fputs("==", codegen->out); break;
                case TOK_NE: fputs("!=", codegen->out); break;
                case TOK_LT: fputc('<', codegen->out); break;
                case TOK_LE: fputs("<=", codegen->out); break;
                case TOK_GT: fputc('>', codegen->out); break;
                case TOK_GE: fputs(">=", codegen->out); break;
                case TOK_ANDAND: fputs("&&", codegen->out); break;
                case TOK_OROR: fputs("||", codegen->out); break;
                default:
                    fail_at(expr->loc, "C backend does not support this binary operator");
            }
            fputc(' ', codegen->out);
            emit_expr(codegen, expr->as.binary.right);
            fputc(')', codegen->out);
            break;
        case EXPR_UNARY:
            fputc('(', codegen->out);
            switch (expr->as.unary.op) {
                case TOK_MINUS: fputc('-', codegen->out); break;
                case TOK_BANG: fputc('!', codegen->out); break;
                case TOK_STAR: fputc('*', codegen->out); break;
                case TOK_AMP: fputc('&', codegen->out); break;
                default:
                    fail_at(expr->loc, "C backend does not support this unary operator");
            }
            emit_expr(codegen, expr->as.unary.operand);
            fputc(')', codegen->out);
            break;
        case EXPR_CALL:
            if (expr->as.call.type_arg_count > 0) {
                fail_at(expr->loc, "C backend does not support generic calls yet");
            }
            fprintf(codegen->out, "%s(", c_name(expr->as.call.name));
            for (int i = 0; i < expr->as.call.count; i++) {
                if (i > 0) fputs(", ", codegen->out);
                emit_expr(codegen, expr->as.call.args[i]);
            }
            fputc(')', codegen->out);
            break;
        case EXPR_METHOD_CALL:
            fail_at(expr->loc, "C backend does not support methods or traits yet");
            break;
        case EXPR_FIELD: {
            Type *base_type = expr->as.field.base->type;
            fputc('(', codegen->out);
            emit_expr(codegen, expr->as.field.base);
            fputc(')', codegen->out);
            if (base_type->kind == TY_REFERENCE || base_type->kind == TY_POINTER) {
                fputs("->", codegen->out);
            } else {
                fputc('.', codegen->out);
            }
            fputs(c_name(expr->as.field.field), codegen->out);
            break;
        }
        case EXPR_INDEX:
            fail_at(expr->loc, "C backend does not support array indexing yet");
            break;
        case EXPR_STRUCT_LIT: {
            fputc('(', codegen->out);
            emit_type(codegen, expr->type, expr->loc);
            fputs("){", codegen->out);
            if (expr->as.struct_lit.count == 0) {
                fputc('0', codegen->out);
            }
            for (int i = 0; i < expr->as.struct_lit.count; i++) {
                if (i > 0) fputs(", ", codegen->out);
                fprintf(codegen->out, ".%s = ",
                        c_name(expr->as.struct_lit.fields[i].name));
                emit_expr(codegen, expr->as.struct_lit.fields[i].value);
            }
            fputc('}', codegen->out);
            break;
        }
        case EXPR_ENUM_LIT:
            fail_at(expr->loc, "C backend does not support enums yet");
            break;
        case EXPR_MATCH:
            fail_at(expr->loc, "C backend does not support match yet");
            break;
    }
}

static void emit_function_definition(Codegen *codegen, FnDecl *fn) {
    emit_function_signature(codegen, fn);
    fputs(" {\n", codegen->out);
    codegen->in_main = strcmp(fn->name, "main") == 0;
    emit_block_contents(codegen, fn->body);
    if (codegen->in_main) {
        fputs("    return 0;\n", codegen->out);
    }
    fputs("}\n\n", codegen->out);
    codegen->in_main = 0;
}

static void reject_unsupported_declarations(Program *program) {
    if (program->trait_count > 0) {
        fail_at(program->traits[0].loc, "C backend does not support traits yet");
    }
    if (program->impl_count > 0) {
        fail_at(program->impls[0].loc, "C backend does not support impl blocks yet");
    }
    for (int i = 0; i < program->enum_count; i++) {
        fail_at(program->enums[i].loc, "C backend does not support enums yet");
    }
    for (int i = 0; i < program->struct_count; i++) {
        if (program->structs[i].type_param_count > 0) {
            fail_at(program->structs[i].loc,
                    "C backend does not support generic structs yet");
        }
    }
    for (int i = 0; i < program->function_count; i++) {
        if (program->functions[i].type_param_count > 0) {
            fail_at(program->functions[i].loc,
                    "C backend does not support generic functions yet");
        }
    }
    if (!find_function_decl(program, "main")) {
        fail_at((Loc){1, 1}, "C backend requires a fn main");
    }
}

void emit_c_file(Program *program, const char *path) {
    reject_unsupported_declarations(program);

    FILE *out = fopen(path, "wb");
    if (!out) {
        fail_at((Loc){1, 1}, "cannot create C output '%s'", path);
    }

    Codegen codegen;
    codegen.out = out;
    codegen.program = program;
    codegen.in_main = 0;

    fputs("#include <stdint.h>\n", out);
    fputs("#include <stdbool.h>\n\n", out);
    fputs("/* Generated by flintc. Do not edit. */\n\n", out);

    emit_structs(&codegen);

    for (int i = 0; i < program->function_count; i++) {
        emit_function_signature(&codegen, &program->functions[i]);
        fputs(";\n", out);
    }
    fputc('\n', out);

    for (int i = 0; i < program->function_count; i++) {
        emit_function_definition(&codegen, &program->functions[i]);
    }

    if (fclose(out) != 0) {
        fail_at((Loc){1, 1}, "cannot finish C output '%s'", path);
    }
}
