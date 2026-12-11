/* Operating-system part of the platform layer for Windows (host-platform.h). Used by both
 * window backends on Windows (Win32/GDI and SDL). */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <psapi.h>
#include <conio.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "host-platform.h"
#include "host-clock.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "winmm.lib")   /* timeBeginPeriod */

/* ---- time, process ------------------------------------------------------------------------- */

uint64_t HostOsTicks(void) { return host_virtual_step_ns ? host_virtual_ns / 1000000 : GetTickCount64(); }
unsigned HostOsDoubleClickMs(void) { return GetDoubleClickTime(); }

uint64_t HostOsCounter(void)
{
    LARGE_INTEGER value;
    if (host_virtual_step_ns) return host_virtual_counter();   /* host-clock.h */
    QueryPerformanceCounter(&value);
    return (uint64_t)value.QuadPart;
}

uint64_t HostOsCounterFrequency(void)
{
    static uint64_t frequency;   /* fixed at boot */
    if (host_virtual_step_ns) return HOST_VIRTUAL_COUNTER_HZ;
    if (!frequency) {
        LARGE_INTEGER value;
        QueryPerformanceFrequency(&value);
        frequency = (uint64_t)value.QuadPart;
    }
    return frequency;
}

/* Windows' own step is 15.6 ms: the waits of the game (host-delay.c) need single milliseconds. */
void HostOsSleep(unsigned int milliseconds)
{
    static int fine;
    if (!fine) { fine = 1; timeBeginPeriod(1); }
    Sleep(milliseconds);
}
void HostOsExit(int status) { ExitProcess((UINT)status); }
unsigned long HostOsLastError(void) { return GetLastError(); }
unsigned long HostOsProcessId(void) { return GetCurrentProcessId(); }

void HostOsLocalTime(HostTime *time)
{
    SYSTEMTIME now;
    if (host_virtual_local_time(time)) return;
    GetLocalTime(&now);
    time->year = now.wYear;
    time->month = now.wMonth;
    time->day = now.wDay;
    time->day_of_week = now.wDayOfWeek;
    time->hour = now.wHour;
    time->minute = now.wMinute;
    time->second = now.wSecond;
    time->millisecond = now.wMilliseconds;
}

/* JA_PROFILE=<file>: a sampling profiler for speed work. A thread stops the game thread about
 * every millisecond, notes where it is (eip/rip), and every five seconds writes "<address> <count>"
 * lines, most frequent first, to the file. The header records the actual image base so
 * source/llasm/tools/profile-report.js can resolve samples after Windows relocation. */
enum { ProfileSlots = 1 << 18 };
static HANDLE profile_target;
static uint64_t *profile_pc;
static unsigned int *profile_count;

static int profile_order(const void *a, const void *b)
{
    unsigned int x = profile_count[*(const unsigned int *)a], y = profile_count[*(const unsigned int *)b];
    return x < y ? 1 : x > y ? -1 : 0;
}

static void profile_write(const char *path)
{
    static unsigned int order[ProfileSlots];
    unsigned int used = 0;
    for (unsigned int i = 0; i < ProfileSlots; ++i) if (profile_count[i]) order[used++] = i;
    qsort(order, used, sizeof order[0], profile_order);
    FILE *out = fopen(path, "w");
    if (!out) return;
    fprintf(out, "# image-base %llX\n", (unsigned long long)HostOsImageBase());
    for (unsigned int i = 0; i < used; ++i)
        fprintf(out, "%llX %u\n", (unsigned long long)profile_pc[order[i]], profile_count[order[i]]);
    fclose(out);
}

static DWORD WINAPI profile_thread(void *path)
{
    timeBeginPeriod(1);
    for (unsigned int round = 1;; ++round) {
        Sleep(1);
        if (SuspendThread(profile_target) == (DWORD)-1) return 0;
        CONTEXT context;
        context.ContextFlags = CONTEXT_CONTROL;
        BOOL got = GetThreadContext(profile_target, &context);
        ResumeThread(profile_target);
        if (got) {
#ifdef _WIN64
            uint64_t pc = context.Rip;
#else
            uint64_t pc = context.Eip;
#endif
            unsigned int slot = (unsigned int)((pc * 0x9E3779B97F4A7C15ull) >> 46) & (ProfileSlots - 1);
            while (profile_count[slot] && profile_pc[slot] != pc) slot = (slot + 1) & (ProfileSlots - 1);
            profile_pc[slot] = pc;
            ++profile_count[slot];
        }
        if (round % 5000 == 0) profile_write((const char *)path);
    }
}

