/* Synthetic Win64 console consumer; no CRT or Windows SDK dependencies. */
typedef unsigned long uint32;
_Static_assert(sizeof(uint32) == 4, "Windows DWORD size");

__declspec(dllimport) void *GetStdHandle(uint32 selector);
__declspec(dllimport) int WriteFile(void *handle, const void *buffer, uint32 count,
                                    uint32 *written, void *overlapped);
__declspec(dllimport) const unsigned short *GetCommandLineW(void);
__declspec(dllimport) const char *GetCommandLineA(void);
__declspec(dllimport) const unsigned short *GetEnvironmentStringsW(void);
__declspec(dllimport) int FreeEnvironmentStringsW(const unsigned short *);
__declspec(dllimport) uint32 GetCurrentDirectoryW(uint32, unsigned short *);
__declspec(dllimport) void *GetModuleHandleW(const unsigned short *);
__declspec(dllimport) int GetModuleHandleExW(uint32, const void *, void **);
__declspec(dllimport) uint32 GetModuleFileNameW(void *, unsigned short *, uint32);
__declspec(dllimport) uint32 GetFileAttributesW(const unsigned short *);
__declspec(dllimport) int GetFileAttributesExW(const unsigned short *, int, void *);
__declspec(dllimport) void *GetProcessHeap(void);
__declspec(dllimport) void *HeapAlloc(void *, uint32, unsigned long long);
__declspec(dllimport) int HeapFree(void *, uint32, void *);
__declspec(dllimport) unsigned long long HeapSize(void *, uint32, const void *);
__declspec(dllimport) unsigned long long HeapCompact(void *, uint32);
__declspec(dllimport) int HeapValidate(void *, uint32, const void *);
__declspec(dllimport) void *HeapReAlloc(void *, uint32, void *, unsigned long long);
__declspec(dllimport) uint32 GetLastError(void);
__declspec(dllimport) void SetLastError(uint32);
__declspec(dllimport) uint32 GetFileType(void *);
__declspec(dllimport) int GetConsoleMode(void *, uint32 *);
__declspec(dllimport) int WriteConsoleW(void *, const unsigned short *, uint32, uint32 *, void *);
__declspec(dllimport) void *GetCurrentProcess(void);
__declspec(dllimport) int GetExitCodeProcess(void *, uint32 *);
__declspec(dllimport) void *GetCurrentThread(void);
__declspec(dllimport) uint32 GetCurrentProcessId(void);
__declspec(dllimport) uint32 GetCurrentThreadId(void);
typedef struct { uint32 cb; unsigned char tail[100]; } StartupInfo;
_Static_assert(sizeof(StartupInfo) == 104, "Win64 STARTUPINFOW size");
__declspec(dllimport) int AreFileApisANSI(void);
__declspec(dllimport) int IsThreadAFiber(void);
__declspec(dllimport) int IsProcessorFeaturePresent(unsigned int);
__declspec(dllimport) uint32 GetUserDefaultLCID(void);
__declspec(dllimport) int IsValidLocale(uint32, uint32);
__declspec(dllimport) int GetLocaleInfoW(uint32, uint32, unsigned short *, int);
__declspec(dllimport) void GetStartupInfoW(StartupInfo *);
typedef struct {
    unsigned short architecture, reserved;
    uint32 page_size;
    const void *lower, *upper;
    unsigned long long cpu_mask;
    uint32 cpu_count, cpu_type, allocation_granularity;
    unsigned short cpu_level, cpu_revision;
} SystemInfo;
_Static_assert(sizeof(SystemInfo) == 48, "Win64 SYSTEM_INFO size");
__declspec(dllimport) void GetSystemInfo(SystemInfo *);
typedef struct { uint32 max; unsigned char fallback[2], lead[12]; } CPInfo;
_Static_assert(sizeof(CPInfo) == 20, "Win64 CPINFO size");
__declspec(dllimport) uint32 GetACP(void);
__declspec(dllimport) uint32 GetOEMCP(void);
__declspec(dllimport) uint32 GetConsoleOutputCP(void);
__declspec(dllimport) int IsValidCodePage(uint32);
__declspec(dllimport) int GetCPInfo(uint32, CPInfo *);
__declspec(dllimport) int MultiByteToWideChar(uint32, uint32, const char *, int,
                                              unsigned short *, int);
__declspec(dllimport) int WideCharToMultiByte(uint32, uint32, const unsigned short *, int,
                                              char *, int, const char *, int *);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(uint32 status);

