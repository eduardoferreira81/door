/* Synthetic Win64 guest: FileBasicInfo and FileStandardInfo on the read-only FAT16 volume. */
typedef unsigned long U32;
typedef struct {
    long long allocation, eof;
    U32 links;
    unsigned char delete_pending, directory;
} StandardInfo;
_Static_assert(sizeof(StandardInfo) == 24, "Win64 FILE_STANDARD_INFO layout");
typedef struct {
    unsigned long long created, accessed, written, changed;
    U32 attributes, padding;
} BasicInfo;
_Static_assert(sizeof(BasicInfo) == 40, "Win64 FILE_BASIC_INFO layout");
__declspec(dllimport) void *CreateFileW(const unsigned short *, U32, U32, void *, U32, U32, void *);
__declspec(dllimport) int GetFileInformationByHandleEx(void *, int, void *, U32);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) int SetFilePointerEx(void *, long long, long long *, U32);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

void win_file_info(void) {
    struct { StandardInfo info; U32 canary; } out;
    out.canary = 0x1a2b3c4d;
    out.info.eof = -1;
    void *file = CreateFileW(L"D:/GRANDE.TXT", 0x80000000u, 1, 0, 3, 0, 0);
    if (file == (void *)-1 || !SetFilePointerEx(file, 513, 0, 0)) ExitProcess(121);
    if (GetFileInformationByHandleEx(file, 2, &out, sizeof out) || GetLastError() != 50 ||
        GetFileInformationByHandleEx(file, 1, &out, 23) || GetLastError() != 122 ||
        GetFileInformationByHandleEx(file, 1, 0, 24) || GetLastError() != 87 ||
        out.info.eof != -1) ExitProcess(122);
    SetLastError(738);
    if (!GetFileInformationByHandleEx(file, 1, &out, sizeof out) || GetLastError() != 738 ||
        out.info.allocation != 6144 || out.info.eof != 4097 || out.info.links != 1 ||
        out.info.delete_pending || out.info.directory || out.canary != 0x1a2b3c4d)
        ExitProcess(123);
    struct { BasicInfo info; U32 canary; } basic;
    basic.info.created = 17;
    basic.canary = 0xb0023ca4;
    if (GetFileInformationByHandleEx(file, 0, &basic.info, 39) || GetLastError() != 122 ||
        GetFileInformationByHandleEx(file, 0, 0, 40) || GetLastError() != 87 ||
        basic.info.created != 17 || basic.canary != 0xb0023ca4) ExitProcess(137);
    SetLastError(739);
    if (!GetFileInformationByHandleEx(file, 0, &basic.info, sizeof basic) ||
        GetLastError() != 739 || basic.info.created != 133536836972300000ULL ||
        basic.info.accessed != 133537248000000000ULL ||
        basic.info.written != 132223968020000000ULL || basic.info.changed ||
        basic.info.attributes != 0x21 || basic.info.padding ||
        basic.canary != 0xb0023ca4) ExitProcess(138);
    long long pos = -1;
    if (!SetFilePointerEx(file, 0, &pos, 1) || pos != 513 || !CloseHandle(file)) ExitProcess(124);
    if (GetFileInformationByHandleEx(file, 1, &out, 24) || GetLastError() != 6 ||
        out.info.eof != 4097) ExitProcess(125);
    if (GetFileInformationByHandleEx(file, 0, &basic.info, 40) || GetLastError() != 6 ||
        basic.info.created != 133536836972300000ULL || basic.canary != 0xb0023ca4)
        ExitProcess(139);
    file = CreateFileW(L"D:/EMPTY.BIN", 0x80000000u, 1, 0, 3, 0, 0);
    if (file == (void *)-1) ExitProcess(126);
    /* The first metadata query used one of this task's 16 slots. */
    for (unsigned i = 0; i < 15; ++i)
        if (!GetFileInformationByHandleEx(file, 1, &out, 24) || out.info.allocation ||
            out.info.eof || out.info.links != 1) ExitProcess(126);
    if (GetFileInformationByHandleEx(file, 1, &out, 24) || GetLastError() != 170 ||
        !CloseHandle(file) || out.canary != 0x1a2b3c4d) ExitProcess(127);
    ExitProcess(128);
}
