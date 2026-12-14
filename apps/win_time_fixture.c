/* Synthetic Win64 guest: deterministic FAT dates for an open virtual file. */
typedef unsigned long U32;
typedef struct { U32 low, high; } FileTime;
typedef struct {
    unsigned short year, month, week, day, hour, minute, second, millisecond;
} SystemTime;
typedef struct {
    long bias;
    unsigned short standard_name[32];
    SystemTime standard_date;
    long standard_bias;
    unsigned short daylight_name[32];
    SystemTime daylight_date;
    long daylight_bias;
} TimeZoneInformation;
_Static_assert(sizeof(TimeZoneInformation) == 172, "Win64 TIME_ZONE_INFORMATION size");
__declspec(dllimport) U32 GetTimeZoneInformation(TimeZoneInformation *);
__declspec(dllimport) int SystemTimeToTzSpecificLocalTime(const TimeZoneInformation *, const SystemTime *, SystemTime *);
__declspec(dllimport) int GetDateFormatW(U32, U32, const SystemTime *, const unsigned short *, unsigned short *, int);
__declspec(dllimport) int GetTimeFormatW(U32, U32, const SystemTime *, const unsigned short *, unsigned short *, int);
__declspec(dllimport) long CompareFileTime(const FileTime *, const FileTime *);
__declspec(dllimport) int FileTimeToSystemTime(const FileTime *, SystemTime *);
__declspec(dllimport) int SystemTimeToFileTime(const SystemTime *, FileTime *);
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

static FileTime filetime(unsigned long long v) {
    return (FileTime){(U32)v, (U32)(v >> 32)};
}

static int same(SystemTime s, unsigned y, unsigned m, unsigned w, unsigned d,
                unsigned hh, unsigned mm, unsigned sec, unsigned ms) {
    return s.year == y && s.month == m && s.week == w && s.day == d &&
           s.hour == hh && s.minute == mm && s.second == sec && s.millisecond == ms;
}