static volatile uint32 initialized = 12345;
enum { ZERO_TAIL_BYTES = 2 * 1024 * 1024 + 1 };
static volatile unsigned char zero_tail[ZERO_TAIL_BYTES];
#ifdef DOOR_WIN_RELOC_TEST
static volatile uint32 *volatile relocated = &initialized;
#pragma section(".data$z", read, write)
__declspec(allocate(".data$z")) __declspec(align(4096))
static volatile unsigned char *volatile relocated_tail = &zero_tail[ZERO_TAIL_BYTES - 1];
#endif

extern const unsigned char door_win_ro[9000];
extern uint32 door_win_text_tail(void);

static void check_heap(void) {
    void *heap = GetProcessHeap();
    SetLastError(711);
    if (!heap || heap != GetProcessHeap() || HeapAlloc(0, 0, 1) ||
        HeapAlloc(heap, 4, 1) || HeapAlloc(heap, 0, ~0ULL) || GetLastError() != 711)
        ExitProcess(15);
    if (HeapCompact(heap, 0) != 256 || GetLastError() != 711 ||
        HeapCompact(0, 0) || GetLastError() != 6 ||
        HeapCompact(heap, 1) || GetLastError() != 87) ExitProcess(93);
    SetLastError(711);
    volatile unsigned char *block = HeapAlloc(heap, 0, 256);
    if (!block || ((unsigned long long)block & 15) || block[0] || block[255] ||
        ((unsigned long long)block >> 21) <= ((unsigned long long)GetCommandLineW() >> 21))
        ExitProcess(16);
    if (HeapSize(heap, 0, (const void *)block) != 256 ||
        HeapSize(heap, 0, (const void *)(block + 1)) != ~0ULL ||
        HeapSize(0, 0, (const void *)block) != ~0ULL ||
        HeapSize(heap, 1, (const void *)block) != ~0ULL ||
        HeapSize(heap, 0, 0) != ~0ULL || GetLastError() != 711) ExitProcess(78);
    block[0] = 119;
    block[255] = 77;
    if (HeapFree(heap, 0, (void *)(block + 1)) || GetLastError() != 87 ||
        HeapFree(0, 0, (void *)block) || GetLastError() != 6 ||
        !HeapFree(heap, 0, (void *)block) || GetLastError() != 6 ||
        HeapFree(heap, 0, (void *)block) || GetLastError() != 87)
        ExitProcess(17);
    if (HeapSize(heap, 0, (const void *)block) != ~0ULL || GetLastError() != 87)
        ExitProcess(79);
    void *zero = HeapAlloc(heap, 0, 0);
    if (!zero || HeapSize(heap, 0, zero) != 0 || !HeapFree(heap, 0, zero))
        ExitProcess(80);
    volatile unsigned char *reused = HeapAlloc(heap, 8, 256);
    if (reused != block || reused[0] || reused[255]) ExitProcess(18);
    void *slots[14];
    for (unsigned i = 0; i < 14; ++i) {
        slots[i] = HeapAlloc(heap, 0, 1);
        if (!slots[i] || slots[i] == (void *)reused || HeapSize(heap, 0, slots[i]) != 1)
            ExitProcess(19);
        for (unsigned j = 0; j < i; ++j)
            if (slots[i] == slots[j]) ExitProcess(20);
    }
    if (HeapCompact(heap, 0) || GetLastError()) ExitProcess(94);
    if (HeapAlloc(heap, 0, 0) || !HeapFree(heap, 0, slots[13]) ||
        HeapSize(heap, 0, slots[13]) != ~0ULL ||
        HeapAlloc(heap, 0, 145) != slots[13] || HeapSize(heap, 0, slots[13]) != 145)
        ExitProcess(21);
    /* Resizing a live slot must work even though there are no free slots. */
    reused[0] = 61;
    reused[1] = 62;
    reused[255] = 63;
    volatile unsigned char *neighbor = slots[0];
    *neighbor = 80;
    SetLastError(712);
    void *same = (void *)reused;
    if (HeapReAlloc(heap, 16, same, 1) != same || HeapSize(heap, 0, same) != 1 ||
        reused[0] != 61 || HeapReAlloc(heap, 24, same, 47) != same ||
        HeapSize(heap, 0, same) != 47 || reused[0] != 61 || GetLastError() != 712)
        ExitProcess(83);
    for (unsigned i = 1; i < 47; ++i) if (reused[i]) ExitProcess(84);
    if (HeapReAlloc(heap, 0, same, 257) || HeapReAlloc(heap, 4, same, 1) ||
        HeapReAlloc(heap, 0, (void *)(reused+1), 1) || HeapReAlloc(heap, 0, 0, 1) ||
        HeapReAlloc(0, 0, same, 1) || HeapSize(heap, 0, same) != 47 ||
        reused[0] != 61 || GetLastError() != 712) ExitProcess(85);
    if (HeapReAlloc(heap, 8, same, 256) != same || HeapSize(heap, 0, same) != 256 ||
        reused[255] || *neighbor != 80) ExitProcess(86);
    if (!HeapFree(heap, 0, slots[12]) || HeapReAlloc(heap, 0, slots[12], 2))
        ExitProcess(87);
    if (!HeapValidate(heap, 0, 0) || !HeapValidate(heap, 0, same) ||
        HeapValidate(heap, 0, slots[12]) || HeapValidate(heap, 0, (const void *)(reused+1)) ||
        HeapValidate(heap, 1, same) || HeapValidate(0, 0, 0) ||
        HeapValidate(heap, 0, (const void *)1) || GetLastError() != 712 || *neighbor != 80)
        ExitProcess(91);
    if (HeapCompact(heap, 0) != 256 || GetLastError() != 712 || *neighbor != 80 ||
        HeapAlloc(heap, 0, 256) != slots[12]) ExitProcess(95);
    /* Leave objects alive; the next invocation must get a fresh heap. */
    reused[255] = 99;
}