/* Called by host.c on the thread that runs the game, once the fixed mappings (0xA0000) are in
 * place, so that the sampling thread's stack cannot take that range. */
void HostOsProfileStart(void)
{
    static char path[MAX_PATH];
    DWORD length = GetEnvironmentVariableA("JA_PROFILE", path, sizeof path);
    if (!length || length >= sizeof path) return;
    profile_pc = calloc(ProfileSlots, sizeof *profile_pc);
    profile_count = calloc(ProfileSlots, sizeof *profile_count);
    if (!profile_pc || !profile_count ||
        !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &profile_target, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return;
    CreateThread(NULL, 0, profile_thread, path, 0, NULL);
}

#ifdef _WIN64
/* The first thread's stack lies over 0xA0000 in a 64-bit process linked without large addresses;
 * a second thread, started once the first has ended and its stack is released, runs the game. */
static HANDLE first_thread;
static int (*game_body)(void);

static DWORD WINAPI game_thread(void *unused)
{
    (void)unused;
    WaitForSingleObject(first_thread, INFINITE);
    CloseHandle(first_thread);
    HostOsExit(game_body());
}

int HostOsRunGame(int (*game)(void))
{
    game_body = game;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &first_thread, 0, FALSE, DUPLICATE_SAME_ACCESS) ||
        !CreateThread(NULL, 0x400000, game_thread, NULL, 0, NULL)) return game();
    ExitThread(0);
}
#else
int HostOsRunGame(int (*game)(void)) { return game(); }
#endif

const char *HostOsExePath(void)
{
    static char path[MAX_PATH];
    static int known;
    if (!known) {
        known = 1;
        DWORD length = GetModuleFileNameA(NULL, path, MAX_PATH);
        if (!length || length >= MAX_PATH) path[0] = 0;
    }
    return path;
}

uintptr_t HostOsImageBase(void) { return (uintptr_t)GetModuleHandleA(NULL); }

const char *HostOsGetEnv(const char *name) { return getenv(name); }

void HostOsSetEnv(const char *name, const char *value)
{
    _putenv_s(name, value ? value : "");                       /* the C runtime's copy (getenv) */
    SetEnvironmentVariableA(name, value && *value ? value : NULL); /* the process's copy (children) */
}

/* ---- memory -------------------------------------------------------------------------------- */

