#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t attrs, created[2], accessed[2], modified[2], high, low, reserved[2];
    uint16_t name[260], short_name[14];
} FindData;
_Static_assert(sizeof(FindData) == 592 && offsetof(FindData, name) == 44, "Win64 search ABI");
#define WIN __declspec(dllimport)
WIN uintptr_t FindFirstFileW(const wchar_t *, FindData *);
WIN uintptr_t FindFirstFileExW(const wchar_t *, uint32_t, FindData *, uint32_t, void *, uint32_t);
WIN int FindNextFileW(uintptr_t, FindData *);
WIN int FindClose(uintptr_t);
WIN uint32_t GetLastError(void);
WIN int CloseHandle(uintptr_t);
WIN uintptr_t CreateFileW(const wchar_t *, uint32_t, uint32_t, void *, uint32_t, uint32_t, uintptr_t);
WIN void ExitProcess(uint32_t);

static int is_name(const volatile uint16_t *a, const wchar_t *b) {
    for (unsigned i = 0; i < 13; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

void win_find(void) {
    FindData data;
    for (unsigned i = 0; i < 14; ++i) ((volatile uint16_t *)data.short_name)[i] = 0xbabe;
    uintptr_t bad = FindFirstFileW(L"D:\\*.ZZZ", &data);
    if (bad != UINTPTR_MAX || GetLastError() != 2 || data.short_name[13] != 0xbabe) ExitProcess(153);
    bad = FindFirstFileW(L"C:\\*.TXT", &data);
    if (bad != UINTPTR_MAX || GetLastError() != 15) ExitProcess(154);
    bad = FindFirstFileW(L"D:\\PASTA\\..\\*.TXT", &data);
    if (bad != UINTPTR_MAX || GetLastError() != 123) ExitProcess(155);
    bad = FindFirstFileW(L"D:\\MISSING\\*.TXT", &data);
    if (bad != UINTPTR_MAX || GetLastError() != 3) ExitProcess(167);
    bad = FindFirstFileW(L"D:\\*.TXT", NULL);
    if (bad != UINTPTR_MAX || GetLastError() != 87) ExitProcess(168);
    uintptr_t exact = FindFirstFileW(L"d:/grande.txt", &data);
    if (exact == UINTPTR_MAX || !is_name(data.name, L"GRANDE.TXT") ||
        data.low != 4097 || data.high || (data.attrs & 0x21) != 0x21 ||
        !(data.created[0] | data.created[1]) || !(data.modified[0] | data.modified[1]) ||
        data.reserved[0] || data.reserved[1]) ExitProcess(156);
    for (unsigned i = 11; i < 260; ++i) if (data.name[i]) ExitProcess(157);
    for (unsigned i = 0; i < 14; ++i) if (data.short_name[i]) ExitProcess(158);
    if (CloseHandle(exact) || GetLastError() != 6) ExitProcess(159);
    const uintptr_t file = CreateFileW(L"D:\\LEIA.TXT", 0x80000000u, 1, NULL, 3, 0, 0);
    if (file == UINTPTR_MAX || FindClose(file) || GetLastError() != 6 || !CloseHandle(file)) ExitProcess(160);
    if (FindNextFileW(exact, &data) || GetLastError() != 18 ||
        !is_name(data.name, L"GRANDE.TXT") || FindNextFileW(exact, &data) ||
        GetLastError() != 18 || !FindClose(exact) ||
        FindClose(exact) || GetLastError() != 6) ExitProcess(161);
    const uintptr_t glob = FindFirstFileExW(L"*.txt", 1, &data, 0, NULL, 0);
    if (glob == UINTPTR_MAX || glob == exact) ExitProcess(162);
    for (unsigned i = 0; i < 14; ++i) if (data.short_name[i]) ExitProcess(169);
    const uint16_t initial = data.name[0];
    if (FindFirstFileExW(L"*.txt", 2, &data, 0, NULL, 0) != UINTPTR_MAX || GetLastError() != 87 ||
        FindFirstFileExW(L"*.txt", 1, &data, 1, NULL, 0) != UINTPTR_MAX || GetLastError() != 87 ||
        FindFirstFileExW(L"*.txt", 1, &data, 0, &data, 0) != UINTPTR_MAX || GetLastError() != 87 ||
        FindFirstFileExW(L"*.txt", 1, &data, 0, NULL, 2) != UINTPTR_MAX || GetLastError() != 87 ||
        FindFirstFileExW(L"*.txt", 0, NULL, 0, NULL, 0) != UINTPTR_MAX || GetLastError() != 87 ||
        data.name[0] != initial) ExitProcess(170);
    unsigned seen = 0, count = 0;
    do {
        if (++count > 2) ExitProcess(163);
        if (is_name(data.name, L"LEIA.TXT")) seen |= 1;
        else if (is_name(data.name, L"GRANDE.TXT")) seen |= 2;
        else ExitProcess(164);
    } while (FindNextFileW(glob, &data));
    if (seen != 3 || GetLastError() != 18 || !FindClose(glob)) ExitProcess(165);
    const uintptr_t nested = FindFirstFileExW(L"D:\\PASTA\\INTERNA\\N?ST*.T?T", 0, &data, 0, NULL, 0);
    if (nested == UINTPTR_MAX || !is_name(data.name, L"NESTED.TXT") || data.low != 15 ||
        FindNextFileW(exact, &data) || GetLastError() != 6) ExitProcess(166);
    /* Deliberately leave a search active. QEMU runs this program twice. */
    ExitProcess(152);
}
