/* Synthetic Win64 guest: lexical paths only, independent of FAT contents. */
typedef unsigned long U32;
typedef unsigned short W;
__declspec(dllimport) U32 GetFullPathNameW(const W *, U32, W *, W **);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void *GetModuleHandleW(const W *);
__declspec(dllimport) U32 GetModuleFileNameW(void *, W *, U32);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

static int same(const W *a, const W *b) {
    while (*a == *b) {
        if (!*a) return 1;
        ++a;
        ++b;
    }
    return 0;
}

void win_path(void) {
    W out[67];
    W *part = out;
    out[0] = 'z';
    SetLastError(738);
    if (GetFullPathNameW(L"PASTA/NOFILE.TXT", 0, 0, 0) != 20 ||
        GetFullPathNameW(L"PASTA/NOFILE.TXT", 19, out, &part) != 20 ||
        part != out || out[0] != 'z' || GetLastError() != 738) ExitProcess(105);
    if (GetFullPathNameW(L"PASTA/NOFILE.TXT", 20, out, &part) != 19 ||
        !same(out, L"D:\\PASTA\\NOFILE.TXT") || part != out + 9 ||
        !same(part, L"NOFILE.TXT") || GetLastError() != 738) ExitProcess(106);
    if (GetFullPathNameW(L"d:/", 4, out, &part) != 3 || part ||
        !same(out, L"D:\\")) ExitProcess(107);
    if (GetFullPathNameW(L"/PASTA/", 67, out, &part) != 9 || part ||
        !same(out, L"D:\\PASTA\\")) ExitProcess(108);
    out[0] = 'x'; out[1] = 0;
    if (GetFullPathNameW(out, 67, out, &part) != 4 || part != out + 3 ||
        !same(out, L"D:\\x")) ExitProcess(109);
    if (GetFullPathNameW(L"C:\\BOOT", 67, out, &part) || GetLastError() != 15 ||
        GetFullPathNameW(L"//host/share", 67, out, &part) || GetLastError() != 123 ||
        GetFullPathNameW(L"PASTA/../X", 67, out, &part) || GetLastError() != 123 ||
        GetFullPathNameW(L"", 67, out, 0) || GetLastError() != 123 ||
        GetFullPathNameW(L"x", 5, 0, 0) || GetLastError() != 87 ||
        part != out + 3 || !same(out, L"D:\\x")) ExitProcess(110);
    if (GetFullPathNameW(L"123456789012345678901234567890123456789012345678901234567890123", 67, out, 0) != 66 ||
        out[65] != '3' || out[66] ||
        GetFullPathNameW(L"1234567890123456789012345678901234567890123456789012345678901234", 67, out, 0) ||
        GetLastError() != 206 || out[65] != '3' || out[66]) ExitProcess(111);
    SetLastError(739);
    void *base = GetModuleHandleW(0);
    if (base != (void *)0x00007f8000000000ULL ||
        GetModuleHandleW(L"path.exe") != base ||
        GetModuleHandleW(L"d:\\apps\\path.EXE") != base ||
        GetModuleFileNameW(base, out, 67) != 16 ||
        !same(out, L"D:\\APPS\\PATH.EXE") || GetLastError() != 739) ExitProcess(113);
    if (GetModuleHandleW(L"PATH") || GetLastError() != 126 ||
        GetModuleHandleW(L"PATH.EXE.more") || GetLastError() != 126 ||
        GetModuleHandleW(L"kernel32.dll") || GetLastError() != 126 ||
        GetModuleHandleW(L"C:\\APPS\\PATH.EXE") || GetLastError() != 126)
        ExitProcess(114);
    ExitProcess(112);
}