static int same_string(const unsigned short *a, const unsigned short *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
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
    SystemTime sys;
    const FileTime epoch = filetime(0), century = filetime(157521023981234560ULL);
    const FileTime invalid = filetime(0x8000000000000000ULL);
    SetLastError(729);
    if (!FileTimeToSystemTime(&epoch, &sys) || !same(sys,1601,1,1,1,0,0,0,0) ||
        !FileTimeToSystemTime(&access, &sys) || !same(sys,2024,3,5,1,0,0,0,0) ||
        !FileTimeToSystemTime(&century, &sys) || !same(sys,2100,3,1,1,23,59,58,123) ||
        GetLastError() != 729) ExitProcess(105);
    const FileTime leap = filetime(125963423981234560ULL);
    if (!FileTimeToSystemTime(&leap, &sys) || !same(sys,2000,2,2,29,23,59,58,123)) ExitProcess(106);
    if (FileTimeToSystemTime(&invalid, &sys) || GetLastError() != 87 ||
        !same(sys,2000,2,2,29,23,59,58,123) ||
        FileTimeToSystemTime(0, &sys) || FileTimeToSystemTime(&epoch, 0) ||
        GetLastError() != 87 || !same(sys,2000,2,2,29,23,59,58,123)) ExitProcess(107);
    FileTime back = filetime(17);
    sys.week = 0xffff; /* ignored even when outside the valid day-of-week range */
    SetLastError(721);
    if (!SystemTimeToFileTime(&sys, &back) || ticks(back) != 125963423981230000ULL ||
        GetLastError() != 721) ExitProcess(108);
    sys.year = 2100; /* not a leap year */
    if (SystemTimeToFileTime(&sys, &back) || GetLastError() != 87 ||
        ticks(back) != 125963423981230000ULL) ExitProcess(109);
    sys = (SystemTime){1601,1,6,1,0,0,0,0};
    if (!SystemTimeToFileTime(&sys, &back) || ticks(back)) ExitProcess(110);
    sys.second = 60;
    if (SystemTimeToFileTime(&sys, &back) || SystemTimeToFileTime(0, &back) ||
        SystemTimeToFileTime(&sys, 0) || ticks(back) || GetLastError() != 87) ExitProcess(111);
    const FileTime before_carry = filetime(0x00000001ffffffffULL);
    const FileTime after_carry = filetime(0x0000000200000000ULL);
    const FileTime one_tick_later = filetime(0x0000000200000001ULL);
    const FileTime same_time = filetime(ticks(after_carry));
    SetLastError(719);
    if (CompareFileTime(&creation, &creation) != 0 ||
        CompareFileTime(&write, &access) != -1 ||
        CompareFileTime(&access, &write) != 1 ||
        CompareFileTime(&before_carry, &after_carry) != -1 ||
        CompareFileTime(&one_tick_later, &after_carry) != 1 ||
        CompareFileTime(&same_time, &after_carry) != 0 ||
        GetLastError() != 719) ExitProcess(113);
    if (CompareFileTime(0, &access) || CompareFileTime(&access, 0) ||
        GetLastError() != 87) ExitProcess(114);
    struct { U32 head; TimeZoneInformation info; U32 tail; } zone;
    zone.head = 0xbaadf00du;
    zone.tail = 0x12345678u;
    volatile unsigned char *zone_bytes = (volatile unsigned char *)&zone.info;
    for (unsigned i = 0; i < sizeof zone.info; ++i) zone_bytes[i] = 0xa5;
    SetLastError(718);
    if (GetTimeZoneInformation(&zone.info) != 0 || GetLastError() != 718 ||
        zone.head != 0xbaadf00du || zone.tail != 0x12345678u) ExitProcess(115);
    for (unsigned i = 0; i < sizeof zone.info; ++i) {
        const unsigned expected = i == 4 ? 'U' : i == 6 ? 'T' : i == 8 ? 'C' : 0;
        if (zone_bytes[i] != expected) ExitProcess(116);
    }
    if (GetTimeZoneInformation(0) != ~0ul || GetLastError() != 87)
        ExitProcess(117);
    SetLastError(717);
    sys = (SystemTime){2024,1,0xffff,1,0,30,5,12};
    zone.info.bias = 60;
    if (!SystemTimeToTzSpecificLocalTime(&zone.info, &sys, &sys) ||
        !same(sys,2023,12,0,31,23,30,5,12) || GetLastError() != 717) ExitProcess(118);
    sys = (SystemTime){2024,2,0xffff,29,23,45,2,123};
    zone.info.bias = -30;
    if (!SystemTimeToTzSpecificLocalTime(&zone.info, &sys, &sys) ||
        !same(sys,2024,3,5,1,0,15,2,123) ||
        !SystemTimeToTzSpecificLocalTime(0, &sys, &sys) ||
        !same(sys,2024,3,5,1,0,15,2,123) || GetLastError() != 717) ExitProcess(119);
    const SystemTime minimum = {1601,1,0,1,0,0,0,0}, maximum = {30827,12,0,31,23,59,59,999};
    zone.info.bias = 1;
    if (SystemTimeToTzSpecificLocalTime(&zone.info, &minimum, &sys) ||
        !same(sys,2024,3,5,1,0,15,2,123) || GetLastError() != 87) ExitProcess(120);
    zone.info.bias = -1;
    if (SystemTimeToTzSpecificLocalTime(&zone.info, &maximum, &sys) ||
        GetLastError() != 87 || !same(sys,2024,3,5,1,0,15,2,123)) ExitProcess(121);
    zone.info.daylight_date.month = 3;
    if (SystemTimeToTzSpecificLocalTime(&zone.info, &minimum, &sys) ||
        SystemTimeToTzSpecificLocalTime(0, 0, &sys) ||
        SystemTimeToTzSpecificLocalTime(0, &minimum, 0) ||
        GetLastError() != 87 || !same(sys,2024,3,5,1,0,15,2,123)) ExitProcess(122);
    unsigned short display[13];
    for (unsigned i = 0; i < 13; ++i) display[i] = 0xa5a5;
    const SystemTime feb29 = {2000,2,0xffff,29,0xffff,0xffff,0xffff,0xffff};
    const SystemTime bad_feb29 = {2100,2,0,29,0,0,0,0};
    SetLastError(716);
    if (GetDateFormatW(0x409, 0, &feb29, 0, 0, 0) != 10 ||
        GetDateFormatW(0x400, 1, &feb29, 0, display, 0) != 10 ||
        display[0] != 0xa5a5 || GetLastError() != 716) ExitProcess(123);
    if (GetDateFormatW(0x409, 0, &feb29, 0, display, 9) || GetLastError() != 122 ||
        display[0] != 0xa5a5) ExitProcess(124);
    SetLastError(715);
    if (GetDateFormatW(0x800, 1, &feb29, 0, display, 10) != 10 ||
        !same_string(display, L"2/29/2000") || display[10] != 0xa5a5 ||
        GetLastError() != 715) ExitProcess(125);
    if (GetDateFormatW(0x409, 1, &maximum, 0, display, 12) != 12 ||
        !same_string(display, L"12/31/30827") || display[12] != 0xa5a5) ExitProcess(126);
    if (GetDateFormatW(0x409, 0, &bad_feb29, 0, display, 12) ||
        GetDateFormatW(0x409, 0, 0, 0, display, 12) ||
        GetDateFormatW(0x409, 2, &feb29, 0, display, 12) ||
        GetDateFormatW(0x416, 0, &feb29, 0, display, 12) ||
        GetDateFormatW(0x409, 0, &feb29, L"yyyy-MM-dd", display, 12) ||
        GetDateFormatW(0x409, 0, &feb29, 0, display, -1) ||
        GetDateFormatW(0x409, 0, &feb29, 0, 0, 10) ||
        GetLastError() != 87 || !same_string(display, L"12/31/30827")) ExitProcess(127);
    union { SystemTime time; unsigned short text[12]; } shared;
    shared.time = minimum;
    if (GetDateFormatW(0x409, 1, &shared.time, 0, shared.text, 12) != 9 ||
        !same_string(shared.text, L"1/1/1601")) ExitProcess(128);
    const SystemTime midnight = {0xffff,0xffff,0xffff,0xffff,0,0,0,0xffff};
    const SystemTime noon = {0,0,0,0,12,5,7,0};
    const SystemTime evening = {0,0,0,0,23,59,59,0};
    const SystemTime bad_second = {0,0,0,0,23,59,60,0};
    SetLastError(710);
    if (GetTimeFormatW(0x409, 0, &midnight, 0, 0, 0) != 12 ||
        GetTimeFormatW(0x400, 0, &midnight, 0, display, 12) != 12 ||
        !same_string(display, L"12:00:00 AM") || display[12] != 0xa5a5 ||
        GetLastError() != 710) ExitProcess(129);
    if (GetTimeFormatW(0x800, 0, &noon, 0, display, 11) ||
        GetLastError() != 122 || !same_string(display, L"12:00:00 AM")) ExitProcess(130);
    if (GetTimeFormatW(0x409, 0, &bad_second, 0, display, 12) ||
        GetLastError() != 87 || !same_string(display, L"12:00:00 AM")) ExitProcess(131);
    if (GetTimeFormatW(0x409, 2, &noon, 0, display, 12) ||
        GetLastError() != 1004 || !same_string(display, L"12:00:00 AM")) ExitProcess(132);
    shared.time = evening;
    if (GetTimeFormatW(0x800, 0, &shared.time, 0, shared.text, 12) != 12 ||
        !same_string(shared.text, L"11:59:59 PM")) ExitProcess(133);
    const SystemTime morning = {0,0,0,0,1,2,3,0};
    if (GetTimeFormatW(0x409, 0, &morning, 0, display, 11) != 11 ||
        !same_string(display, L"1:02:03 AM")) ExitProcess(134);
    ExitProcess(104);
}
