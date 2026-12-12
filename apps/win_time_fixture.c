/* Synthetic Win64 guest: deterministic FAT dates for an open virtual file. */
typedef unsigned long U32;
typedef struct { U32 low, high; } FileTime;
__declspec(dllimport) void *CreateFileW(const unsigned short *, U32, U32, void *, U32, U32, void *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int GetFileTime(void *, FileTime *, FileTime *, FileTime *);
__declspec(dllimport) int SetFilePointerEx(void *, long long, long long *, U32);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

static unsigned long long ticks(FileTime time) {
    return (unsigned long long)time.high << 32 | time.low;
}

void win_time(void) {
    void *file = CreateFileW(L"D:/GRANDE.TXT", 0x80000000u, 1, 0, 3, 0, 0);
    if (!file || file == (void *)-1 || !SetFilePointerEx(file, 513, 0, 0)) ExitProcess(99);
    FileTime creation = {0, 0}, access = {0, 0}, write = {0, 0};
    SetLastError(738);
    if (!GetFileTime(file, &creation, &access, &write) ||
        ticks(creation) != 133536836972300000ULL ||
        ticks(access) != 133537248000000000ULL ||
        ticks(write) != 132223968020000000ULL ||
        GetLastError() != 738) ExitProcess(100);
    write.low = write.high = 0;
    if (!GetFileTime(file, 0, 0, &write) || !GetFileTime(file, 0, 0, 0) ||
        ticks(write) != 132223968020000000ULL) ExitProcess(101);
    long long pos = -1;
    if (!SetFilePointerEx(file, 0, &pos, 1) || pos != 513 || !CloseHandle(file)) ExitProcess(102);
    creation.low = creation.high = 0;
    if (GetFileTime(file, &creation, 0, 0) || ticks(creation) || GetLastError() != 6)
        ExitProcess(103);
    ExitProcess(104);
}
