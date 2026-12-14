/* A separate task keeps file I/O tests within the normal scheduler deadline. */
typedef unsigned long uint32;
__declspec(dllimport) void *CreateFileW(const unsigned short *, uint32, uint32, void *, uint32, uint32, void *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) uint32 GetFileType(void *);
__declspec(dllimport) int GetConsoleMode(void *, uint32 *);
__declspec(dllimport) uint32 GetLastError(void);
__declspec(dllimport) void SetLastError(uint32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(uint32 status);

static void check_file_handles(void) {
    void *const invalid = (void *)-1;
    const uint32 read = 0x80000000ul;
    SetLastError(736);
    void *first = CreateFileW(L"D:\\GRANDE.TXT", read, 1, 0, 3, 0x80, 0);
    if (!first || first == invalid || GetFileType(first) != 1 || GetLastError() != 736 ||
        CreateFileW(L"LEIA.TXT", read, 0, 0, 3, 0, 0) != invalid || GetLastError() != 170)
        ExitProcess(76);
    uint32 console_mode = 999;
    if (GetConsoleMode(first, &console_mode) || GetLastError() != 6 || console_mode != 999 ||
        GetFileType((void *)((unsigned long long)first | (1ull << 32))) || GetLastError() != 6 ||
        CloseHandle((void *)((unsigned long long)first | (1ull << 32))) || GetLastError() != 6 ||
        !CloseHandle(first) || GetFileType(first) || GetLastError() != 6 ||
        CloseHandle(first) || GetLastError() != 6)
        ExitProcess(77);
    void *second = CreateFileW(L"PASTA/INTERNA/NESTED.TXT", read, 0, 0, 3, 0, 0);
    if (!second || second == invalid || second == first || GetFileType(second) != 1 ||
        GetFileType(first) || GetLastError() != 6 || CloseHandle(first) || GetLastError() != 6 || !CloseHandle(second))
        ExitProcess(78);
    if (CreateFileW(L"GRANDE.TXT", 0x40000000ul, 0, 0, 3, 0, 0) != invalid || GetLastError() != 5 ||
        CreateFileW(L"GRANDE.TXT", read, 0, 0, 2, 0, 0) != invalid || GetLastError() != 5 ||
        CreateFileW(L"GRANDE.TXT", read, 2, 0, 3, 0, 0) != invalid || GetLastError() != 87 ||
        CreateFileW(L"GRANDE.TXT", read, 1, 0, 3, 0x40000000ul, 0) != invalid || GetLastError() != 87)
        ExitProcess(79);
    if (CreateFileW(L"D:/", read, 0, 0, 3, 0, 0) != invalid || GetLastError() != 5 ||
        CreateFileW(L"PASTA", read, 0, 0, 3, 0, 0) != invalid || GetLastError() != 5 ||
        CreateFileW(L"AUSENTE.TXT", read, 0, 0, 3, 0, 0) != invalid || GetLastError() != 2 ||
        CreateFileW(L"C:/GRANDE.TXT", read, 0, 0, 3, 0, 0) != invalid || GetLastError() != 15)
        ExitProcess(80);
    /* Deliberately leave one handle open; the next launch must start clean. */
    void *left = CreateFileW(L"LEIA.TXT", read, 1, 0, 3, 0, 0);
    if (!left || left == invalid) ExitProcess(81);
}

void win_handles(void) {
    check_file_handles();
    ExitProcess(82);
}
