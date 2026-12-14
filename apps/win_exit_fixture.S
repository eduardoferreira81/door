/* Synthetic import library and a PE consumer; no Windows binaries are used. */
    .text
#ifdef DOOR_WIN_IMPORT_PROVIDER
    .globl ExitProcess
ExitProcess:
    ud2
    .globl GetStdHandle
GetStdHandle:
    ud2
    .globl WriteFile
WriteFile:
    ud2
    .globl GetCommandLineW
GetCommandLineW:
    ud2
    .globl GetProcessHeap
GetProcessHeap:
    ud2
    .globl HeapAlloc
HeapAlloc:
    ud2
    .globl HeapReAlloc
HeapReAlloc:
    ud2
    .globl HeapCompact
HeapCompact:
    ud2
    .globl HeapValidate
HeapValidate:
    ud2
    .globl HeapSize
HeapSize:
    ud2
    .globl HeapFree
HeapFree:
    ud2
    .globl GetLastError
GetLastError:
    ud2
    .globl SetLastError
SetLastError:
    ud2
    .globl GetFileType
GetFileType:
    ud2
    .globl GetConsoleMode
GetConsoleMode:
    ud2
    .globl WriteConsoleW
WriteConsoleW:
    ud2
    .globl GetCurrentProcess
GetCurrentProcess:
    ud2
    .globl GetExitCodeProcess
GetExitCodeProcess:
    ud2
    .globl GetCurrentProcessId
GetCurrentProcessId:
    ud2
    .globl GetCurrentThread
GetCurrentThread:
    ud2
    .globl GetCurrentThreadId
GetCurrentThreadId:
    ud2
    .globl AreFileApisANSI
AreFileApisANSI:
    ud2
    .globl GetUserDefaultLCID
GetUserDefaultLCID:
    ud2
    .globl IsValidLocale
IsValidLocale:
    ud2
    .globl GetLocaleInfoW
GetLocaleInfoW:
    ud2
    .globl IsThreadAFiber
IsThreadAFiber:
    ud2
    .globl GetStartupInfoW
GetStartupInfoW:
    ud2
    .globl GetSystemInfo
GetSystemInfo:
    ud2
    .globl GetConsoleOutputCP
GetConsoleOutputCP:
    ret
    .globl IsValidCodePage
IsValidCodePage:
    ret
    .globl GetACP
GetACP:
    ud2
    .globl GetOEMCP
GetOEMCP:
    ud2
    .globl GetCPInfo
GetCPInfo:
    ud2
    .globl MultiByteToWideChar
MultiByteToWideChar:
    ud2
    .globl WideCharToMultiByte
WideCharToMultiByte:
    ud2
    .globl GetCommandLineA
GetCommandLineA:
    ud2
    .globl GetEnvironmentStringsW
GetEnvironmentStringsW:
    ud2
    .globl FreeEnvironmentStringsW
FreeEnvironmentStringsW:
    ud2
    .globl GetCurrentDirectoryW
GetCurrentDirectoryW:
    ud2
    .globl GetModuleHandleW
GetModuleHandleW:
    ud2
    .globl GetModuleHandleExW
GetModuleHandleExW:
    ud2
    .globl GetModuleFileNameW
GetModuleFileNameW:
    ud2
    .globl GetFileAttributesW
GetFileAttributesW:
    ud2
    .globl GetFileAttributesExW
GetFileAttributesExW:
    ud2
    .globl CreateFileW
CreateFileW:
    ud2
    .globl CloseHandle
CloseHandle:
    ud2
    .globl ReadFile
ReadFile:
    ud2
    .globl GetFileSizeEx
GetFileSizeEx:
    ud2
    .globl SetFilePointerEx
SetFilePointerEx:
    ud2
    .globl GetFileTime
GetFileTime:
    ud2
    .globl FileTimeToSystemTime
FileTimeToSystemTime:
    ud2
    .globl SystemTimeToFileTime
SystemTimeToFileTime:
    ud2
    .globl GetFullPathNameW
GetFullPathNameW:
    ud2
    .globl GetFileSize
GetFileSize:
    ud2
    .globl GetFileInformationByHandleEx
GetFileInformationByHandleEx:
    ud2
    .globl GetFileInformationByHandle
GetFileInformationByHandle:
    ud2
    .globl GetDriveTypeW
GetDriveTypeW:
    ud2
    .globl GetLogicalDrives
GetLogicalDrives:
    ud2
    .globl GetLogicalDriveStringsW
GetLogicalDriveStringsW:
    ud2
    .globl FindFirstFileW
FindFirstFileW:
    ud2
    .globl FindFirstFileExW
FindFirstFileExW:
    ud2
    .globl FindNextFileW
FindNextFileW:
    ud2
    .globl FindClose
FindClose:
    ud2
#else
    .globl win_probe
win_probe:
    /* ABI entry has RSP == 8 mod 16 and writable home slots above it. */
    movq %rsp, %rax
    andl $15, %eax
    cmpl $8, %eax
    jne .Lwin_bad_entry
    movq $0, 32(%rsp)
    subq $40, %rsp
    movl $305419896, %ecx
    callq *__imp_ExitProcess(%rip)
.Lwin_bad_entry:
    ud2
#endif

    .globl SystemTimeToTzSpecificLocalTime
SystemTimeToTzSpecificLocalTime:
    ud2
    .globl GetTimeZoneInformation
GetTimeZoneInformation:
    ud2
    .globl CompareFileTime
CompareFileTime:
    ud2
    /* Linker-only export: the loader binds the real guest implementation. */
    .globl GetDateFormatW
GetDateFormatW:
    ud2
    .globl IsProcessorFeaturePresent
IsProcessorFeaturePresent:
    ud2
    .globl GetTimeFormatW
GetTimeFormatW:
    ud2
