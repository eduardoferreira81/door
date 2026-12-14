/* File indices identify short directory entries in the immutable FAT16 volume. */
typedef unsigned long U32;
typedef struct { U32 low, high; } FileTime;
typedef struct {
    U32 attributes;
    FileTime created, accessed, written;
    U32 serial, size_high, size_low, links, index_high, index_low;
} Identity;
_Static_assert(sizeof(Identity) == 52, "BY_HANDLE_FILE_INFORMATION layout");
__declspec(dllimport) void *CreateFileW(const unsigned short *, U32, U32, void *, U32, U32, void *);
__declspec(dllimport) int GetFileInformationByHandle(void *, Identity *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

static void *open(const unsigned short *name) {
    return CreateFileW(name, 0x80000000u, 1, 0, 3, 0, 0);
}
static unsigned long long value(U32 hi, U32 lo) {
    return (unsigned long long)hi << 32 | lo;
}
static unsigned long long index_of(const Identity *info) {
    return value(info->index_high, info->index_low);
}
void win_identity(void) {
    struct { Identity info; U32 canary; } out;
    out.canary = 0x100001;
    void *file = open(L"D:/GRANDE.TXT");
    if (file == (void *)-1) ExitProcess(129);
    SetLastError(738);
    if (!GetFileInformationByHandle(file, &out.info) || GetLastError() != 738 ||
        out.info.attributes != 0x21 || out.info.serial != 0x2468ace0 ||
        out.info.size_high || out.info.size_low != 4097 || out.info.links != 1 ||
        value(out.info.created.high, out.info.created.low) != 133536836972300000ULL ||
        value(out.info.accessed.high, out.info.accessed.low) != 133537248000000000ULL ||
        value(out.info.written.high, out.info.written.low) != 132223968020000000ULL ||
        out.canary != 0x100001) ExitProcess(130);
    const unsigned long long original = index_of(&out.info);
    if (!original || GetFileInformationByHandle(file, 0) || GetLastError() != 87 ||
        !CloseHandle(file) || GetFileInformationByHandle(file, &out.info) || GetLastError() != 6 ||
        index_of(&out.info) != original) ExitProcess(131);
    file = open(L"grande.txt");
    if (file == (void *)-1 || !GetFileInformationByHandle(file, &out.info) ||
        index_of(&out.info) != original || !CloseHandle(file)) ExitProcess(132);
    file = open(L"EMPTY.BIN");
    if (file == (void *)-1 || !GetFileInformationByHandle(file, &out.info) ||
        out.info.size_low || index_of(&out.info) == original || !CloseHandle(file)) ExitProcess(133);
    const unsigned long long empty = index_of(&out.info);
    file = open(L"EMPTY2.BIN");
    if (file == (void *)-1 || !GetFileInformationByHandle(file, &out.info) ||
        out.info.size_low || index_of(&out.info) == empty || !CloseHandle(file)) ExitProcess(134);
    file = open(L"D:/PASTA/INTERNA/NESTED.TXT");
    if (file == (void *)-1 || !GetFileInformationByHandle(file, &out.info) ||
        out.info.size_low != 15 || out.info.serial != 0x2468ace0 ||
        index_of(&out.info) <= empty || !CloseHandle(file)) ExitProcess(135);
    ExitProcess(136);
}
