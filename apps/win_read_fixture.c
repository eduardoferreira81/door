/* Separate Win64 task exercising only bounded reads on the FAT16 fixture. */
typedef unsigned long uint32;
__declspec(dllimport) void *CreateFileW(const unsigned short *, uint32, uint32, void *, uint32, uint32, void *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int ReadFile(void *, void *, uint32, uint32 *, const void *);
__declspec(dllimport) uint32 GetLastError(void);
__declspec(dllimport) void SetLastError(uint32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(uint32);

static unsigned char expected(unsigned i) {
    return (unsigned char)(i * 29u + 7u);
}

void win_read(void) {
    void *const invalid = (void *)-1;
    unsigned char b[130];
    uint32 got = 999;
    void *file = CreateFileW(L"D:/READTEST.BIN", 0x80000000ul, 1, 0, 3, 0, 0);
    if (!file || file == invalid) ExitProcess(83);
    if (ReadFile(file, b, 129, &got, 0) || got || GetLastError() != 87)
        ExitProcess(84);
    got = 999;
    if (ReadFile(file, b, 1, &got, &got) || got || GetLastError() != 87 ||
        !ReadFile(file, 0, 0, &got, 0) || got) ExitProcess(85);
    unsigned offset = 0;
    SetLastError(737);
    while (offset < 530) {
        const uint32 ask = offset ? 128 : 127;
        const uint32 n = 530 - offset < ask ? 530 - offset : ask;
        b[0] = 0x55;
        b[1 + n] = 0xaa;
        got = 999;
        if (!ReadFile(file, b + 1, ask, &got, 0) || got != n ||
            b[0] != 0x55 || b[1 + n] != 0xaa || GetLastError() != 737)
            ExitProcess(86);
        for (unsigned i = 0; i < n; ++i)
            if (b[1 + i] != expected(offset + i)) ExitProcess(87);
        offset += n;
    }
    b[0] = 0x55;
    if (!ReadFile(file, b, 1, &got, 0) || got || b[0] != 0x55 ||
        !CloseHandle(file) || ReadFile(file, b, 1, &got, 0) || got || GetLastError() != 6)
        ExitProcess(88);
    file = CreateFileW(L"READTEST.BIN", 0x80000000ul, 0, 0, 3, 0, 0);
    if (!file || file == invalid || !ReadFile(file, b, 1, &got, 0) || got != 1 ||
        b[0] != expected(0) || !CloseHandle(file))
        ExitProcess(89);
    ExitProcess(90);
}
