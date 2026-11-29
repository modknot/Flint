/*
 * flintc0: C seed compiler for Flint.
 *
 * This is stage 0 of the C-style bootstrap. It is deliberately small:
 *
 *   fn main() -> i64 {
 *       return <integer>;
 *   }
 *
 * The generated output is a PE32+ executable for x86-64 Windows. It imports
 * ExitProcess from KERNEL32.dll and exits with the returned integer.
 *
 * Build with any C11 compiler, for example:
 *   gcc -std=c11 -O2 -Wall -Wextra -o build/flintc0.exe bootstrap/flintc0.c
 */

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PE_FILE_SIZE 0x400u
#define PE_HEADERS_SIZE 0x200u
#define PE_SECTION_RVA 0x1000u
#define PE_SECTION_RAW 0x200u

#define PE_COFF_OFF 0x44u
#define PE_OPT_OFF 0x58u
#define PE_SECTION_OFF 0x148u

#define PE_CODE_OFF 0x200u
#define PE_IMPORT_DESC_OFF 0x240u
#define PE_ILT_OFF 0x260u
#define PE_IAT_OFF 0x270u
#define PE_HINT_OFF 0x280u
#define PE_DLL_OFF 0x290u

typedef struct {
    const char *begin;
    const char *p;
    const char *end;
} Parser;

static void put16(uint8_t *image, size_t offset, uint16_t value) {
    image[offset + 0] = (uint8_t)(value & 0xFFu);
    image[offset + 1] = (uint8_t)((value >> 8) & 0xFFu);
}

static void put32(uint8_t *image, size_t offset, uint32_t value) {
    image[offset + 0] = (uint8_t)(value & 0xFFu);
    image[offset + 1] = (uint8_t)((value >> 8) & 0xFFu);
    image[offset + 2] = (uint8_t)((value >> 16) & 0xFFu);
    image[offset + 3] = (uint8_t)((value >> 24) & 0xFFu);
}

static void put64(uint8_t *image, size_t offset, uint64_t value) {
    put32(image, offset, (uint32_t)(value & 0xFFFFFFFFu));
    put32(image, offset + 4, (uint32_t)(value >> 32));
}

static uint32_t section_rva(size_t file_offset) {
    return PE_SECTION_RVA + (uint32_t)(file_offset - PE_SECTION_RAW);
}

static void fail(Parser *parser, const char *message) {
    size_t line = 1;
    size_t column = 1;
    const char *it = parser->begin;
    while (it < parser->p && *it) {
        if (*it == '\n') {
            line++;
            column = 1;
        } else {
            column++;
        }
        it++;
    }
    fprintf(stderr, "flintc0: %s at line %zu, column %zu\n", message, line, column);
    exit(1);
}

static void skip_space(Parser *parser) {
    while (parser->p < parser->end) {
        char c = *parser->p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            parser->p++;
            continue;
        }
        if (c == '/' && parser->p + 1 < parser->end && parser->p[1] == '/') {
            parser->p += 2;
            while (parser->p < parser->end && *parser->p != '\n') parser->p++;
            continue;
        }
        if (c == '/' && parser->p + 1 < parser->end && parser->p[1] == '*') {
            parser->p += 2;
            while (parser->p + 1 < parser->end && !(parser->p[0] == '*' && parser->p[1] == '/')) {
                parser->p++;
            }
            if (parser->p + 1 >= parser->end) fail(parser, "unterminated block comment");
            parser->p += 2;
            continue;
        }
        break;
    }
}

static int is_word_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static void expect_word(Parser *parser, const char *word) {
    skip_space(parser);
    size_t length = strlen(word);
    if ((size_t)(parser->end - parser->p) < length) {
        fail(parser, "unexpected end of input");
    }
    if (memcmp(parser->p, word, length) != 0) {
        fail(parser, "expected keyword or identifier");
    }
    if (parser->p + length < parser->end && is_word_char(parser->p[length])) {
        fail(parser, "identifier is longer than expected");
    }
    parser->p += length;
}

static void expect_char(Parser *parser, char expected) {
    skip_space(parser);
    if (parser->p >= parser->end || *parser->p != expected) {
        fail(parser, "expected punctuation");
    }
    parser->p++;
}

static uint32_t parse_u32(Parser *parser) {
    skip_space(parser);
    if (parser->p >= parser->end || !isdigit((unsigned char)*parser->p)) {
        fail(parser, "expected integer literal");
    }
    errno = 0;
    char *number_end = NULL;
    unsigned long long value = strtoull(parser->p, &number_end, 10);
    if (errno == ERANGE || number_end == parser->p) {
        fail(parser, "integer literal is out of range");
    }
    if (number_end > parser->end) {
        fail(parser, "integer literal extends past end of input");
    }
    if (value > 0xFFFFFFFFull) {
        fail(parser, "integer literal does not fit in 32 bits");
    }
    parser->p = number_end;
    return (uint32_t)value;
}

