#include "flintc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        g_file = path;
        fail_at((Loc){1, 1}, "cannot open '%s'", path);
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        g_file = path;
        fail_at((Loc){1, 1}, "cannot read '%s'", path);
    }
    long length = ftell(file);
    if (length < 0) {
        fclose(file);
        g_file = path;
        fail_at((Loc){1, 1}, "cannot read '%s'", path);
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        g_file = path;
        fail_at((Loc){1, 1}, "cannot read '%s'", path);
    }
    char *source = xmalloc((size_t)length + 1);
    size_t read = fread(source, 1, (size_t)length, file);
    fclose(file);
    source[read] = '\0';
    return source;
}

static int usage(void) {
    fprintf(stderr,
            "usage: flintc --check <file.fl>\n"
            "       flintc --emit-c <file.fl> <output.c>\n");
    return 2;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("flintc 0.1 (language front end)\n");
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--check") == 0) {
        const char *path = argv[2];
        g_file = path;
        char *source = read_file(path);
        Program *program = parse_program(source, path);
        check_program(program);
        printf("ok\n");
        return g_had_error ? 1 : 0;
    }
    if (argc == 4 && strcmp(argv[1], "--emit-c") == 0) {
        const char *path = argv[2];
        g_file = path;
        char *source = read_file(path);
        Program *program = parse_program(source, path);
        check_program(program);
        emit_c_file(program, argv[3]);
        printf("[flintc] wrote %s\n", argv[3]);
        return g_had_error ? 1 : 0;
    }
    return usage();
}
