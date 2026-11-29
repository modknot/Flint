#include "flintc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *xmalloc(size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) {
        fprintf(stderr, "flintc: out of memory\n");
        exit(1);
    }
    return p;
}

void *xcalloc(size_t count, size_t size) {
    void *p = calloc(count ? count : 1, size ? size : 1);
    if (!p) {
        fprintf(stderr, "flintc: out of memory\n");
        exit(1);
    }
    return p;
}

void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size ? size : 1);
    if (!p) {
        fprintf(stderr, "flintc: out of memory\n");
        exit(1);
    }
    return p;
}

char *xstrndup(const char *s, size_t length) {
    char *out = xmalloc(length + 1);
    memcpy(out, s, length);
    out[length] = '\0';
    return out;
}