static void check_launch_strings(void) {
    const unsigned short *wide = GetCommandLineW();
    const char *narrow = GetCommandLineA();
    SetLastError(730);
    if (!wide || !narrow || narrow != GetCommandLineA() || GetLastError() != 730 ||
        narrow == (const char *)wide || ((unsigned long long)narrow >> 12) !=
        ((unsigned long long)wide >> 12)) ExitProcess(50);
    unsigned i = 0;
    for (; i < 64 && wide[i]; ++i)
        if ((unsigned char)narrow[i] != wide[i]) ExitProcess(51);
    if (i == 64 || narrow[i]) ExitProcess(52);

    const unsigned short *blocks[16];
    for (i = 0; i < 16; ++i) {
        blocks[i] = GetEnvironmentStringsW();
        if (!blocks[i] || blocks[i][0] || blocks[i][1] || GetLastError() != 730)
            ExitProcess(53);
        for (unsigned j = 0; j < i; ++j)
            if (blocks[i] == blocks[j]) ExitProcess(54);
    }
    if (GetEnvironmentStringsW() || GetLastError() != 8 ||
        FreeEnvironmentStringsW(wide) || GetLastError() != 87 ||
        FreeEnvironmentStringsW(blocks[4] + 1) || GetLastError() != 87 ||
        FreeEnvironmentStringsW(0) || GetLastError() != 87) ExitProcess(55);
    if (!FreeEnvironmentStringsW(blocks[4]) || GetLastError() != 87 ||
        FreeEnvironmentStringsW(blocks[4]) || GetLastError() != 87) ExitProcess(56);
    SetLastError(731);
    const unsigned short *reuse = GetEnvironmentStringsW();
    if (reuse != blocks[4] || reuse[0] || reuse[1] || GetLastError() != 731)
        ExitProcess(57);
    /* All slots remain allocated. Every run must get a fresh process. */
}

