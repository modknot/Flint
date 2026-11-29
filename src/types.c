#include "flintc.h"

#include <string.h>

Type *ty_new(TypeKind kind) {
    Type *type = xcalloc(1, sizeof(Type));
    type->kind = kind;
    return type;
}

Type *ty_primitive(const char *name) {
    Type *type = ty_new(TY_PRIMITIVE);
    type->name = name;
    return type;
}

Type *ty_named(const char *name) {
    Type *type = ty_new(TY_NAMED);
    type->name = name;
    return type;
}

Type *ty_reference(Type *element, int is_mut) {
    Type *type = ty_new(TY_REFERENCE);
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

Type *ty_pointer(Type *element, int is_mut) {
    Type *type = ty_new(TY_POINTER);
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

Type *ty_array(Type *element, long long length) {
    Type *type = ty_new(TY_ARRAY);
    type->element = element;
    type->length = length;
    return type;
}

Type *ty_void(void) {
    return ty_new(TY_VOID);
}

Type *ty_error(void) {
    return ty_new(TY_ERROR);
}

bool is_primitive_name(const char *name) {
    static const char *names[] = {
        "i8", "i16", "i32", "i64",
        "u8", "u16", "u32", "u64",
        "bool", "void"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strcmp(name, names[i]) == 0) return true;
    }
    return false;
}

bool is_integer_type(Type *type) {
    if (!type || type->kind != TY_PRIMITIVE) return false;
    return strcmp(type->name, "i8") == 0 || strcmp(type->name, "i16") == 0 ||
           strcmp(type->name, "i32") == 0 || strcmp(type->name, "i64") == 0 ||
           strcmp(type->name, "u8") == 0 || strcmp(type->name, "u16") == 0 ||
           strcmp(type->name, "u32") == 0 || strcmp(type->name, "u64") == 0;
}

bool is_bool_type(Type *type) {
    return type && type->kind == TY_PRIMITIVE && strcmp(type->name, "bool") == 0;
}

bool type_equal(Type *a, Type *b) {
    if (!a || !b) return false;
    if (a->kind == TY_ERROR || b->kind == TY_ERROR) return true;
    if (a->kind != b->kind) return false;
    switch (a->kind) {
        case TY_PRIMITIVE:
        case TY_NAMED:
            return strcmp(a->name, b->name) == 0;
        case TY_REFERENCE:
        case TY_POINTER:
            return a->is_mut == b->is_mut && type_equal(a->element, b->element);
        case TY_ARRAY:
            return a->length == b->length && type_equal(a->element, b->element);
        case TY_VOID:
        case TY_ERROR:
            return true;
    }
    return false;
}

const char *type_label(Type *type) {
    if (!type) return "<null>";
    switch (type->kind) {
        case TY_PRIMITIVE:
        case TY_NAMED:
            return type->name;
        case TY_REFERENCE:
            return type->is_mut ? "&mut T" : "&T";
        case TY_POINTER:
            return type->is_mut ? "*mut T" : "*T";
        case TY_ARRAY:
            return "[T; N]";
        case TY_VOID:
            return "void";
        case TY_ERROR:
            return "<error>";
    }
    return "<type>";
}
