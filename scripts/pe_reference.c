/* Offline, read-only metadata inspection using the same parser as the Door. */
#include "../src/pe_info.h"
#include <stdio.h>
#include <string.h>

static DoorPeStatus read_at(void *ctx, uint32_t offset, unsigned char *out, size_t n) {
    FILE *file = ctx;
    if (fseek(file, (long)offset, SEEK_SET) || fread(out, 1, n, file) != n)
        return DOOR_PE_IO;
    return DOOR_PE_OK;
}

typedef struct { bool coverage; unsigned recognized; } ImportOutput;

static void emit(void *ctx, const char *dll, const char *symbol, uint16_t ordinal) {
    ImportOutput *out = ctx;
    if (out->coverage) {
        const bool known = door_pe_win_api_known(dll, symbol);
        out->recognized += known;
        fputs(known ? "recognized\t" : "missing\t", stdout);
    }
    if (symbol) printf("%s!%s\n", dll, symbol);
    else printf("%s!#%u\n", dll, (unsigned)ordinal);
}

int main(int argc, char **argv) {
    ImportOutput out = {argc == 3 && !strcmp(argv[1], "--coverage"), 0};
    if (argc != 2 && !out.coverage) {
        fputs("Usage: pe_reference [--coverage] file.exe\n", stderr);
        return 2;
    }
    const char *path = argv[out.coverage ? 2 : 1];
    FILE *file = fopen(path, "rb");
    if (!file) { perror(path); return 1; }
    long bytes = -1;
    if (!fseek(file, 0, SEEK_END)) bytes = ftell(file);
    if (bytes < 0 || (uint64_t)bytes > UINT32_MAX) {
        fputs("Could not size the PE file (maximum 4 GiB minus one byte).\n", stderr);
        fclose(file);
        return 1;
    }
    unsigned char prefix[DOOR_PE_PREFIX];
    const uint32_t size = (uint32_t)bytes;
    const size_t header_size = size < sizeof prefix ? size : sizeof prefix;
    DoorPeStatus status = read_at(file, 0, prefix, header_size);
    static DoorPeImportList list;
    unsigned count = 0;
    if (status == DOOR_PE_OK)
        status = door_pe_imports_at(prefix, header_size, size, read_at, file,
                                    &list, emit, &out, &count);
    fclose(file);
    if (status != DOOR_PE_OK) {
        static const char *const errors[] = {
            "ok", "invalid or unsupported PE", "headers exceed 4 KiB",
            "inspection limit exceeded", "file read failed"
        };
        fprintf(stderr, "%s: %s\n", path, errors[status]);
        return 1;
    }
    printf("Imports: %u\n", count);
    if (out.coverage)
        printf("Coverage: %u recognized, %u missing (inspection only; no execution).\n",
               out.recognized, count - out.recognized);
    return ferror(stdout) ? 1 : 0;
}