static void check_paths(const unsigned short *command, unsigned exe_units) {
    unsigned short path[72];
    for (unsigned i = 0; i < 72; ++i) path[i] = 0xaaaa;
    SetLastError(732);
    if (GetCurrentDirectoryW(0, 0) != 4 || GetCurrentDirectoryW(3, path) != 4 ||
        path[0] != 0xaaaa || GetLastError() != 732 ||
        GetCurrentDirectoryW(72, path) != 3 || path[0] != 'D' || path[1] != ':' ||
        path[2] != '\\' || path[3] || path[4] != 0xaaaa || GetLastError() != 732)
        ExitProcess(58);
    if (GetCurrentDirectoryW(4, 0) || GetLastError() != 87 ||
        GetModuleFileNameW((void *)1, path, 72) || GetLastError() != 6 ||
        GetModuleFileNameW(0, 0, 72) || GetLastError() != 87 ||
        GetModuleFileNameW(0, path, 0) || GetLastError() != 122 || path[0] != 'D')
        ExitProcess(59);
    SetLastError(733);
    const uint32 len = exe_units + 3;
    if (GetModuleFileNameW(0, path, len + 1) != len || GetLastError() != 733 ||
        path[0] != 'D' || path[1] != ':' || path[2] != '\\' || path[len] ||
        path[len + 1] != 0xaaaa) ExitProcess(60);
    for (unsigned i = 0; i < exe_units; ++i)
        if (path[i + 3] != command[i]) ExitProcess(61);
    void *module = GetModuleHandleW(0);
    if (!module || GetModuleFileNameW(module, path, len + 1) != len ||
        GetLastError() != 733) ExitProcess(76);
    struct { unsigned long long before; void *got; unsigned long long after; } result =
        {0x11223344ULL, 0, 0x55667788ULL};
    if (!GetModuleHandleExW(2, 0, &result.got) || result.got != module ||
        !GetModuleHandleExW(2, path, &result.got) || result.got != module ||
        !GetModuleHandleExW(6, (const void *)&check_paths, &result.got) || result.got != module ||
        result.before != 0x11223344ULL || result.after != 0x55667788ULL ||
        GetLastError() != 733) ExitProcess(106);
    if (GetModuleHandleExW(6, &result, &result.got) || result.got || GetLastError() != 126)
        ExitProcess(107);
    result.got = module;
    if (GetModuleHandleExW(6, module, &result.got) || result.got || GetLastError() != 126)
        ExitProcess(108);  /* Origin has no mapped PE header. */
    result.got = module;
    if (GetModuleHandleExW(3, 0, &result.got) || result.got || GetLastError() != 87 ||
        GetModuleHandleExW(2, 0, 0) || GetLastError() != 87) ExitProcess(109);
    path[len] = 0xdddd;
    if (GetModuleFileNameW(0, path, len) != len || GetLastError() != 122 ||
        path[len - 1] || path[len] != 0xdddd ||
        GetModuleFileNameW(0, path, 1) != 1 || path[0] || path[1] != ':')
        ExitProcess(62);
}

static void check_file_attributes(void) {
    SetLastError(734);
    if (GetFileAttributesW(L"D:\\") != 0x10 ||
        GetFileAttributesW(L"\\PASTA/INTERNA") != 0x10 ||
        GetFileAttributesW(L"d:/grande.txt") != 0x21 ||
        GetFileAttributesW(L"PASTA\\INTERNA\\NESTED.TXT") != 0x20 ||
        GetLastError() != 734) ExitProcess(63);
    if (GetFileAttributesW(L"AUSENTE.TXT") != ~0ul || GetLastError() != 2 ||
        GetFileAttributesW(L"D:\\LEIA.TXT\\NO.TXT") != ~0ul || GetLastError() != 3 ||
        GetFileAttributesW(L"C:\\GRANDE.TXT") != ~0ul || GetLastError() != 15 ||
        GetFileAttributesW(L"\\\\" L"somewhere\\SHARE") != ~0ul || GetLastError() != 123 ||
        GetFileAttributesW(L"PASTA\\..\\GRANDE.TXT") != ~0ul || GetLastError() != 123)
        ExitProcess(64);
    unsigned short too_long[65];
    for (unsigned i = 0; i < 64; ++i) too_long[i] = 'A';
    too_long[64] = 0;
    if (GetFileAttributesW(too_long) != ~0ul || GetLastError() != 206 ||
        GetFileAttributesW(0) != ~0ul || GetLastError() != 87) ExitProcess(65);
    struct { uint32 before, data[9], after; } box;
    box.before = 0x12345678;
    box.after = 0x76543210;
    SetLastError(735);
    if (!GetFileAttributesExW(L"D:\\GRANDE.TXT", 0, box.data) ||
        box.data[0] != 0x21 || box.data[7] || box.data[8] != 4097 ||
        box.before != 0x12345678 || box.after != 0x76543210 || GetLastError() != 735)
        ExitProcess(68);
    static const unsigned long long times[] = {133536836972300000ULL, 133537248000000000ULL,
                                               132223968020000000ULL};
    for (unsigned i = 0; i < 3; ++i)
        if (((unsigned long long)box.data[2 + i*2] << 32 | box.data[1 + i*2]) != times[i])
            ExitProcess(69);
    if (GetFileAttributesExW(L"d:/", 1, box.data) || GetLastError() != 87 ||
        GetFileAttributesExW(L"d:/", 0, 0) || GetLastError() != 87 ||
        GetFileAttributesExW(L"AUSENTE.TXT", 0, box.data) || GetLastError() != 2 ||
        box.data[0] != 0x21 || box.data[8] != 4097)
        ExitProcess(70);
    if (!GetFileAttributesExW(L"D:/", 0, box.data) || box.data[0] != 0x10)
        ExitProcess(71);
    for (unsigned i = 1; i < 9; ++i)
        if (box.data[i]) ExitProcess(72);
    /* Twelve requests consume budget. The rest use the root without I/O. */
    for (unsigned i = 0; i < 20; ++i)
        if (GetFileAttributesW(L"D:/") != 0x10) ExitProcess(66);
    if (GetFileAttributesW(L"D:/") != ~0ul || GetLastError() != 170) ExitProcess(67);
}

