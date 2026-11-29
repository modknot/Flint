#include "flintc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

const char *g_file = "<input>";
int g_had_error = 0;

void fail_at(Loc loc, const char *fmt, ...) {
    va_list args;
    fprintf(stderr, "%s:%d:%d: error: ", g_file, loc.line, loc.column);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    g_had_error = 1;
    exit(1);
}