void *HostOsMapFixed(uintptr_t address, size_t size)
{
    return VirtualAlloc((void *)address, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

void *HostOsAllocate(size_t size)
{
    return VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

int HostOsMakeExecutable(void *address, size_t size)
{
    DWORD previous;
    return VirtualProtect(address, size, PAGE_EXECUTE_READWRITE, &previous) != 0;
}

int HostOsPrepareCode(void) { return 1; } /* the link gives cseg01 ERW */

void HostOsReserveFixed(uintptr_t address, size_t size)
{
    VirtualAlloc((void *)address, size, MEM_RESERVE, PAGE_NOACCESS);
}

void HostOsDescribeRange(uintptr_t from, uintptr_t to)
{
    ULONG_PTR stack_low = 0, stack_high = 0;
    GetCurrentThreadStackLimits(&stack_low, &stack_high);
    for (uintptr_t at = from; at < to;) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery((void *)at, &m, sizeof m)) break;
        uintptr_t base = (uintptr_t)m.AllocationBase;
        char mapped[MAX_PATH] = "";
        if (m.State != MEM_FREE && m.Type != MEM_PRIVATE && K32GetMappedFileNameA(GetCurrentProcess(), (void *)at, mapped + 1, MAX_PATH - 1))
            mapped[0] = ' ';
        fprintf(stderr, "Launch: video range %08lX-%08lX: %s%s, allocation at %08lX%s%s\n",
                (unsigned long)at, (unsigned long)(at + m.RegionSize), m.State == MEM_FREE ? "free" :
                m.Type == MEM_IMAGE ? "image" : m.Type == MEM_MAPPED ? "mapped" : "private", mapped,
                (unsigned long)base, base == (uintptr_t)GetModuleHandleA(NULL) ? " (this exe)" : "",
                at >= stack_low && at < stack_high ? " (main thread stack)" :
                base && base == (uintptr_t)GetProcessHeap() ? " (process heap)" : "");
        at += m.RegionSize;
    }
}

/* ---- faults -------------------------------------------------------------------------------- */

static HostFaultHandler fault_handler;
static DWORD fault_thread;   /* the game's thread: faults of other threads (drivers, the C runtime) are theirs */

static LONG CALLBACK vectored_fault(EXCEPTION_POINTERS *pointers)
{
    EXCEPTION_RECORD *record = pointers->ExceptionRecord;
    CONTEXT *context = pointers->ContextRecord;
    if (GetCurrentThreadId() != fault_thread) return EXCEPTION_CONTINUE_SEARCH;
    HostFault fault = { HostFaultOther, record->ExceptionCode, record->ExceptionAddress, 0, HostAccessUnknown };
    switch (record->ExceptionCode) {
    case EXCEPTION_SINGLE_STEP: fault.kind = HostFaultSingleStep; break;
    case EXCEPTION_ILLEGAL_INSTRUCTION: fault.kind = HostFaultIllegal; break;
    case EXCEPTION_PRIV_INSTRUCTION: fault.kind = HostFaultPrivileged; break;
    case EXCEPTION_ACCESS_VIOLATION:
        fault.kind = HostFaultAccess;
        if (record->NumberParameters >= 2) {
            ULONG_PTR operation = record->ExceptionInformation[0];
            fault.operation = operation == 0 ? HostAccessRead : operation == 1 ? HostAccessWrite :
                              operation == 8 ? HostAccessExecute : HostAccessUnknown;
            fault.address = record->ExceptionInformation[1];
        }
        break;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
#ifdef _WIN64
    /* the llasm build: no guest instruction faults on purpose, the handler only reports */
    HostCpu cpu = { (uint32_t)context->Rdi, (uint32_t)context->Rsi, (uint32_t)context->Rbp, (uint32_t)context->Rsp,
                    (uint32_t)context->Rbx, (uint32_t)context->Rdx, (uint32_t)context->Rcx, (uint32_t)context->Rax,
                    context->EFlags, (uint32_t)context->Rip };
    if (fault.kind == HostFaultSingleStep || !fault_handler) return EXCEPTION_CONTINUE_SEARCH;
    fault_handler(&fault, &cpu);
    return EXCEPTION_CONTINUE_SEARCH;
#else
    HostCpu cpu = { context->Edi, context->Esi, context->Ebp, context->Esp, context->Ebx,
                    context->Edx, context->Ecx, context->Eax, context->EFlags, context->Eip };
    if (!fault_handler || !fault_handler(&fault, &cpu)) return EXCEPTION_CONTINUE_SEARCH;
    context->Edi = cpu.edi;
    context->Esi = cpu.esi;
    context->Ebp = cpu.ebp;
    context->Ebx = cpu.ebx;
    context->Edx = cpu.edx;
    context->Ecx = cpu.ecx;
    context->Eax = cpu.eax;
    context->EFlags = cpu.eflags;
    context->Eip = cpu.eip;
    return EXCEPTION_CONTINUE_EXECUTION;
#endif
}

void HostOsInstallFaultHandler(HostFaultHandler handler)
{
    fault_handler = handler;
    fault_thread = GetCurrentThreadId();
    AddVectoredExceptionHandler(1, vectored_fault);
}

/* ---- the guest's files ----------------------------------------------------------------------- */

HostFile HostFileOpen(const char *path, unsigned int access, int create)
{
    DWORD rights = access == 0 ? GENERIC_READ : access == 1 ? GENERIC_WRITE : GENERIC_READ | GENERIC_WRITE;
    HANDLE file = CreateFileA(path, rights, FILE_SHARE_READ, NULL, create ? CREATE_ALWAYS : OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    return file == INVALID_HANDLE_VALUE ? 0 : (HostFile)file;
}

int HostFileRead(HostFile file, void *buffer, unsigned int count, unsigned int *done)
{
    DWORD got = 0;
    BOOL ok = ReadFile((HANDLE)file, buffer, count, &got, NULL);
    *done = got;
    return ok != 0;
}

int HostFileWrite(HostFile file, const void *buffer, unsigned int count, unsigned int *done)
{
    DWORD wrote = 0;
    BOOL ok = WriteFile((HANDLE)file, buffer, count, &wrote, NULL);
    *done = wrote;
    return ok != 0;
}

int HostFileTruncate(HostFile file) { return SetEndOfFile((HANDLE)file) != 0; }

int HostFileSeek(HostFile file, int64_t distance, int origin, uint64_t *position)
{
    LARGE_INTEGER move, at;
    move.QuadPart = distance;
    if (!SetFilePointerEx((HANDLE)file, move, &at, (DWORD)origin)) return 0;
    *position = (uint64_t)at.QuadPart;
    return 1;
}

void HostFileClose(HostFile file) { CloseHandle((HANDLE)file); }

int HostStdWrite(int handle, const void *buffer, unsigned int count, unsigned int *done)
{
    DWORD wrote = 0;
    HANDLE output = GetStdHandle(handle == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
    BOOL ok = WriteFile(output, buffer, count, &wrote, NULL);
    *done = wrote;
    return ok != 0;
}

int HostConsoleKeyReady(void) { return _kbhit(); }
int HostConsoleKey(void) { return _getch(); }

/* ---- paths ----------------------------------------------------------------------------------- */

long HostPathAttributes(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a == INVALID_FILE_ATTRIBUTES ? -1 : (long)a;
}

int HostPathIsDir(const char *path)
{
    long a = HostPathAttributes(path);
    return a >= 0 && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int HostPathIsFile(const char *path)
{
    long a = HostPathAttributes(path);
    return a >= 0 && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

long long HostPathSize(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return -1;
    return ((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}

int HostPathModified(const char *path, long long *size, uint64_t *stamp)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d)) return 0;
    if (size) *size = ((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    if (stamp) *stamp = ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
    return 1;
}

int HostPathDelete(const char *path) { return DeleteFileA(path) != 0; }

int HostPathDeleteForce(const char *path)
{
    SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    return DeleteFileA(path) != 0;
}

int HostPathRename(const char *from, const char *to, int replace)
{
    if (replace == 2) return MoveFileExA(from, to, MOVEFILE_COPY_ALLOWED) != 0; /* across drives */
    return replace ? MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0
                   : MoveFileA(from, to) != 0;
}

int HostPathCopy(const char *from, const char *to, int fail_if_exists)
{
    if (!CopyFileA(from, to, fail_if_exists)) return 0;
    /* A writable overlay can be seeded from a read-only original or recorded snapshot. */
    DWORD attributes = GetFileAttributesA(to);
    return attributes != INVALID_FILE_ATTRIBUTES && (!(attributes & FILE_ATTRIBUTE_READONLY) ||
        SetFileAttributesA(to, attributes & ~FILE_ATTRIBUTE_READONLY));
}

int HostPathPhysicalDir(const char *path, char *full, size_t size)
{
    HANDLE dir = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (dir == INVALID_HANDLE_VALUE) return 0;
    DWORD length = GetFinalPathNameByHandleA(dir, full, (DWORD)size, FILE_NAME_NORMALIZED);
    CloseHandle(dir);
    return length > 0 && length < size;
}

int HostPathMakeDir(const char *path) { return CreateDirectoryA(path, NULL) != 0; }

void HostPathMakeDirs(const char *path)
{
    char p[MAX_PATH];
    strncpy_s(p, sizeof p, path, _TRUNCATE);
    for (char *s = p + (p[0] && p[1] == ':' ? 3 : 1); *s; ++s) {
        if (*s != '\\' && *s != '/') continue;
        char keep = *s;
        *s = '\0';
        CreateDirectoryA(p, NULL);
        *s = keep;
    }
    CreateDirectoryA(p, NULL);
}

void HostPathRemoveTree(const char *path)
{
    char search[MAX_PATH];
    if (!HostPathJoin(search, sizeof search, path, "*")) return;
    WIN32_FIND_DATAA e;
    HANDLE h = FindFirstFileA(search, &e);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(e.cFileName, ".") || !strcmp(e.cFileName, "..")) continue;
            char child[MAX_PATH];
            if (!HostPathJoin(child, sizeof child, path, e.cFileName)) continue;
            if ((e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) HostPathRemoveTree(child);
            else if (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryA(child);
            else HostPathDeleteForce(child);
        } while (FindNextFileA(h, &e));
        FindClose(h);
    }
    RemoveDirectoryA(path);
}

int HostPathFull(const char *path, char *full, size_t size)
{
    DWORD length = GetFullPathNameA(path, (DWORD)size, full, NULL);
    return length && length < size;
}

int HostPathJoin(char *out, size_t size, const char *a, const char *b)
{
    return _snprintf_s(out, size, _TRUNCATE, "%s\\%s", a, b) >= 0;
}

int HostPathSetCurrent(const char *path) { return SetCurrentDirectoryA(path) != 0; }

int HostPathCurrent(char *out, size_t size)
{
    DWORD length = GetCurrentDirectoryA((DWORD)size, out);
    return length && length < size;
}

int HostDiskFree(const char *path, uint64_t *available, unsigned int *sector_count,
                 unsigned int *sector_bytes, unsigned int *free_clusters, unsigned int *total_clusters)
{
    if (available) {
        ULARGE_INTEGER free_bytes;
        if (!GetDiskFreeSpaceExA(path, &free_bytes, NULL, NULL)) return 0;
        *available = free_bytes.QuadPart;
    }
    if (sector_count) {
        DWORD sectors, bytes, free_count, total;
        if (!GetDiskFreeSpaceA(path, &sectors, &bytes, &free_count, &total)) return 0;
        *sector_count = sectors;
        *sector_bytes = bytes;
        *free_clusters = free_count;
        *total_clusters = total;
    }
    return 1;
}

int HostPathList(const char *folder, const char *pattern,
                 int (*visit)(const char *name, int is_dir, void *context), void *context)
{
    char search[MAX_PATH];
    if (!HostPathJoin(search, sizeof search, folder, pattern)) return 0;
    WIN32_FIND_DATAA e;
    HANDLE h = FindFirstFileA(search, &e);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND;   /* an empty match is not a failure */
    }
    int going = 1;
    do {
        if (!strcmp(e.cFileName, ".") || !strcmp(e.cFileName, "..")) continue;
        if (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && !(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            /* a link: skipped like the old save snapshot did */
            continue;
        }
        going = visit(e.cFileName, (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, context);
    } while (going && FindNextFileA(h, &e));
    FindClose(h);
    return 1;
}

int HostPathFromUtf8(const char *utf8, char *path, size_t size)
{
    wchar_t w[MAX_PATH];
    BOOL lost = FALSE;
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, MAX_PATH)) return 0;
    if (!w[0] || !WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w, -1, path, (int)size, NULL, &lost)) return 0;
    return !lost;
}

int HostPathToUtf8(const char *path, char *utf8, size_t size)
{
    wchar_t w[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, w, MAX_PATH)) return 0;
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, utf8, (int)size, NULL, NULL) != 0;
}

/* ---- logging: stdout and stderr into the log file, optionally mirrored on a console ---------- */

static HANDLE log_handle = INVALID_HANDLE_VALUE;
static HANDLE tee_read, tee_write, tee_thread, console_out;
static volatile LONG console_writes, console_failures;

int HostOsStderrRedirected(void)
{
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE) return 0;
    DWORD type = GetFileType(h);
    return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
}

static DWORD WINAPI tee_main(void *unused)
{
    (void)unused;
    static char buffer[16384];
    DWORD got, wrote;
    while (ReadFile(tee_read, buffer, sizeof buffer, &got, NULL) && got) {
        WriteFile(log_handle, buffer, got, &wrote, NULL);
        if (console_out) {
            if (WriteFile(console_out, buffer, got, &wrote, NULL) && wrote == got) InterlockedIncrement(&console_writes);
            else InterlockedIncrement(&console_failures);
        }
    }
    return 0;
}

typedef struct { int mode; BOOL use_show; WORD show; } AllocOptions;   /* ALLOC_CONSOLE_OPTIONS */
typedef HRESULT (WINAPI *AllocWithOptions)(AllocOptions *, int *);

static int open_console(int hidden, char *note, size_t note_size)
{
    /* hidden: a test must not show a window; a console without one (Windows 11 24H2 and later) */
    AllocWithOptions alloc = (AllocWithOptions)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "AllocConsoleWithOptions");
    BOOL ok;
    if (alloc) {
        AllocOptions o = { hidden ? 2 /* NO_WINDOW */ : 1 /* NEW_WINDOW */, FALSE, 0 };
        int result = 0;
        ok = SUCCEEDED(alloc(&o, &result));
    } else if (hidden) {
        strcpy_s(note, note_size, "test mode, and this Windows cannot open a console without a window");
        return 0;
    } else ok = AllocConsole();
    if (!ok) { sprintf_s(note, note_size, "AllocConsole failed, error %lu", GetLastError()); return 0; }
    console_out = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (console_out == INVALID_HANDLE_VALUE) { console_out = NULL; strcpy_s(note, note_size, "no console output handle"); return 0; }
    SetConsoleTitleA("Jagged Alliance - debug console (closing this window ends the game)");
    SetConsoleOutputCP(GetACP());
    HWND w = GetConsoleWindow();
    if (w) DeleteMenu(GetSystemMenu(w, FALSE), SC_CLOSE, MF_BYCOMMAND);
    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    if (!CreatePipe(&tee_read, &tee_write, &inherit, 0)) { strcpy_s(note, note_size, "no pipe"); return 0; }
    SetHandleInformation(tee_read, HANDLE_FLAG_INHERIT, 0);
    tee_thread = CreateThread(NULL, 0, tee_main, NULL, 0, NULL);
    if (!tee_thread) { strcpy_s(note, note_size, "no thread"); return 0; }
    sprintf_s(note, note_size, hidden ? "test mode: console without a window" : "console window");
    return 1;
}