static void check_utf8(void) {
    static const char text[] = "A\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80";
    static const char invalid[] = "\xe2\x82" "A";
    static const char explicit_null[] = {'X', 0, 'Y'};
    static const unsigned short expected[] = {0x41, 0xe9, 0x20ac, 0xd83d, 0xde00, 0};
    unsigned short out[8];
    for (unsigned i=0;i<8;++i) out[i]=0xdddd;
    SetLastError(725);
    if (MultiByteToWideChar(65001, 8, text, -1, 0, 0) != 6 ||
        MultiByteToWideChar(0, 0, text, sizeof text-1, out, 8) != 5 ||
        GetLastError() != 725 || out[5] != 0xdddd) ExitProcess(36);
    for (unsigned i=0;i<5;++i) if (out[i] != expected[i]) ExitProcess(37);
    if (MultiByteToWideChar(1, 8, text, -1, out, 6) != 6 ||
        out[5] || out[6] != 0xdddd || GetLastError() != 725) ExitProcess(38);
    if (MultiByteToWideChar(3, 0, explicit_null, sizeof explicit_null, out, 8) != 3 ||
        out[0] != 'X' || out[1] || out[2] != 'Y') ExitProcess(39);
    if (MultiByteToWideChar(65001, 8, invalid, sizeof invalid-1, out, 8) ||
        out[0] != 'X' || GetLastError() != 1113 ||
        MultiByteToWideChar(65001, 0, text, -1, out, 1) ||
        out[0] != 'X' || GetLastError() != 122) ExitProcess(40);
    if (MultiByteToWideChar(65001, 0, invalid, sizeof invalid-1, out, 8) != 2 ||
        out[0] != 0xfffd || out[1] != 'A') ExitProcess(41);
    if (MultiByteToWideChar(65001, 1, text, -1, out, 8) || GetLastError() != 1004 ||
        MultiByteToWideChar(1252, 0, text, -1, out, 8) || GetLastError() != 87 ||
        MultiByteToWideChar(65001, 0, text, 4097, out, 8) || GetLastError() != 87)
        ExitProcess(42);
    char reverse[18];
    for (unsigned i=0;i<sizeof reverse;++i) reverse[i]='?';
    SetLastError(726);
    if (WideCharToMultiByte(65001, 0x80, expected, -1, 0, 0, 0, 0) != sizeof text ||
        WideCharToMultiByte(0, 0, expected, 5, reverse, sizeof reverse, 0, 0) != sizeof text-1 ||
        reverse[sizeof text-1] != '?' || GetLastError() != 726) ExitProcess(44);
    for (unsigned i=0;i<sizeof text-1;++i) if (reverse[i] != text[i]) ExitProcess(45);
    if (WideCharToMultiByte(1, 0x80, expected, -1, reverse, sizeof text, 0, 0) != sizeof text ||
        reverse[sizeof text-1] || reverse[sizeof text] != '?' || GetLastError() != 726)
        ExitProcess(46);
    static const unsigned short bad[] = {'B', 0xd800, 'C'};
    if (WideCharToMultiByte(65001, 0x80, bad, 3, reverse, sizeof reverse, 0, 0) ||
        GetLastError() != 1113 || reverse[0] != 'A' ||
        WideCharToMultiByte(65001, 0, expected, -1, reverse, 1, 0, 0) ||
        GetLastError() != 122 || reverse[0] != 'A') ExitProcess(47);
    if (WideCharToMultiByte(3, 0, bad, 3, reverse, sizeof reverse, 0, 0) != 5 ||
        reverse[0] != 'B' || (unsigned char)reverse[1] != 0xef ||
        (unsigned char)reverse[2] != 0xbf || (unsigned char)reverse[3] != 0xbd ||
        reverse[4] != 'C') ExitProcess(48);
    if (WideCharToMultiByte(65001, 1, expected, -1, reverse, sizeof reverse, 0, 0) ||
        GetLastError() != 1004 ||
        WideCharToMultiByte(65001, 0, expected, -1, reverse, sizeof reverse, "?", 0) ||
        GetLastError() != 87 ||
        WideCharToMultiByte(65001, 0, expected, 4097, reverse, sizeof reverse, 0, 0) ||
        GetLastError() != 87) ExitProcess(49);
    unsigned short overlap[4];
    overlap[0] = 0x0041;
    if (MultiByteToWideChar(65001, 0, (const char *)overlap, -1, overlap, 4) ||
        overlap[0] != 0x0041 || GetLastError() != 87 ||
        WideCharToMultiByte(65001, 0, overlap, -1, (char *)overlap, 4, 0, 0) ||
        overlap[0] != 0x0041 || GetLastError() != 87) ExitProcess(43);
}

