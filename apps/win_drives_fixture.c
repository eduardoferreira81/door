/* Win64 discovers the same private FAT16 namespace from bitmap, names and type. */
typedef unsigned long U32;
typedef unsigned short W;
__declspec(dllimport) U32 GetLogicalDrives(void);
__declspec(dllimport) U32 GetLogicalDriveStringsW(U32, W *);
__declspec(dllimport) unsigned GetDriveTypeW(const W *);
__declspec(dllimport) U32 GetLastError(void);
__declspec(dllimport) void SetLastError(U32);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(U32);

void win_drives(void) {
    W names[6] = {'x', 'x', 'x', 'x', 'x', 'x'};
    SetLastError(738);
    if (GetLogicalDrives() != 8 || GetLogicalDriveStringsW(0, 0) != 5 ||
        GetLogicalDriveStringsW(4, names) != 5 || names[0] != 'x' || names[4] != 'x' ||
        GetLastError() != 738) ExitProcess(137);
    if (GetLogicalDriveStringsW(5, names) != 4 || names[0] != 'D' ||
        names[1] != ':' || names[2] != '\\' || names[3] || names[4] || names[5] != 'x' ||
        GetLastError() != 738) ExitProcess(138);
    if (GetDriveTypeW(names) != 3 || GetDriveTypeW(L"d:\\") != 3 ||
        GetDriveTypeW(0) != 3 || GetLastError() != 738) ExitProcess(139);
    if (GetDriveTypeW(L"C:\\") != 1 || GetDriveTypeW(L"D:") != 1 ||
        GetDriveTypeW(L"D:\\PASTA") != 1 || GetDriveTypeW(L"") != 1 ||
        GetDriveTypeW(L"\\\\host\\share\\") != 1) ExitProcess(140);
    if (GetLogicalDriveStringsW(5, 0) || GetLastError() != 87) ExitProcess(141);
    ExitProcess(144);
}