/* Opens `path` (new) as stdout and stderr; with console, a console shows the same lines live.
 * Returns 0 when the file exists already (another game holds it) or cannot be made; 1 without,
 * 2 with the console. */
static int fd_err = -1, fd_out = -1;   /* the descriptors on the log or the console pipe (HostOsCloseLog) */

int HostOsOpenLog(const char *path, int console, int console_hidden, char *note, size_t note_size)
{
    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    /* no FILE_SHARE_DELETE: a second game must not move this one's debug.log into logs\ */
    log_handle = CreateFileA(path, FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &inherit, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log_handle == INVALID_HANDLE_VALUE) return 0;
    HANDLE first = log_handle, second;
    int mirrored = console && open_console(console_hidden, note, note_size);
    if (mirrored) first = tee_write;
    if (!DuplicateHandle(GetCurrentProcess(), first, GetCurrentProcess(), &second, 0, TRUE, DUPLICATE_SAME_ACCESS)) second = first;
    fd_err = _open_osfhandle((intptr_t)first, _O_APPEND | _O_TEXT);
    fd_out = _open_osfhandle((intptr_t)second, _O_APPEND | _O_TEXT);
    if (fd_err < 0 || fd_out < 0) return -1;
    _dup2(fd_err, 2);
    _dup2(fd_out, 1);
    /* In a program without a console the C runtime's stderr/stdout streams are not attached to
     * descriptors 1 and 2; reopen them on the descriptors. */
    FILE *f;
    if (_fileno(stderr) != 2) freopen_s(&f, "NUL", "w", stderr), _dup2(fd_err, _fileno(stderr));
    if (_fileno(stdout) != 1) freopen_s(&f, "NUL", "w", stdout), _dup2(fd_out, _fileno(stdout));
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    SetStdHandle(STD_ERROR_HANDLE, first);
    SetStdHandle(STD_OUTPUT_HANDLE, second);
    return mirrored ? 2 : 1;
}

