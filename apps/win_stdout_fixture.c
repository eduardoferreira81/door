/* Synthetic Win64 console consumer; no CRT or Windows SDK dependencies. */
typedef unsigned long uint32;
_Static_assert(sizeof(uint32) == 4, "Windows DWORD size");

__declspec(dllimport) void *GetStdHandle(uint32 selector);
__declspec(dllimport) int WriteFile(void *handle, const void *buffer, uint32 count,
                                    uint32 *written, void *overlapped);
__declspec(dllimport) __declspec(noreturn) void ExitProcess(uint32 status);

void win_print(void) {
    static const char message[] = "OLA PELA INTERFACE WIN32\n";
    static const char bad[] = "NAO IMPRIMIR\t\n";
    uint32 n = 9;
    void *const handle = GetStdHandle((uint32)-11);
    void *const unsupported = GetStdHandle((uint32)-12);
    if (!handle || handle == (void *)-1 || unsupported != (void *)-1) ExitProcess(1);
    if (WriteFile(unsupported, message, sizeof message - 1, &n, 0) || n)
        ExitProcess(2);
    if (WriteFile(handle, message, sizeof message - 1, &n, &n) || n)
        ExitProcess(3);
    if (WriteFile(handle, bad, sizeof bad - 1, &n, 0) || n) ExitProcess(4);
    if (!WriteFile(handle, message, sizeof message - 1, &n, 0) ||
        n != sizeof message - 1) ExitProcess(5);
    /* 96 bytes cannot fit after the successful write. The buffer is not read. */
    if (WriteFile(handle, message, 96, &n, 0) || n) ExitProcess(6);
    ExitProcess(74);
}