static uint32_t parse_program(Parser *parser) {
    expect_word(parser, "fn");
    expect_word(parser, "main");
    expect_char(parser, '(');
    expect_char(parser, ')');
    expect_char(parser, '-');
    expect_char(parser, '>');
    expect_word(parser, "i64");
    expect_char(parser, '{');
    expect_word(parser, "return");
    uint32_t value = parse_u32(parser);
    expect_char(parser, ';');
    expect_char(parser, '}');
    skip_space(parser);
    if (parser->p != parser->end) {
        fail(parser, "trailing input after function body");
    }
    return value;
}

static void build_pe(uint32_t exit_code, uint8_t *image) {
    memset(image, 0, PE_FILE_SIZE);

    /* DOS header. */
    image[0] = 'M';
    image[1] = 'Z';
    put32(image, 0x3C, 0x40);

    /* PE signature and COFF header. */
    memcpy(image + 0x40, "PE\0\0", 4);
    put16(image, PE_COFF_OFF + 0, 0x8664);  /* IMAGE_FILE_MACHINE_AMD64 */
    put16(image, PE_COFF_OFF + 2, 1);       /* NumberOfSections */
    put32(image, PE_COFF_OFF + 4, 0);       /* TimeDateStamp */
    put32(image, PE_COFF_OFF + 8, 0);       /* PointerToSymbolTable */
    put32(image, PE_COFF_OFF + 12, 0);      /* NumberOfSymbols */
    put16(image, PE_COFF_OFF + 16, 0xF0);   /* SizeOfOptionalHeader */
    put16(image, PE_COFF_OFF + 18, 0x0023); /* executable | large address aware | relocs stripped */

    /* PE32+ optional header. */
    put16(image, PE_OPT_OFF + 0, 0x20B);    /* PE32+ */
    image[PE_OPT_OFF + 2] = 0;              /* MajorLinkerVersion */
    image[PE_OPT_OFF + 3] = 0;              /* MinorLinkerVersion */
    put32(image, PE_OPT_OFF + 4, 0x200);    /* SizeOfCode */
    put32(image, PE_OPT_OFF + 8, 0x200);    /* SizeOfInitializedData */
    put32(image, PE_OPT_OFF + 12, 0);       /* SizeOfUninitializedData */
    put32(image, PE_OPT_OFF + 16, PE_SECTION_RVA); /* AddressOfEntryPoint */
    put32(image, PE_OPT_OFF + 20, PE_SECTION_RVA); /* BaseOfCode */
    put64(image, PE_OPT_OFF + 24, 0x140000000ull);  /* ImageBase */
    put32(image, PE_OPT_OFF + 32, 0x1000);  /* SectionAlignment */
    put32(image, PE_OPT_OFF + 36, 0x200);   /* FileAlignment */
    put16(image, PE_OPT_OFF + 40, 6);       /* MajorOperatingSystemVersion */
    put16(image, PE_OPT_OFF + 42, 0);       /* MinorOperatingSystemVersion */
    put16(image, PE_OPT_OFF + 44, 0);       /* MajorImageVersion */
    put16(image, PE_OPT_OFF + 46, 0);       /* MinorImageVersion */
    put16(image, PE_OPT_OFF + 48, 6);       /* MajorSubsystemVersion */
    put16(image, PE_OPT_OFF + 50, 0);       /* MinorSubsystemVersion */
    put32(image, PE_OPT_OFF + 52, 0);       /* Win32VersionValue */
    put32(image, PE_OPT_OFF + 56, 0x2000);  /* SizeOfImage */
    put32(image, PE_OPT_OFF + 60, 0x200);   /* SizeOfHeaders */
    put32(image, PE_OPT_OFF + 64, 0);       /* CheckSum */
    put16(image, PE_OPT_OFF + 68, 3);       /* Subsystem: console */
    put16(image, PE_OPT_OFF + 70, 0);       /* DllCharacteristics */
    put64(image, PE_OPT_OFF + 72, 0x100000);/* SizeOfStackReserve */
    put64(image, PE_OPT_OFF + 80, 0x1000);  /* SizeOfStackCommit */
    put64(image, PE_OPT_OFF + 88, 0x100000);/* SizeOfHeapReserve */
    put64(image, PE_OPT_OFF + 96, 0x1000);  /* SizeOfHeapCommit */
    put32(image, PE_OPT_OFF + 104, 0);      /* LoaderFlags */
    put32(image, PE_OPT_OFF + 108, 16);     /* NumberOfRvaAndSizes */

    /* Data directories: import table and IAT. */
    put32(image, PE_OPT_OFF + 112 + 8 * 1 + 0, section_rva(PE_IMPORT_DESC_OFF));
    put32(image, PE_OPT_OFF + 112 + 8 * 1 + 4, 40);
    put32(image, PE_OPT_OFF + 112 + 8 * 12 + 0, section_rva(PE_IAT_OFF));
    put32(image, PE_OPT_OFF + 112 + 8 * 12 + 4, 16);

    /* Section header. */
    memcpy(image + PE_SECTION_OFF, ".text", 5);
    put32(image, PE_SECTION_OFF + 8, 0x200);  /* VirtualSize */
    put32(image, PE_SECTION_OFF + 12, PE_SECTION_RVA); /* VirtualAddress */
    put32(image, PE_SECTION_OFF + 16, 0x200); /* SizeOfRawData */
    put32(image, PE_SECTION_OFF + 20, PE_SECTION_RAW); /* PointerToRawData */
    put32(image, PE_SECTION_OFF + 24, 0);     /* PointerToRelocations */
    put32(image, PE_SECTION_OFF + 28, 0);     /* PointerToLinenumbers */
    put16(image, PE_SECTION_OFF + 32, 0);     /* NumberOfRelocations */
    put16(image, PE_SECTION_OFF + 34, 0);     /* NumberOfLinenumbers */
    put32(image, PE_SECTION_OFF + 36, 0x60000020); /* code | execute | read */

    /* Entry code:
     *   sub rsp, 0x28
     *   mov ecx, exit_code
     *   call qword ptr [rip + iat_disp]
     *   add rsp, 0x28
     *   ret
     */
    static const uint8_t code[] = {
        0x48, 0x83, 0xEC, 0x28,
        0xB9, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0x15, 0x00, 0x00, 0x00, 0x00,
        0x48, 0x83, 0xC4, 0x28,
        0xC3
    };
    memcpy(image + PE_CODE_OFF, code, sizeof(code));
    put32(image, PE_CODE_OFF + 5, exit_code);
    uint32_t call_site = PE_SECTION_RVA + 15;
    int32_t displacement = (int32_t)(section_rva(PE_IAT_OFF) - call_site);
    put32(image, PE_CODE_OFF + 11, (uint32_t)displacement);

    /* Import descriptor for KERNEL32.dll!ExitProcess. */
    put32(image, PE_IMPORT_DESC_OFF + 0, section_rva(PE_ILT_OFF));
    put32(image, PE_IMPORT_DESC_OFF + 4, 0);
    put32(image, PE_IMPORT_DESC_OFF + 8, 0);
    put32(image, PE_IMPORT_DESC_OFF + 12, section_rva(PE_DLL_OFF));
    put32(image, PE_IMPORT_DESC_OFF + 16, section_rva(PE_IAT_OFF));

    put64(image, PE_ILT_OFF + 0, section_rva(PE_HINT_OFF));
    put64(image, PE_ILT_OFF + 8, 0);
    put64(image, PE_IAT_OFF + 0, section_rva(PE_HINT_OFF));
    put64(image, PE_IAT_OFF + 8, 0);

    put16(image, PE_HINT_OFF, 0);
    memcpy(image + PE_HINT_OFF + 2, "ExitProcess", sizeof("ExitProcess"));
    memcpy(image + PE_DLL_OFF, "KERNEL32.dll", sizeof("KERNEL32.dll"));
}