void HostOsCloseLog(void)
{
    if (!tee_thread) return;
    fprintf(stderr, "Launch: debug console wrote %ld blocks, %ld failed\n", console_writes + 1, console_failures);
    fflush(stderr);
    fflush(stdout);
    SetStdHandle(STD_ERROR_HANDLE, log_handle);
    SetStdHandle(STD_OUTPUT_HANDLE, log_handle);
    /* every descriptor on the pipe's write end, so that the thread reads its end */
    int fds[] = { _fileno(stderr), _fileno(stdout), fd_err, fd_out, 1, 2 };
    for (int i = 0; i < 6; ++i) {
        int seen = 0;
        for (int k = 0; k < i; ++k) seen |= fds[k] == fds[i];
        if (fds[i] >= 0 && !seen) _close(fds[i]);
    }
    WaitForSingleObject(tee_thread, 5000);
}

int HostOsLinkTime(char *text, size_t size)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)((const char *)dos + dos->e_lfanew);
    time_t stamp = (time_t)nt->FileHeader.TimeDateStamp;
    struct tm utc;
    if (gmtime_s(&utc, &stamp) != 0) { strncpy_s(text, size, "?", _TRUNCATE); return 0; }
    strftime(text, size, "%Y-%m-%d %H:%M:%S UTC", &utc);
    return 1;
}

