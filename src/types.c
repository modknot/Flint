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

Type *ty_named_args(const char *name, Type **args, int arg_count) {
    Type *type = ty_new(TY_NAMED);
    type->name = name;
    type->args = args;
    type->arg_count = arg_count;
    return type;
}

Type *ty_param(const char *name) {
    Type *type = ty_new(TY_PARAM);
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
        case TY_PARAM:
            return strcmp(a->name, b->name) == 0;
        case TY_NAMED:
            if (strcmp(a->name, b->name) != 0) return false;
            if (a->arg_count != b->arg_count) return false;
            for (int i = 0; i < a->arg_count; i++) {
                if (!type_equal(a->args[i], b->args[i])) return false;
            }
            return true;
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

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} LabelBuffer;

static void label_reserve(LabelBuffer *buffer, size_t extra) {
    if (buffer->length + extra + 1 <= buffer->capacity) return;
    size_t needed = buffer->length + extra + 1;
    size_t capacity = buffer->capacity ? buffer->capacity : 32;
    while (capacity < needed) capacity *= 2;
    buffer->data = xrealloc(buffer->data, capacity);
    buffer->capacity = capacity;
}

static void label_append(LabelBuffer *buffer, const char *text) {
    size_t length = strlen(text);
    label_reserve(buffer, length);
    memcpy(buffer->data + buffer->length, text, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
}

static void label_type(LabelBuffer *buffer, Type *type) {
    if (!type) {
        label_append(buffer, "<null>");
        return;
    }
    switch (type->kind) {
        case TY_PRIMITIVE:
        case TY_PARAM:
            label_append(buffer, type->name);
            break;
        case TY_NAMED:
            label_append(buffer, type->name);
            if (type->arg_count > 0) {
                label_append(buffer, "<");
                for (int i = 0; i < type->arg_count; i++) {
                    if (i > 0) label_append(buffer, ", ");
                    label_type(buffer, type->args[i]);
                }
                label_append(buffer, ">");
            }
            break;
        case TY_REFERENCE:
            label_append(buffer, "&");
            if (type->is_mut) label_append(buffer, "mut ");
            label_type(buffer, type->element);
            break;
        case TY_POINTER:
            label_append(buffer, "*");
            if (type->is_mut) label_append(buffer, "mut ");
            label_type(buffer, type->element);
            break;
        case TY_ARRAY:
            label_append(buffer, "[");
            label_type(buffer, type->element);
            label_append(buffer, "; N]");
            break;
        case TY_VOID:
            label_append(buffer, "void");
            break;
        case TY_ERROR:
            label_append(buffer, "<error>");
            break;
    }
}

const char *type_label(Type *type) {
    if (!type) return "<null>";
    LabelBuffer buffer;
    memset(&buffer, 0, sizeof(buffer));
    label_type(&buffer, type);
    if (!buffer.data) return "";
    return buffer.data;
}