static uint8_t *read_file(const char *path, size_t *length_out) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "flintc0: cannot open %s: %s\n", path, strerror(errno));
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fprintf(stderr, "flintc0: cannot seek %s\n", path);
        fclose(file);
        return NULL;
    }
    long length = ftell(file);
    if (length < 0) {
        fprintf(stderr, "flintc0: cannot measure %s\n", path);
        fclose(file);
        return NULL;
    }
    rewind(file);
    uint8_t *data = (uint8_t *)malloc((size_t)length + 1);
    if (!data) {
        fprintf(stderr, "flintc0: out of memory\n");
        fclose(file);
        return NULL;
    }
    size_t read_count = fread(data, 1, (size_t)length, file);
    fclose(file);
    if (read_count != (size_t)length) {
        fprintf(stderr, "flintc0: short read from %s\n", path);
        free(data);
        return NULL;
    }
    data[length] = 0;
    *length_out = (size_t)length;
    return data;
}

static int write_file(const char *path, const uint8_t *data, size_t length) {
    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "flintc0: cannot create %s: %s\n", path, strerror(errno));
        return 0;
    }
    size_t written = fwrite(data, 1, length, file);
    int ok = (written == length);
    if (fclose(file) != 0) ok = 0;
    if (!ok) fprintf(stderr, "flintc0: failed to write %s\n", path);
    return ok;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: flintc0 <input.fl> <output.exe>\n");
        return 2;
    }

    size_t source_length = 0;
    uint8_t *source = read_file(argv[1], &source_length);
    if (!source) return 1;

    Parser parser;
    parser.begin = (const char *)source;
    parser.p = parser.begin;
    parser.end = parser.begin + source_length;
    uint32_t exit_code = parse_program(&parser);

    uint8_t image[PE_FILE_SIZE];
    build_pe(exit_code, image);

    int ok = write_file(argv[2], image, sizeof(image));
    free(source);
    if (!ok) return 1;

    printf("[flintc0] %s -> %s (exit code %u)\n", argv[1], argv[2], exit_code);
    return 0;
}