/* ---- child processes ----------------------------------------------------------------------- */

static HANDLE job;

unsigned long HostOsRunChild(const char *image)
{
    /* the same arguments as this start */
    const wchar_t *args = GetCommandLineW();
    if (*args == L'"') { ++args; while (*args && *args != L'"') ++args; if (*args) ++args; }
    else while (*args && *args != L' ' && *args != L'\t') ++args;
    wchar_t wimage[MAX_PATH], command[8192];
    MultiByteToWideChar(CP_ACP, 0, image, -1, wimage, MAX_PATH);
    if (_snwprintf_s(command, _countof(command), _TRUNCATE, L"\"%s\"%s", wimage, args) < 0) return 1;

    if (!job) {
        /* the game ends with this process (a test that kills the started process kills the game) */
        job = CreateJobObjectA(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit = { 0 };
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    }
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    HANDLE std3[3] = { si.hStdInput, si.hStdOutput, si.hStdError };
    for (int i = 0; i < 3; ++i) if (std3[i] && std3[i] != INVALID_HANDLE_VALUE) SetHandleInformation(std3[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    PROCESS_INFORMATION pi;
    HostOsSetEnv("JA_LAUNCH_CHILD", "1");
    BOOL started = CreateProcessW(wimage, command, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
    HostOsSetEnv("JA_LAUNCH_CHILD", NULL);
    if (!started) {
        fprintf(stderr, "Launch: could not start %s (error %lu)\n", image, GetLastError());
        return 1;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return code;
}

static void copy_name(char out[MAX_PATH], unsigned long pid, int n)
{
    char base[MAX_PATH];
    strcpy_s(base, sizeof base, HostOsExePath());
    char *dot = strrchr(base, '.');
    if (dot && !strchr(dot, '\\')) *dot = 0;
    _snprintf_s(out, MAX_PATH, _TRUNCATE, "%s.start-%lu-%d.exe", base, pid, n);
}

/* Windows gives a new file a new load address: copy the exe to a new name in the same folder. */
int HostOsFreshImage(int attempt, char *image, size_t size)
{
    char copy[MAX_PATH];
    copy_name(copy, GetCurrentProcessId(), attempt);
    if (!CopyFileA(HostOsExePath(), copy, FALSE)) {
        fprintf(stderr, "Launch: could not copy the program to %s (error %lu)\n", copy, GetLastError());
        return 0;
    }
    strncpy_s(image, size, copy, _TRUNCATE);
    return 1;
}

void HostOsFreshImageDone(const char *image)
{
    for (int i = 0; i < 50 && !DeleteFileA(image); ++i) Sleep(100);
}

/* Copies of the exe left behind by a start that was killed. */
void HostOsRemoveStaleImages(void)
{
    char pattern[MAX_PATH], path[MAX_PATH], dir[MAX_PATH];
    copy_name(pattern, 0, 0);
    char *mark = strstr(pattern, ".start-0-0.exe");
    if (!mark) return;
    strcpy_s(mark, pattern + MAX_PATH - mark, ".start-*.exe");
    strcpy_s(dir, sizeof dir, HostOsExePath());
    char *slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    WIN32_FIND_DATAA e;
    HANDLE h = FindFirstFileA(pattern, &e);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (HostPathJoin(path, sizeof path, dir, e.cFileName)) DeleteFileA(path); } while (FindNextFileA(h, &e));  /* fails while one runs */
    FindClose(h);
}

void HostOsOpenDocument(const char *path)
{
    ShellExecuteA(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL);
}

int HostPathModifiedLocal(const char *path, HostTime *time)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    FILETIME local;
    SYSTEMTIME st;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d) || !FileTimeToLocalFileTime(&d.ftLastWriteTime, &local) ||
        !FileTimeToSystemTime(&local, &st)) return 0;
    time->year = st.wYear;
    time->month = st.wMonth;
    time->day = st.wDay;
    time->day_of_week = st.wDayOfWeek;
    time->hour = st.wHour;
    time->minute = st.wMinute;
    time->second = st.wSecond;
    time->millisecond = st.wMilliseconds;
    return 1;
}
