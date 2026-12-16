#include "console.h"
#include "pci.h"
#include "fat16.h"
#include "pe_info.h"
#include "task_journal.h"
#include "user_layout.h"
#ifdef DOOR_VM_USER_FILE
#include "user_file.h"
#include "paging.h"
#endif
#include "virtio_blk.h"
#include <stdbool.h>
#include <stddef.h>

static bool equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static void decimal(void (*write)(const char *), uint64_t value) {
    char string[21];
    unsigned pos = sizeof string - 1;
    string[pos] = 0;
    do {
        string[--pos] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    write(&string[pos]);
}

typedef struct { void (*write)(const char *); } PciOutput;

static void hex_field(void (*write)(const char *), unsigned value, unsigned digits) {
    static const char hex[] = "0123456789abcdef";
    char text[5];
    for (unsigned i = 0; i < digits; ++i)
        text[digits - 1u - i] = hex[(value >> (4u * i)) & 15u];
    text[digits] = 0;
    write(text);
}

static bool list_pci(const DoorPciDevice *dev, void *data) {
    void (*write)(const char *) = ((const PciOutput *)data)->write;
    hex_field(write, dev->address.bus, 2);
    write(":");
    hex_field(write, dev->address.device, 2);
    write(".");
    hex_field(write, dev->address.function, 1);
    write(" ");
    hex_field(write, dev->vendor, 4);
    write(":");
    hex_field(write, dev->device_id, 4);
    write(" classe ");
    hex_field(write, dev->base_class, 2);
    hex_field(write, dev->sub_class, 2);
    write("\r\n");
    return true;
}

static bool parse_sector(const char *text, uint64_t *number) {
    uint64_t value = 0;
    if (!*text) return false;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return false;
        const unsigned digit = (unsigned)(*text - '0');
        if (value > (UINT64_MAX - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *number = value;
    return true;
}

static void sector(const DoorConsoleInfo *info, void (*write)(const char *),
                   const char *number) {
    uint64_t lba;
    unsigned char data[DOOR_SECTOR_BYTES];
    if (!parse_sector(number, &lba)) {
        write("Uso: sector <numero decimal>\r\n");
        return;
    }
    switch (door_block_read(info->pool, lba, data)) {
    case DOOR_BLOCK_OK:
        write("Setor ");
        decimal(write, lba);
        write(" (primeiros 16 bytes): ");
        for (unsigned i = 0; i < 16; ++i) hex_field(write, data[i], 2);
        write("\r\n");
        break;
    case DOOR_BLOCK_UNAVAILABLE:
        write("Disco virtio somente leitura indisponivel.\r\n");
        break;
    case DOOR_BLOCK_RANGE:
        write("Setor fora da capacidade.\r\n");
        break;
    default:
        write("Falha de leitura no disco virtio.\r\n");
        break;
    }
}

static bool fat_sector(void *context, uint32_t lba, unsigned char *data) {
    return door_block_read(context, lba, data) == DOOR_BLOCK_OK;
}

static void fat_list_entry(void *context, const char *name, bool directory) {
    void (*write)(const char *) = ((const PciOutput *)context)->write;
    write(name);
    if (directory) write("/");
    write("\r\n");
}

typedef enum { FAT_LIST, FAT_CAT, FAT_STAT, FAT_FIND } FatCommand;

static DoorFatStatus fat_find(const DoorFat16 *fs, const char *pattern, PciOutput *out) {
    DoorFatSearch search;
    DoorFatStatus status = door_fat_search_open(fs, pattern, &search);
    if (status != DOOR_FAT_OK) return status;
    DoorFatDirEntry item;
    unsigned printed = 0;
    while ((status = door_fat_search_next(&search, &item)) == DOOR_FAT_OK) {
        if (printed == 64) {
            out->write("Busca FAT16: mostrando os primeiros 64 resultados.\r\n");
            return DOOR_FAT_OK;
        }
        fat_list_entry(out, item.name, (item.meta.attributes & DOOR_FAT_ATTR_DIRECTORY) != 0);
        ++printed;
    }
    return printed && status == DOOR_FAT_MISSING ? DOOR_FAT_OK : status;
}
static void fat_command(const DoorConsoleInfo *info, void (*write)(const char *),
                        const char *name, FatCommand op) {
    static unsigned char bytes[DOOR_FAT_TEXT_LIMIT];  /* Single serial console. */
    DoorFat16 fs;
    DoorFatStatus status = door_fat_mount(&fs, fat_sector, info->pool);
    if (status == DOOR_FAT_OK) {
        if (op == FAT_CAT) {
            size_t size;
            status = door_fat_read(&fs, name, bytes, sizeof bytes, &size);
            if (status == DOOR_FAT_OK) {
                for (size_t i = 0; i < size; ++i) {
                    if (bytes[i] == '\n') write("\r\n");
                    if (bytes[i] == '\t' || (bytes[i] >= 32 && bytes[i] <= 126)) {
                        const char text[] = {(char)bytes[i], 0};
                        write(text);
                    }
                }
                if (!size || bytes[size - 1] != '\n') write("\r\n");
            }
        } else if (op == FAT_STAT) {
            DoorFatMeta entry;
            status = door_fat_stat(&fs, name, &entry);
            if (status == DOOR_FAT_OK) {
                write(entry.attributes & DOOR_FAT_ATTR_DIRECTORY ? "Tipo FAT16: pasta\r\n"
                                                                 : "Tipo FAT16: arquivo\r\n");
                write("Bytes: ");
                decimal(write, entry.size);
                write("\r\nAtributos FAT16: 0x");
                hex_field(write, entry.attributes, 2);
                write("\r\n");
            }
        } else {
            PciOutput output = {write};
            status = op == FAT_FIND ? fat_find(&fs, name, &output) :
                                      door_fat_list(&fs, name, fat_list_entry, &output);
        }
    }
    switch (status) {
    case DOOR_FAT_OK: break;
    case DOOR_FAT_IO: write("Falha de leitura no disco FAT16.\r\n"); break;
    case DOOR_FAT_FORMAT: write("Volume FAT16 ou cadeia invalida.\r\n"); break;
    case DOOR_FAT_MISSING: write("Arquivo FAT16 nao encontrado.\r\n"); break;
    case DOOR_FAT_TOO_BIG:
        write(op == FAT_CAT ? "Arquivo FAT16 excede 4096 bytes.\r\n"
                         : "Pasta FAT16 excede o limite de leitura.\r\n");
        break;
    case DOOR_FAT_NOT_DIR: write("Caminho FAT16 nao e uma pasta.\r\n"); break;
    case DOOR_FAT_IS_DIR: write("Caminho FAT16 aponta para uma pasta.\r\n"); break;
    default: write("Use um caminho curto, por exemplo PASTA/LEIA.TXT.\r\n"); break;
    }
}

static DoorPeStatus pe_fat_read(void *ctx, uint32_t offset, unsigned char *out, size_t n) {
    switch (door_fat_read_at(ctx, offset, out, n)) {
    case DOOR_FAT_OK: return DOOR_PE_OK;
    case DOOR_FAT_TOO_BIG: return DOOR_PE_LIMIT;
    case DOOR_FAT_IO: return DOOR_PE_IO;
    default: return DOOR_PE_FORMAT;
    }
}

/* The console dispatches one command at a time. */
static DoorFatFile pe_file;
static unsigned char pe_header[DOOR_PE_PREFIX];

static DoorFatStatus open_pe(const DoorFat16 *fs, const char *path, size_t *copied) {
    const DoorFatStatus st = door_fat_open(fs, path, &pe_file);
    if (st != DOOR_FAT_OK) return st;
    *copied = pe_file.size < sizeof pe_header ? pe_file.size : sizeof pe_header;
    return door_fat_read_at(&pe_file, 0, pe_header, *copied);
}

#ifdef DOOR_VM_USER_FILE
/* FAT paths cannot contain spaces. Keep the rest of the line verbatim rather
 * than guessing what argv rules the Windows application will use. */
static size_t win_line(const char *raw, char *path, uint16_t *wide) {
    size_t n = 0, split = 0;
    while (raw[n]) {
        if (n + 1 >= DOOR_WIN_LINE_UNITS || (unsigned char)raw[n] < 32 ||
            (unsigned char)raw[n] > 126) return 0;
        if (n == split && raw[n] != ' ') {
            path[split++] = raw[n];
            wide[n] = raw[n] == '/' ? '\\' : (uint16_t)raw[n];
        } else {
            wide[n] = (uint16_t)raw[n];
        }
        ++n;
    }
    if (!split) return 0;
    path[split] = 0;
    wide[n] = 0;
    return n + 1;
}

static void run_app(const DoorConsoleInfo *info, void (*write)(const char *),
                    const char *path, bool pe_format) {
    static unsigned char bytes[DOOR_APP_MAX_FILE];
    static DoorPeLabWorkspace workspace;
    DoorFat16 fs;
    DoorApp app;
    DoorPeLab program;
    uint16_t wide[DOOR_WIN_LINE_UNITS];
    char executable[DOOR_WIN_LINE_UNITS];
    const size_t units = pe_format ? win_line(path, executable, wide) : 0;
    if (pe_format) {
        if (!units) { write("Uso: runpe <arquivo> [argumentos]\r\n"); return; }
        path = executable;
    }
    size_t size;
    const DoorFatStatus mounted = door_fat_mount(&fs, fat_sector, info->pool);
    const DoorFatStatus loaded = mounted != DOOR_FAT_OK ? mounted :
        pe_format ? open_pe(&fs, path, &size) : door_fat_read(&fs, path, bytes, sizeof bytes, &size);
    if (loaded == DOOR_FAT_MISSING) { write("Programa nao encontrado.\r\n"); return; }
    if (loaded != DOOR_FAT_OK) { write("Falha na leitura do programa.\r\n"); return; }
    if (pe_format) {
        const DoorPeStatus parsed = door_pe_lab_at(pe_header, size, pe_file.size, pe_fat_read,
                                                  &pe_file, &workspace, &program);
        if (parsed != DOOR_PE_OK) {
            if (parsed == DOOR_PE_LIMIT) write("PE excede o limite do laboratorio.\r\n");
            else if (parsed == DOOR_PE_IO) write("Falha na leitura do programa.\r\n");
            else write("PE fora do subconjunto de laboratorio.\r\n");
            return;
        }
        app.code = program.code;
        app.size = program.size;
        app.entry = program.entry;
        app.data = NULL;
        app.data_size = app.bss_size = 0;
    } else if (!door_app_parse(bytes, size, &app)) {
        write("Formato DOORAPP invalido.\r\n");
        return;
    }
    DoorAppOutput output;
    const unsigned result = door_run_user_file(info->pool, &app, pe_format ? &program : NULL,
                                              pe_format ? wide : NULL, units, &fs, &output);
    switch (result) {
    case DOOR_PROBE_OK:
        for (size_t i = 0; i < output.count; ++i) {
            if (output.text[i] == '\n') write("\r\n");
            else {
                const char text[] = {output.text[i], 0};
                write(text);
            }
        }
        if (output.count && output.text[output.count - 1] != '\n') write("\r\n");
        write("DOOR_APP_EXIT programa concluiu.\r\nCodigo de saida: ");
        decimal(write, output.exit_status);
        write("\r\n");
        break;
    case DOOR_PROBE_FAULT: write("DOOR_APP_FAULT programa encerrado.\r\n"); break;
    case DOOR_PROBE_PREEMPTED: write("DOOR_APP_TIMEOUT programa encerrado.\r\n"); break;
    case DOOR_PROBE_YIELDED: write("DOOR_APP_YIELD programa encerrado.\r\n"); break;
    default: write("Falha ao iniciar ou concluir o programa.\r\n"); break;
    }
}
#endif

typedef enum { PE_HEADER, PE_IMPORTS, PE_CHECK } PeCommand;
enum { PE_LIST_ROWS = 64, PE_CHECK_ROWS = 8 };

typedef struct {
    void (*write)(const char *);
    unsigned displayed, known, missing;
    bool check;
} PeOutput;

static void print_import(void *ctx, const char *dll, const char *symbol, uint16_t ordinal) {
    PeOutput *out = ctx;
    void (*write)(const char *) = out->write;
    if (out->check) {
        if (door_pe_win_api_known(dll, symbol)) { ++out->known; return; }
        ++out->missing;
        if (out->displayed == PE_CHECK_ROWS) return;
        write("Ausente: ");
    } else if (out->displayed == PE_LIST_ROWS) return;
    ++out->displayed;
    write(dll);
    write("!");
    if (symbol) write(symbol);
    else {
        write("#");
        decimal(write, ordinal);
    }
    write("\r\n");
}

static void pe_command(const DoorConsoleInfo *info, void (*write)(const char *),
                       const char *path, PeCommand mode) {
    static DoorPeImportList list;
    size_t copied;
    DoorFat16 volume;
    DoorPeInfo image;
    const DoorFatStatus mounted = door_fat_mount(&volume, fat_sector, info->pool);
    const DoorFatStatus opened = mounted == DOOR_FAT_OK ?
        open_pe(&volume, path, &copied) : mounted;
    if (opened == DOOR_FAT_MISSING) { write("Arquivo PE nao encontrado.\r\n"); return; }
    if (opened != DOOR_FAT_OK) { write("Falha na leitura do arquivo PE.\r\n"); return; }
    const uint32_t bytes = pe_file.size;
    if (mode != PE_HEADER) {
        unsigned count;
        PeOutput output = {write, 0, 0, 0, mode == PE_CHECK};
        switch (door_pe_imports_at(pe_header, copied, bytes, pe_fat_read, &pe_file, &list,
                                    print_import, &output, &count)) {
        case DOOR_PE_OK: {
            write("Importacoes PE: ");
            decimal(write, count);
            write("\r\n");
            if (output.check) {
                write("Nomes reconhecidos no laboratorio: ");
                decimal(write, output.known);
                write("\r\nAusentes: ");
                decimal(write, output.missing);
                write("\r\n");
            }
            const unsigned eligible = output.check ? output.missing : count;
            if (eligible > output.displayed) {
                write("Linhas adicionais nao exibidas: ");
                decimal(write, eligible - output.displayed);
                write("\r\n");
            }
            if (output.check) write("Inspecao estatica; nao confirma que o PE pode executar.\r\n");
            break;
        }
        case DOOR_PE_PREFIX_SHORT:
            write("Cabecalhos PE excedem o prefixo de 4096 bytes.\r\n");
            break;
        case DOOR_PE_IO:
            write("Falha na leitura do arquivo PE.\r\n");
            break;
        case DOOR_PE_LIMIT:
            write("Importacoes PE excedem o limite de inspecao.\r\n");
            break;
        default:
            write("Importacoes PE invalidas ou nao suportadas.\r\n");
            break;
        }
        return;
    }
    switch (door_pe_info(pe_header, copied, bytes, &image)) {
    case DOOR_PE_OK:
        write("PE32+ x86-64\r\nSecoes: ");
        decimal(write, image.sections);
        write("\r\nSubsistema: ");
        decimal(write, image.subsystem);
        write("\r\nEntrada RVA: 0x");
        hex_field(write, image.entry_rva >> 16, 4);
        hex_field(write, image.entry_rva & 0xffffu, 4);
        write("\r\nBytes do arquivo: ");
        decimal(write, bytes);
        write("\r\nBytes de diretorio de importacoes: ");
        decimal(write, image.import_size);
        write("\r\nBytes de diretorio de relocacoes: ");
        decimal(write, image.relocation_size);
        write("\r\n");
        break;
    case DOOR_PE_PREFIX_SHORT:
        write("Cabecalhos PE excedem o prefixo de 4096 bytes.\r\n");
        break;
    default:
        write("Cabecalho PE32+ x86-64 invalido ou nao suportado.\r\n");
        break;
    }
}

static void tasks(void (*write)(const char *), bool show_pages) {
    write("Historico de diagnostico desta sessao (ate 8):\r\n");
    if (show_pages) write("Paginas de 4 KiB na reserva, antes de iniciar; nao e pico de RAM.\r\n");
    DoorTaskSnapshot session;
    door_task_snapshot(&session);
    if (session.boot.id && session.boot.outcome == DOOR_TASK_BOOT_VERIFIED)
        write("Diagnostico do boot: teste ring3 verificado.\r\n");
    if (!session.count) write("Nenhuma execucao observada.\r\n");
    for (unsigned i = 0; i < session.count; ++i) {
        const DoorTaskRecord record = session.recent[i];
        decimal(write, record.id);
        if (record.source == DOOR_TASK_BOOT_PROBE) {
            write(record.outcome == DOOR_TASK_BOOT_VERIFIED ?
                  " Boot teste ring3 verificado\r\n" : " Boot resultado nao confirmado\r\n");
            continue;
        }
        write(record.source == DOOR_TASK_PE_LAB ? " PE32+ " : " Door ");
        switch (record.outcome) {
        case DOOR_TASK_EXITED:
            write("saida=");
            decimal(write, record.exit_status);
            break;
        case DOOR_TASK_FAULTED: write("falha"); break;
        case DOOR_TASK_TIMED_OUT: write("tempo limite"); break;
        case DOOR_TASK_YIELDED: write("cessao"); break;
        default: write("resultado nao confirmado"); break;
        }
        write(record.cleanup_verified ? " | paginas verificadas"
                                      : " | recuperacao de memoria nao confirmada");
        if (show_pages) {
            write(" | ao iniciar=");
            if (record.prepared_pages) decimal(write, record.prepared_pages);
            else write("nao medido");
        }
        write("\r\n");
    }
}

/* Explicit local diagnostic. No disk or network backend. */
static void export_tasks(void (*write)(const char *)) {
    DoorTaskSnapshot snapshot;
    char report[1024];
    if (!door_task_snapshot(&snapshot) ||
        !door_task_export_v1(&snapshot, report, sizeof report)) {
        write("Exportacao do historico indisponivel.\r\n");
        return;
    }
    /* The serializer uses LF; the serial console uses CRLF. */
    char *line = report;
    for (char *end = report; *end; ++end) {
        if (*end != '\n') continue;
        *end = 0;
        write(line);
        write("\r\n");
        line = end + 1;
    }
}

static void command(const DoorConsoleInfo *info, void (*write)(const char *),
                    const char *line) {
    if (!*line) return;
    if (equal(line, "help")) {
        write("Comandos: help info mem tasks [pages|export] ls cat <arquivo> pci sector <N> diskls [pasta] diskfind <padrao> diskcat <caminho> diskstat [caminho] peinfo <arquivo> peimports <arquivo> pecheck <arquivo>\r\n");
#ifdef DOOR_VM_USER_FILE
        write("Teste VM: run <caminho FAT16> ou runpe <PE> [argumentos]\r\n");
    } else if (equal(line, "run")) {
        write("Uso: run <caminho FAT16>\r\n");
    } else if (line[0] == 'r' && line[1] == 'u' && line[2] == 'n' && line[3] == ' ') {
        run_app(info, write, line + 4, false);
    } else if (equal(line, "runpe")) {
        write("Uso: runpe <arquivo FAT16> [argumentos]\r\n");
    } else if (line[0] == 'r' && line[1] == 'u' && line[2] == 'n' && line[3] == 'p' &&
               line[4] == 'e' && line[5] == ' ') {
        run_app(info, write, line + 6, true);
#endif
    } else if (equal(line, "tasks export")) {
        export_tasks(write);
    } else if (equal(line, "tasks") || equal(line, "tasks pages")) {
        tasks(write, equal(line, "tasks pages"));
    } else if (equal(line, "info")) {
        write("Door x86-64 | kernel proprio | boot UEFI\r\n");
    } else if (equal(line, "mem")) {
        write("Paginas convencionais (4 KiB): ");
        decimal(write, info->boot->conventional_pages);
        write("\r\nPaginas no alocador de RAM: ");
        decimal(write, info->boot->pool_pages);
        write("\r\nQuadros usados na paginacao: ");
        decimal(write, info->boot->paging_frames);
        write("\r\n");
    } else if (equal(line, "sector")) {
        write("Uso: sector <numero decimal>\r\n");
    } else if (line[0] == 's' && line[1] == 'e' && line[2] == 'c' &&
               line[3] == 't' && line[4] == 'o' && line[5] == 'r' && line[6] == ' ') {
        sector(info, write, line + 7);
    } else if (equal(line, "pci")) {
        PciOutput output = {write};
        door_pci_scan(list_pci, &output);
    } else if (equal(line, "peinfo")) {
        write("Uso: peinfo <arquivo PE no FAT16>\r\n");
    } else if (line[0] == 'p' && line[1] == 'e' && line[2] == 'i' && line[3] == 'n' &&
               line[4] == 'f' && line[5] == 'o' && line[6] == ' ') {
        pe_command(info, write, line + 7, PE_HEADER);
    } else if (equal(line, "peimports")) {
        write("Uso: peimports <arquivo PE no FAT16>\r\n");
    } else if (line[0] == 'p' && line[1] == 'e' && line[2] == 'i' && line[3] == 'm' &&
               line[4] == 'p' && line[5] == 'o' && line[6] == 'r' && line[7] == 't' &&
               line[8] == 's' && line[9] == ' ') {
        pe_command(info, write, line + 10, PE_IMPORTS);
    } else if (equal(line, "pecheck")) {
        write("Uso: pecheck <arquivo PE no FAT16>\r\n");
    } else if (line[0] == 'p' && line[1] == 'e' && line[2] == 'c' && line[3] == 'h' &&
               line[4] == 'e' && line[5] == 'c' && line[6] == 'k' && line[7] == ' ') {
        pe_command(info, write, line + 8, PE_CHECK);
    } else if (equal(line, "diskls")) {
        fat_command(info, write, NULL, FAT_LIST);
    } else if (line[0] == 'd' && line[1] == 'i' && line[2] == 's' && line[3] == 'k' &&
               line[4] == 'l' && line[5] == 's' && line[6] == ' ') {
        fat_command(info, write, line + 7, FAT_LIST);
    } else if (equal(line, "diskfind")) {
        write("Uso: diskfind <padrao>, por exemplo PASTA/*.TXT\r\n");
    } else if (line[0] == 'd' && line[1] == 'i' && line[2] == 's' && line[3] == 'k' &&
               line[4] == 'f' && line[5] == 'i' && line[6] == 'n' && line[7] == 'd' && line[8] == ' ') {
        fat_command(info, write, line + 9, FAT_FIND);
    } else if (equal(line, "diskcat")) {
        write("Uso: diskcat <arquivo>\r\n");
    } else if (line[0] == 'd' && line[1] == 'i' && line[2] == 's' && line[3] == 'k' &&
               line[4] == 'c' && line[5] == 'a' && line[6] == 't' && line[7] == ' ') {
        fat_command(info, write, line + 8, FAT_CAT);
    } else if (equal(line, "diskstat")) {
        fat_command(info, write, NULL, FAT_STAT);
    } else if (line[0] == 'd' && line[1] == 'i' && line[2] == 's' && line[3] == 'k' &&
               line[4] == 's' && line[5] == 't' && line[6] == 'a' && line[7] == 't' && line[8] == ' ') {
        fat_command(info, write, line + 9, FAT_STAT);
    } else if (equal(line, "ls")) {
        DoorBootFile file;
        for (unsigned i = 0; door_archive_at(info->archive, i, &file); ++i) {
            write(file.name);
            write("\r\n");
        }
    } else if (equal(line, "cat")) {
        write("Uso: cat <arquivo>\r\n");
    } else if (line[0] == 'c' && line[1] == 'a' && line[2] == 't' && line[3] == ' ') {
        DoorBootFile file;
        if (!door_archive_find(info->archive, line + 4, &file)) {
            write("Arquivo nao encontrado.\r\n");
            return;
        }
        for (size_t i = 0; i < file.size; ++i) {
            const unsigned char value = file.data[i];
            if (value == '\n') write("\r\n");
            if (value == '\t' || (value >= 32 && value <= 126)) {
                char bytes[] = {(char)value, 0};
                write(bytes);
            }
        }
        if (!file.size || file.data[file.size - 1] != '\n') write("\r\n");
    } else {
        write("Comando desconhecido. Digite help.\r\n");
    }
}

#ifdef DOOR_VM_DESKTOP
enum { HISTORY_LINES = 8, HISTORY_LINE_BYTES = 64 };
typedef struct {
    char entries[HISTORY_LINES][HISTORY_LINE_BYTES], draft[HISTORY_LINE_BYTES];
    unsigned next, count, age;
    size_t draft_cursor;
} ConsoleHistory;

/* Repaint only the affected suffix, then return the caret to the edit point.
 * One spare cell clears a deletion; all edits fit the fixed line buffer. */
static void line_suffix(const char *line, size_t from, size_t end, size_t cursor,
                        bool erased, void (*write)(const char *)) {
    char echo[2 * HISTORY_LINE_BYTES + 2], *out = echo;
    for (size_t i = from; i < end; ++i) *out++ = line[i];
    if (erased) *out++ = ' ';
    for (size_t i = cursor; i < end + erased; ++i) *out++ = '\b';
    *out = 0;
    if (out != echo) write(echo);
}

static void line_move(const char *line, size_t *cursor, size_t to,
                      void (*write)(const char *)) {
    char echo[HISTORY_LINE_BYTES], *out = echo;
    if (to < *cursor) {
        for (size_t i = to; i < *cursor; ++i) *out++ = '\b';
    } else {
        for (size_t i = *cursor; i < to; ++i) *out++ = line[i];
    }
    *out = 0;
    *cursor = to;
    if (out != echo) write(echo);
}

static void history_push(ConsoleHistory *h, const char *line) {
    if (!*line || (h->count &&
        equal(line, h->entries[(h->next + HISTORY_LINES - 1) % HISTORY_LINES]))) return;
    char *slot = h->entries[h->next];
    while ((*slot++ = *line++)) {}
    h->next = (h->next + 1) % HISTORY_LINES;
    if (h->count < HISTORY_LINES) ++h->count;
}

static void history_recall(ConsoleHistory *h, bool previous, char *line, size_t *used, size_t *cursor,
                           void (*write)(const char *)) {
    if (previous) {
        if (h->age == h->count) return;
        if (!h->age) {
            for (size_t i = 0; i < *used; ++i) h->draft[i] = line[i];
            h->draft[*used] = 0;
            h->draft_cursor = *cursor;
        }
        ++h->age;
    } else {
        if (!h->age) return;
        --h->age;
    }
    const char *source = h->age ? h->entries[(h->next + HISTORY_LINES - h->age) % HISTORY_LINES] : h->draft;
    line_move(line, cursor, *used, write);
    char echo[4 * HISTORY_LINE_BYTES], *out = echo;
    for (size_t i = 0; i < *used; ++i) {
        *out++ = '\b';
        *out++ = ' ';
        *out++ = '\b';
    }
    *used = 0;
    while (*source) {
        const char c = *source++;
        line[(*used)++] = c;
        *out++ = c;
    }
    *out = 0;
    write(echo);
    *cursor = *used;
    if (!h->age) line_move(line, cursor, h->draft_cursor, write);
}
#endif

_Noreturn void door_console_run(const DoorConsoleInfo *info,
                                int (*read_byte)(void), void (*write)(const char *)) {
    char line[64];
    size_t used = 0;
    bool drop_line = false, after_cr = false;
#ifdef DOOR_VM_DESKTOP
    size_t cursor = 0;
    ConsoleHistory history;
    history.next = history.count = history.age = 0;
    _Static_assert(sizeof line == HISTORY_LINE_BYTES, "history covers the console line");
#endif
    write("Door: console de diagnostico. Digite help.\r\ndoor> ");
    for (;;) {
        const int ch = read_byte();
        if (ch < 0) {
            __asm__ volatile("pause");
            continue;
        }
        if (ch == '\n' && after_cr) {
            after_cr = false;
            continue;
        }
        after_cr = ch == '\r';
        if (ch == '\r' || ch == '\n') {
#ifdef DOOR_VM_DESKTOP
            line_move(line, &cursor, used, write);
#endif
            write("\r\n");
            if (drop_line) {
                write("Linha longa demais.\r\n");
            } else {
                line[used] = 0;
#ifdef DOOR_VM_DESKTOP
                history_push(&history, line);
#endif
                command(info, write, line);
            }
            used = 0;
            drop_line = false;
#ifdef DOOR_VM_DESKTOP
            history.age = 0;
            cursor = 0;
#endif
            write("door> ");
            continue;
        }
        if (ch == DOOR_CONSOLE_CANCEL_LINE) {
            used = 0;
            drop_line = false;
#ifdef DOOR_VM_DESKTOP
            history.age = 0;
            cursor = 0;
#endif
            continue;
        }
        if (drop_line) continue;
#ifdef DOOR_VM_DESKTOP
        if (ch == DOOR_CONSOLE_HISTORY_PREVIOUS || ch == DOOR_CONSOLE_HISTORY_NEXT) {
            history_recall(&history, ch == DOOR_CONSOLE_HISTORY_PREVIOUS, line, &used, &cursor, write);
            continue;
        }
        if (ch == DOOR_CONSOLE_LEFT || ch == DOOR_CONSOLE_RIGHT ||
            ch == DOOR_CONSOLE_HOME || ch == DOOR_CONSOLE_END) {
            size_t to = cursor;
            if (ch == DOOR_CONSOLE_HOME) to = 0;
            if (ch == DOOR_CONSOLE_END) to = used;
            if (ch == DOOR_CONSOLE_LEFT && cursor) --to;
            if (ch == DOOR_CONSOLE_RIGHT && cursor < used) ++to;
            line_move(line, &cursor, to, write);
            continue;
        }
        if (ch == 8 || ch == 127 || ch == DOOR_CONSOLE_DELETE) {
            if (ch != DOOR_CONSOLE_DELETE) {
                if (!cursor) continue;
                line_move(line, &cursor, cursor - 1, write);
            } else if (cursor == used) continue;
            for (size_t i = cursor; i + 1 < used; ++i) line[i] = line[i + 1];
            --used;
            line_suffix(line, cursor, used, cursor, true, write);
            continue;
        }
#else
        if ((ch == 8 || ch == 127) && used) {
            --used;
            write("\b \b");
            continue;
        }
#endif
        if (ch < 32 || ch > 126) continue;
        if (used == sizeof line - 1) {
            drop_line = true;
            continue;
        }
#ifdef DOOR_VM_DESKTOP
        for (size_t i = used; i > cursor; --i) line[i] = line[i - 1];
        line[cursor++] = (char)ch;
        ++used;
        line_suffix(line, cursor - 1, used, cursor, false, write);
#else
        line[used++] = (char)ch;
        char echo[] = {(char)ch, 0};
        write(echo);
#endif
    }
}