void win_print(void) {
    if (GetLastError()) ExitProcess(22);
    check_heap();
    SetLastError(715);
    if (GetCurrentProcess() != (void *)-1 || GetCurrentThread() != (void *)-2 ||
        !GetCurrentProcessId() || !GetCurrentThreadId() ||
        GetCurrentProcessId() != GetCurrentProcessId() ||
        GetCurrentThreadId() != GetCurrentThreadId() || GetLastError() != 715) ExitProcess(28);
    struct { uint32 before, status, after; } process = {0x10203040, 0, 0xa0b0c0d0};
    if (!GetExitCodeProcess(GetCurrentProcess(), &process.status) ||
        process.status != 259 || process.before != 0x10203040 ||
        process.after != 0xa0b0c0d0 || GetLastError() != 715) ExitProcess(81);
    if (GetExitCodeProcess(GetCurrentThread(), &process.status) ||
        GetLastError() != 6 || process.status != 259 ||
        GetExitCodeProcess((void *)(unsigned long long)GetCurrentProcessId(), &process.status) ||
        GetLastError() != 6 || process.status != 259 ||
        GetExitCodeProcess(GetCurrentProcess(), 0) || GetLastError() != 87) ExitProcess(82);
    SetLastError(715);
    for (unsigned int feature = 0; feature <= 64; ++feature) {
        int expected = feature == 6 || feature == 9 || feature == 10 || feature == 12;
        if (IsProcessorFeaturePresent(feature) != expected || GetLastError() != 715)
            ExitProcess(186);
    }
    if (IsProcessorFeaturePresent(0xffffffffu) || GetLastError() != 715) ExitProcess(187);
    if (AreFileApisANSI() != 1 || IsThreadAFiber() || GetLastError() != 715) ExitProcess(85);
    struct { unsigned short left, text[6], right; } regional = {0xbeef, {9,9,9,9,9,9}, 0xcafe};
    const uint32 default_lcid = GetUserDefaultLCID();
    if (!IsValidLocale(default_lcid, 2) || !IsValidLocale(0x0400, 2) ||
        !IsValidLocale(0x0800, 2) || IsValidLocale(0x0416, 2) ||
        IsValidLocale(0x7f, 2) || IsValidLocale(0, 2) ||
        IsValidLocale(default_lcid, 1) || IsValidLocale(default_lcid, 3) ||
        IsValidLocale(default_lcid, 0x39) || IsValidLocale(default_lcid, 0) ||
        IsValidLocale(default_lcid, 0x80000002u) || GetLastError() != 715) ExitProcess(110);
    if (default_lcid != 0x0409 || GetLocaleInfoW(default_lcid, 0x5c, (unsigned short *)1, 0) != 6 ||
        GetLocaleInfoW(0x0400, 0x8000005cu, regional.text, 6) != 6 ||
        regional.left != 0xbeef || regional.right != 0xcafe ||
        regional.text[0] != 'e' || regional.text[1] != 'n' || regional.text[2] != '-' ||
        regional.text[3] != 'U' || regional.text[4] != 'S' || regional.text[5] || GetLastError() != 715) ExitProcess(95);
    uint32 number = 0;
    if (GetLocaleInfoW(0x0800, 0x20001004, 0, 0) != 2 ||
        GetLocaleInfoW(default_lcid, 0x20001004, (unsigned short *)&number, 2) != 2 || number != GetACP() ||
        GetLocaleInfoW(default_lcid, 0x20000001, (unsigned short *)&number, 2) != 2 || number != default_lcid ||
        GetLocaleInfoW(default_lcid, 0x000e, regional.text, 2) != 2 || regional.text[0] != '.' || regional.text[1] ||
        GetLocaleInfoW(default_lcid, 0x000f, regional.text, 2) != 2 || regional.text[0] != ',' ||
        GetLastError() != 715) ExitProcess(96);
    if (GetLocaleInfoW(default_lcid, 0x5c, regional.text, 5) || GetLastError() != 122 ||
        regional.text[0] != ',' || regional.text[1] || regional.right != 0xcafe ||
        GetLocaleInfoW(default_lcid, 0x5c, 0, 6) || GetLastError() != 122 ||
        GetLocaleInfoW(default_lcid, 0x5c, regional.text, -1) || GetLastError() != 87 ||
        GetLocaleInfoW(0x0416, 0x5c, regional.text, 6) || GetLastError() != 87 ||
        GetLocaleInfoW(default_lcid, 0x2000005c, regional.text, 6) || GetLastError() != 1004) ExitProcess(97);
    SetLastError(715);
    StartupInfo startup;
    volatile unsigned char *bytes = (volatile unsigned char *)&startup;
    for (unsigned i = 0; i < sizeof startup; ++i) bytes[i] = 0xff;
    GetStartupInfoW(&startup);
    if (startup.cb != sizeof startup || GetLastError() != 715) ExitProcess(29);
    for (unsigned i = 0; i < sizeof startup.tail; ++i)
        if (startup.tail[i]) ExitProcess(30);
    struct { unsigned long long before; SystemInfo info; unsigned long long after; } bounds;
    bounds.before = 0xab12cd34ULL;
    bounds.after = 0x4321abcdULL;
    GetSystemInfo(&bounds.info);
    const SystemInfo *sys = &bounds.info;
    const unsigned long long lo = (unsigned long long)sys->lower;
    const unsigned long long hi = (unsigned long long)sys->upper;
    const unsigned long long stack = (unsigned long long)sys;
    const unsigned long long args = (unsigned long long)GetCommandLineW();
    if (GetLastError() != 715 || bounds.before != 0xab12cd34ULL || bounds.after != 0x4321abcdULL ||
        sys->architecture != 9 || sys->reserved || sys->page_size != 4096 ||
        sys->cpu_mask != 1 || sys->cpu_count != 1 || sys->cpu_type != 8664 ||
        sys->allocation_granularity != 65536 || !sys->cpu_level ||
        lo != 0x00007f8000000000ULL || hi != lo + 0xa10fff || stack > hi || stack < lo ||
        args < lo || args > hi) ExitProcess(31);
    struct { uint32 head; CPInfo cp; uint32 tail; } codepage;
    codepage.head = 0xaa55aa55;
    codepage.tail = 0x55aa55aa;
    SetLastError(719);
    if (GetACP() != 65001 || GetOEMCP() != 65001 || GetLastError() != 719) ExitProcess(32);
    if (GetConsoleOutputCP() != 65001 || IsValidCodePage(65001) != 1 ||
        IsValidCodePage(1252) || IsValidCodePage(0) || IsValidCodePage(1) ||
        IsValidCodePage(2) || IsValidCodePage(3) || IsValidCodePage(65000) ||
        IsValidCodePage(0xffffffffU) || GetLastError() != 719) ExitProcess(77);
    for (unsigned i = 0; i < 4; ++i) {
        static const uint32 supported[] = {0, 1, 3, 65001};
        volatile unsigned char *raw = (volatile unsigned char *)&codepage.cp;
        for (unsigned j = 0; j < sizeof(CPInfo); ++j) raw[j] = 0xff;
        if (!GetCPInfo(supported[i], &codepage.cp) || GetLastError() != 719 ||
            codepage.cp.max != 4 || codepage.cp.fallback[0] != '?' || codepage.cp.fallback[1] ||
            codepage.head != 0xaa55aa55 || codepage.tail != 0x55aa55aa) ExitProcess(33);
        for (unsigned j = 0; j < sizeof(codepage.cp.lead); ++j)
            if (codepage.cp.lead[j]) ExitProcess(34);
    }
    codepage.cp.max = 999;
    if (GetCPInfo(1252, &codepage.cp) || codepage.cp.max != 999 || GetLastError() != 87 ||
        GetCPInfo(65001, 0) || GetLastError() != 87) ExitProcess(35);
    check_utf8();
    check_launch_strings();
    const unsigned short *line = GetCommandLineW();
    if (!line || line != GetCommandLineW() ||
        ((unsigned long long)line >> 21) <= ((unsigned long long)door_win_ro >> 21))
        ExitProcess(11);
    static const char prefix[] = "APPS\\WIN";
    unsigned pos = 0;
    for (; prefix[pos]; ++pos)
        if (line[pos] != (unsigned char)prefix[pos]) ExitProcess(12);
    for (; pos < 32 && line[pos] && line[pos] != ' '; ++pos) {}
    if (pos == 32 || pos < 4 || line[pos - 4] != '.' ||
        line[pos - 3] != 'E' || line[pos - 2] != 'X' || line[pos - 1] != 'E') ExitProcess(13);
    check_paths(line, pos);
    check_file_attributes();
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
    if (initialized != 12345 || zero_tail[0] || zero_tail[ZERO_TAIL_BYTES - 1] ||
        ((unsigned long long)&zero_tail[ZERO_TAIL_BYTES - 1] >> 21) <=
        ((unsigned long long)&zero_tail[0] >> 21)) ExitProcess(7);
#ifdef DOOR_WIN_RELOC_TEST
    if (relocated != &initialized || relocated_tail != &zero_tail[ZERO_TAIL_BYTES - 1]) ExitProcess(9);
    *relocated += 1;
#else
    initialized += 1;
#endif
    zero_tail[0] = 13;
#ifdef DOOR_WIN_RELOC_TEST
    *relocated_tail = 99;
#else
    zero_tail[ZERO_TAIL_BYTES - 1] = 99;
#endif
    if (initialized != 12346 || zero_tail[0] != 13 || zero_tail[ZERO_TAIL_BYTES - 1] != 99)
        ExitProcess(8);
    uint32 n = 9;
    void *const handle = GetStdHandle((uint32)-11);
    void *const unsupported = GetStdHandle((uint32)-12);
    if (!handle || handle == (void *)-1 || unsupported != (void *)-1 || GetLastError() != 87) ExitProcess(1);
    uint32 mode = 999;
    SetLastError(713);
    if (GetFileType(handle) != 2 || GetLastError() != 713 ||
        !GetConsoleMode(handle, &mode) || mode != 3 || GetLastError() != 713) ExitProcess(23);
    mode = 999;
    if (GetFileType(unsupported) != 0 || GetLastError() != 6 ||
        GetConsoleMode(unsupported, &mode) || mode != 999 || GetLastError() != 6 ||
        GetConsoleMode(handle, 0) || GetLastError() != 87) ExitProcess(24);
    if (WriteFile(unsupported, message, sizeof message - 1, &n, 0) || n || GetLastError() != 6)
        ExitProcess(2);
    if (WriteFile(handle, message, sizeof message - 1, &n, &n) || n || GetLastError() != 87)
        ExitProcess(3);
    if (WriteFile(handle, bad, sizeof bad - 1, &n, 0) || n) ExitProcess(4);
    SetLastError(712);
    if (!WriteFile(handle, message, sizeof message - 1, &n, 0) ||
        n != sizeof message - 1 || GetLastError() != 712) ExitProcess(5);
    /* 96 bytes cannot fit after the successful write. The buffer is not read. */
    if (WriteFile(handle, message, 96, &n, 0) || n || GetLastError() != 122) ExitProcess(6);
    static const unsigned short wide[] = {'O', 'L', 0x00c1, ' ', 0x20ac, ' ', 0xd83d, 0xde00, '\n'};
    static const unsigned short bad_wide[] = {'Z', 0xd800};
    static const unsigned short bad_low[] = {0xdc00};
    static const unsigned short bad_control[] = {'\t'};
    static const unsigned short too_wide[] = {
        0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac,
        0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac,
        0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac, 0x20ac
    };
    n = 99;
    if (WriteConsoleW(unsupported, wide, 1, &n, 0) || n || GetLastError() != 6 ||
        WriteConsoleW(handle, wide, 1, &n, &n) || n || GetLastError() != 87 ||
        WriteConsoleW(handle, bad_wide, 2, &n, 0) || n || GetLastError() != 87 ||
        WriteConsoleW(handle, bad_low, 1, 0, 0) || GetLastError() != 87 ||
        WriteConsoleW(handle, bad_control, 1, 0, 0) || GetLastError() != 87) ExitProcess(25);
    if (WriteConsoleW(handle, too_wide, sizeof too_wide / sizeof *too_wide, &n, 0) ||
        n || GetLastError() != 122) ExitProcess(26);
    SetLastError(714);
    if (!WriteConsoleW(handle, wide, 0, 0, 0) ||
        !WriteConsoleW(handle, wide, sizeof wide / sizeof *wide, &n, 0) ||
        n != sizeof wide / sizeof *wide || GetLastError() != 714) ExitProcess(27);
    ExitProcess(status);
}
