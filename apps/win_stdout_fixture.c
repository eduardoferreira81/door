/* Synthetic Win64 console consumer; no CRT or Windows SDK dependencies. */
typedef unsigned long uint32;
_Static_assert(sizeof(uint32) == 4, "Windows DWORD size");

__declspec(dllimport) void *GetStdHandle(uint32 selector);
__declspec(dllimport) int WriteFile(void *handle, const void *buffer, uint32 count,
                                    uint32 *written, void *overlapped);
__declspec(dllimport) const unsigned short *GetCommandLineW(void);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(uint32 status);

static volatile uint32 initialized = 12345;
static volatile unsigned char zero_tail[9000];
#ifdef DOOR_WIN_RELOC_TEST
static volatile uint32 *volatile relocated = &initialized;
static volatile unsigned char *volatile relocated_tail = &zero_tail[8999];
#endif

extern const unsigned char door_win_ro[9000];
extern uint32 door_win_text_tail(void);

void win_print(void) {
    const unsigned short *line = GetCommandLineW();
    if (!line || line != GetCommandLineW()) ExitProcess(11);
    static const char prefix[] = "APPS\\WIN";
    unsigned pos = 0;
    for (; prefix[pos]; ++pos)
        if (line[pos] != (unsigned char)prefix[pos]) ExitProcess(12);
    for (; pos < 32 && line[pos] && line[pos] != ' '; ++pos) {}
    if (pos == 32 || pos < 4 || line[pos - 4] != '.' ||
        line[pos - 3] != 'E' || line[pos - 2] != 'X' || line[pos - 1] != 'E') ExitProcess(13);
    unsigned status = 74;
    if (line[pos]) {
        static const char expected[] = "  :memory: \"SELECT 1;\"";
        for (unsigned i = 0; i < sizeof expected; ++i)
            if (line[pos + i] != (unsigned char)expected[i]) ExitProcess(14);
        status = 75;
    }
    if (door_win_ro[0] != 33 || door_win_ro[8999] != door_win_text_tail()) ExitProcess(10);
    static const char message[] = "OLA PELA INTERFACE WIN32\n";
    static const char bad[] = "NAO IMPRIMIR\t\n";
    if (initialized != 12345 || zero_tail[0] || zero_tail[8999]) ExitProcess(7);
#ifdef DOOR_WIN_RELOC_TEST
    if (relocated != &initialized || relocated_tail != &zero_tail[8999]) ExitProcess(9);
    *relocated += 1;
#else
    initialized += 1;
#endif
    zero_tail[0] = 13;
#ifdef DOOR_WIN_RELOC_TEST
    *relocated_tail = 99;
#else
    zero_tail[8999] = 99;
#endif
    if (initialized != 12346 || zero_tail[0] != 13 || zero_tail[8999] != 99)
        ExitProcess(8);
    uint32 n = 9;
    void *const handle = GetStdHandle((uint32)-11);
    void *const unsupported = GetStdHandle((uint32)-12);
    if (!handle || handle == (void *)-1 || unsupported != (void *)-1) ExitProcess(1);
    if (WriteFile(unsupported, message, sizeof message - 1, &n, 0) || n)
        ExitProcess(2);
    if (WriteFile(handle, message, sizeof message - 1, &n, &n) || n)
        ExitProcess(3);
    if (WriteFile(handle, bad, sizeof bad - 1, &n, 0) || n) ExitProcess(4);
    if (!WriteFile(handle, message, sizeof message - 1, &n, 0) ||
        n != sizeof message - 1) ExitProcess(5);
    /* 96 bytes cannot fit after the successful write. The buffer is not read. */
    if (WriteFile(handle, message, 96, &n, 0) || n) ExitProcess(6);
    ExitProcess(status);
}
