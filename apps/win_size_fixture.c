/* Legacy Win64 size query, deliberately not importing GetFileSizeEx. */
typedef unsigned long U32;
__declspec(dllimport) void *CreateFileW(const unsigned short *, U32, U32, void *, U32, U32, void *);
__declspec(dllimport) U32 GetFileSize(void *, U32 *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int SetFilePointerEx(void *, long long, long long *, U32);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

void win_size(void) {
    void *file = CreateFileW(L"D:/READTEST.BIN", 0x80000000u, 1, 0, 3, 0, 0);
    if (file == (void *)-1 || !SetFilePointerEx(file, 513, 0, 0)) ExitProcess(114);
    U32 high = 1;
    SetLastError(738);
    if (GetFileSize(file, 0) != 530 || GetFileSize(file, &high) != 530 ||
        high || GetLastError() != 738) ExitProcess(115);
    long long pos = -1;
    if (!SetFilePointerEx(file, 0, &pos, 1) || pos != 513 || !CloseHandle(file))
        ExitProcess(116);
    high = 0x12345678u;
    if (GetFileSize(file, &high) != 0xffffffffu || GetLastError() != 6 ||
        high != 0x12345678u) ExitProcess(117);
    if (GetFileSize(0, 0) != 0xffffffffu || GetLastError() != 6) ExitProcess(118);
    file = CreateFileW(L"D:/EMPTY.BIN", 0x80000000u, 1, 0, 3, 0, 0);
    if (file == (void *)-1 || GetFileSize(file, &high) || high || !CloseHandle(file))
        ExitProcess(119);
    ExitProcess(120);
}
