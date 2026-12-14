/* Synthetic Win64 guest: file size and cursor arithmetic on the read-only volume. */
typedef unsigned long U32;
typedef long long I64;
__declspec(dllimport) void *CreateFileW(const unsigned short *, U32, U32, void *, U32, U32, void *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int ReadFile(void *, void *, U32, U32 *, const void *);
__declspec(dllimport) int GetFileSizeEx(void *, I64 *);
__declspec(dllimport) int SetFilePointerEx(void *, I64, I64 *, U32);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

static unsigned char expected(unsigned i) { return (unsigned char)(i * 29u + 7u); }

void win_seek(void) {
    const I64 max = 0x7fffffffffffffffLL;
    const U32 begin = 0, current = 1, end = 2;
    void *file = CreateFileW(L"D:/READTEST.BIN", 0x80000000u, 1, 0, 3, 0, 0);
    if (!file || file == (void *)-1) ExitProcess(91);
    I64 pos = -1, size = -1;
    SetLastError(738);
    if (!SetFilePointerEx(file, 513, &pos, begin) || pos != 513 ||
        !GetFileSizeEx(file, &size) || size != 530 ||
        !SetFilePointerEx(file, 0, &pos, current) || pos != 513 || GetLastError() != 738)
        ExitProcess(92);

    unsigned char data[2] = {0, 0};
    U32 got = 0;
    if (!ReadFile(file, data, 1, &got, 0) || got != 1 || data[0] != expected(513) ||
        !SetFilePointerEx(file, -3, &pos, current) || pos != 511 ||
        !ReadFile(file, data, 2, &got, 0) || got != 2 ||
        data[0] != expected(511) || data[1] != expected(512))
        ExitProcess(93);
    if (!SetFilePointerEx(file, -1, &pos, end) || pos != 529 ||
        !ReadFile(file, data, 2, &got, 0) || got != 1 || data[0] != expected(529) ||
        !SetFilePointerEx(file, 0, &pos, current) || pos != 530)
        ExitProcess(94);

    pos = 1234;
    if (SetFilePointerEx(file, -531, &pos, end) || GetLastError() != 131 || pos != 1234 ||
        SetFilePointerEx(file, -max - 1, &pos, current) || GetLastError() != 131 || pos != 1234 ||
        SetFilePointerEx(file, 0, &pos, 3) || GetLastError() != 87 || pos != 1234 ||
        !SetFilePointerEx(file, 0, &pos, current) || pos != 530)
        ExitProcess(95);
    if (!SetFilePointerEx(file, max, 0, begin) ||
        SetFilePointerEx(file, 1, &pos, current) || GetLastError() != 87 || pos != 530 ||
        !SetFilePointerEx(file, 0, &pos, current) || pos != max ||
        !ReadFile(file, data, 1, &got, 0) || got ||
        !GetFileSizeEx(file, &size) || size != 530)
        ExitProcess(96);
    if (!CloseHandle(file) || GetFileSizeEx(file, &size) || GetLastError() != 6 ||
        SetFilePointerEx(file, 0, &pos, begin) || GetLastError() != 6 ||
        size != 530 || pos != max)
        ExitProcess(97);
    ExitProcess(98);
}
