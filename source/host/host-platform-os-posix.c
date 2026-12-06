/* Operating-system part of the platform layer for Linux (host-platform.h), 32-bit x86.
 *
 * Written to match host-platform-os-win32.c; not yet run (no Linux machine was available when it
 * was written). What differs from Windows:
 *   - Paths: the game asks for DOS names ("DAT\TILES0.DAT", any case). Every path that reaches
 *     the file functions has its backslashes turned into slashes and each part that does not
 *     exist as written is looked up without regard to case.
 *   - Fixed memory (video memory at 0xA0000, the DOS start-up area) comes from mmap with
 *     MAP_FIXED_NOREPLACE: it fails instead of replacing whatever lies there, like VirtualAlloc
 *     at an address. vm.mmap_min_addr (usually 65536) leaves these addresses free; the BIOS data
 *     area at 0x400 lies below it, so its accesses fault and are emulated as on Windows.
 *   - Faults arrive as signals: SIGILL (the guest's interrupt table, ud2), SIGSEGV (BIOS data area;
 *     in/out without port rights, trap 13), SIGTRAP (single-step traces). The handler runs on its
 *     own stack and turns the signal context into a HostCpu.
 *   - The translated code section (cseg01) is made writable at start with mprotect; Windows gets
 *     that from the link (/SECTION:cseg01,ERW).
 *   - "Fresh copy" after a failed video memory mapping: the program is started again as it is
 *     (the address-space layout of a non-PIE program differs only in its libraries and stacks).
 */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "host-platform.h"
#include "host-clock.h"

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

/* ---- time, process ------------------------------------------------------------------------- */

unsigned HostOsDoubleClickMs(void) { return 500; }
uint64_t HostOsTicks(void)
{
    if (host_virtual_step_ns) return host_virtual_ns / 1000000;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

uint64_t HostOsCounter(void)
{
    if (host_virtual_step_ns) return host_virtual_counter();   /* host-clock.h */
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

uint64_t HostOsCounterFrequency(void) { return host_virtual_step_ns ? HOST_VIRTUAL_COUNTER_HZ : 1000000000u; }

void HostOsSleep(unsigned int milliseconds)
{
    struct timespec wait = { milliseconds / 1000, (long)(milliseconds % 1000) * 1000000L };
    nanosleep(&wait, NULL);
}

void HostOsExit(int status)
{
    fflush(NULL);
    _exit(status);
}

unsigned long HostOsLastError(void) { return (unsigned long)errno; }
unsigned long HostOsProcessId(void) { return (unsigned long)getpid(); }

static void fill_time(const struct tm *t, unsigned int millisecond, HostTime *time)
{
    time->year = (unsigned int)t->tm_year + 1900;
    time->month = (unsigned int)t->tm_mon + 1;
    time->day = (unsigned int)t->tm_mday;
    time->day_of_week = (unsigned int)t->tm_wday;
    time->hour = (unsigned int)t->tm_hour;
    time->minute = (unsigned int)t->tm_min;
    time->second = (unsigned int)t->tm_sec;
    time->millisecond = millisecond;
}

int HostOsRunGame(int (*game)(void)) { return game(); }
void HostOsProfileStart(void) {}   /* the sampling profiler is in the Windows layer only */

void HostOsLocalTime(HostTime *time)
{
    if (host_virtual_local_time(time)) return;
    struct timeval now;
    struct tm local;
    gettimeofday(&now, NULL);
    time_t seconds = now.tv_sec;
    localtime_r(&seconds, &local);
    fill_time(&local, (unsigned int)(now.tv_usec / 1000), time);
}

const char *HostOsExePath(void)
{
    static char path[HOST_PATH];
    static int known;
    if (!known) {
        known = 1;
        ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
        path[length > 0 ? length : 0] = 0;
    }
    return path;
}

extern char __executable_start;   /* GNU ld: the first byte of the program image */
uintptr_t HostOsImageBase(void) { return (uintptr_t)&__executable_start; }

const char *HostOsGetEnv(const char *name) { return getenv(name); }

void HostOsSetEnv(const char *name, const char *value)
{
    if (value && *value) setenv(name, value, 1);
    else unsetenv(name);
}

/* ---- memory -------------------------------------------------------------------------------- */

void *HostOsMapFixed(uintptr_t address, size_t size)
{
    void *at = mmap((void *)address, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (at == MAP_FAILED) return NULL;
    if ((uintptr_t)at != address) {   /* a kernel before 4.17 takes the flag as a hint */
        munmap(at, size);
        errno = EEXIST;
        return NULL;
    }
    return at;
}

void *HostOsAllocate(size_t size)
{
    void *at = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return at == MAP_FAILED ? NULL : at;
}

static int protect_all(void *address, size_t size)
{
    uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    uintptr_t from = (uintptr_t)address & ~(page - 1);
    uintptr_t to = ((uintptr_t)address + size + page - 1) & ~(page - 1);
    return mprotect((void *)from, to - from, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
}

int HostOsMakeExecutable(void *address, size_t size) { return protect_all(address, size); }

extern char __start_cseg01[], __stop_cseg01[];   /* GNU ld: bounds of the translated code section */
int HostOsPrepareCode(void)
{
    return protect_all(__start_cseg01, (size_t)(__stop_cseg01 - __start_cseg01));
}

void HostOsReserveFixed(uintptr_t address, size_t size)
{
    mmap((void *)address, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
}

void HostOsDescribeRange(uintptr_t from, uintptr_t to)
{
    FILE *maps = fopen("/proc/self/maps", "r");
    char line[512];
    int any = 0;
    while (maps && fgets(line, sizeof line, maps)) {
        unsigned long start, end;
        if (sscanf(line, "%lx-%lx", &start, &end) != 2 || end <= from || start >= to) continue;
        line[strcspn(line, "\n")] = 0;
        fprintf(stderr, "Launch: video range in use: %s\n", line);
        any = 1;
    }
    if (maps) fclose(maps);
    if (!any) fprintf(stderr, "Launch: video range %08lX-%08lX: nothing mapped (mmap_min_addr?)\n", (unsigned long)from, (unsigned long)to);
}

/* ---- faults -------------------------------------------------------------------------------- */

static HostFaultHandler fault_handler;

static void on_signal(int number, siginfo_t *info, void *context)
{
    ucontext_t *uc = context;
    greg_t *g = uc->uc_mcontext.gregs;
    HostFault fault = { HostFaultOther, (unsigned long)number, (const unsigned char *)(uintptr_t)g[REG_EIP], 0, HostAccessUnknown };
    if (number == SIGILL) {
        fault.kind = HostFaultIllegal;
    } else if (number == SIGTRAP) {
        fault.kind = info->si_code == TRAP_TRACE || info->si_code == TRAP_BRKPT ? HostFaultSingleStep : HostFaultOther;
    } else if (number == SIGSEGV || number == SIGBUS) {
        fault.kind = HostFaultAccess;
        if (g[REG_TRAPNO] == 14) {   /* page fault: error code bit 1 write, bit 4 instruction fetch */
            unsigned long error = (unsigned long)g[REG_ERR];
            fault.operation = error & 16 ? HostAccessExecute : error & 2 ? HostAccessWrite : HostAccessRead;
            fault.address = (uintptr_t)info->si_addr;
        }                            /* trap 13 (general protection: in/out): operation unknown */
    }
    HostCpu cpu = { (uint32_t)g[REG_EDI], (uint32_t)g[REG_ESI], (uint32_t)g[REG_EBP], (uint32_t)g[REG_ESP],
                    (uint32_t)g[REG_EBX], (uint32_t)g[REG_EDX], (uint32_t)g[REG_ECX], (uint32_t)g[REG_EAX],
                    (uint32_t)g[REG_EFL], (uint32_t)g[REG_EIP] };
    if (fault_handler && fault_handler(&fault, &cpu)) {
        g[REG_EDI] = (greg_t)cpu.edi;
        g[REG_ESI] = (greg_t)cpu.esi;
        g[REG_EBP] = (greg_t)cpu.ebp;
        g[REG_EBX] = (greg_t)cpu.ebx;
        g[REG_EDX] = (greg_t)cpu.edx;
        g[REG_ECX] = (greg_t)cpu.ecx;
        g[REG_EAX] = (greg_t)cpu.eax;
        g[REG_EFL] = (greg_t)cpu.eflags;
        g[REG_EIP] = (greg_t)cpu.eip;
        return;
    }
    signal(number, SIG_DFL);   /* not ours: the default action when the instruction runs again */
}

void HostOsInstallFaultHandler(HostFaultHandler handler)
{
    fault_handler = handler;
    /* The handler calls into the whole host (DOS files, the window); give it a large stack of its own. */
    static stack_t alternate;
    alternate.ss_size = 1024 * 1024;
    alternate.ss_sp = malloc(alternate.ss_size);
    alternate.ss_flags = 0;
    if (alternate.ss_sp) sigaltstack(&alternate, NULL);
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_signal;
    action.sa_flags = SA_SIGINFO | (alternate.ss_sp ? SA_ONSTACK : 0);
    sigemptyset(&action.sa_mask);
    sigaction(SIGILL, &action, NULL);
    sigaction(SIGSEGV, &action, NULL);
    sigaction(SIGBUS, &action, NULL);
    sigaction(SIGTRAP, &action, NULL);
}

/* ---- paths: DOS names on a case-sensitive file system ------------------------------------------ */

/* `in` with slashes, every part that does not exist as written replaced by an entry of the same
 * name in another case when there is one. */
static void resolve(const char *in, char *out, size_t size)
{
    char path[HOST_PATH];
    snprintf(path, sizeof path, "%s", in);
    for (char *p = path; *p; ++p) if (*p == '\\') *p = '/';
    struct stat st;
    if (stat(path, &st) == 0 || !*path) { snprintf(out, size, "%s", path); return; }
    char built[HOST_PATH] = "";
    const char *rest = path;
    if (*rest == '/') { strcpy(built, "/"); while (*rest == '/') ++rest; }
    while (*rest) {
        const char *end = strchr(rest, '/');
        size_t n = end ? (size_t)(end - rest) : strlen(rest);
        char part[256];
        if (n >= sizeof part) n = sizeof part - 1;
        memcpy(part, rest, n);
        part[n] = 0;
        char candidate[HOST_PATH];
        size_t used = strlen(built);
        snprintf(candidate, sizeof candidate, "%s%s%s", built, used && built[used - 1] != '/' ? "/" : "", part);
        if (lstat(candidate, &st) != 0 && strcmp(part, ".") && strcmp(part, "..")) {
            DIR *dir = opendir(*built ? built : ".");
            struct dirent *entry;
            while (dir && (entry = readdir(dir)) != NULL) {
                if (strcasecmp(entry->d_name, part) == 0) {
                    snprintf(candidate, sizeof candidate, "%s%s%s", built, used && built[used - 1] != '/' ? "/" : "", entry->d_name);
                    break;
                }
            }
            if (dir) closedir(dir);
        }
        snprintf(built, sizeof built, "%s", candidate);
        rest += n;
        while (*rest == '/') ++rest;
    }
    snprintf(out, size, "%s", built);
}

#define RESOLVED(name, from) char name[HOST_PATH]; resolve(from, name, sizeof name)

HostFile HostFileOpen(const char *path, unsigned int access, int create)
{
    RESOLVED(real, path);
    int flags = access == 0 ? O_RDONLY : access == 1 ? O_WRONLY : O_RDWR;
    if (create) flags |= O_CREAT | O_TRUNC;
    int fd = open(real, flags | O_CLOEXEC, 0644);
    return fd < 0 ? 0 : (HostFile)(fd + 1);   /* 0 means none */
}

#define FD(file) ((int)(file) - 1)

int HostFileRead(HostFile file, void *buffer, unsigned int count, unsigned int *done)
{
    ssize_t got = read(FD(file), buffer, count);
    *done = got > 0 ? (unsigned int)got : 0;
    return got >= 0;
}

int HostFileWrite(HostFile file, const void *buffer, unsigned int count, unsigned int *done)
{
    ssize_t wrote = write(FD(file), buffer, count);
    *done = wrote > 0 ? (unsigned int)wrote : 0;
    return wrote >= 0;
}

int HostFileTruncate(HostFile file)
{
    off_t at = lseek(FD(file), 0, SEEK_CUR);
    return at >= 0 && ftruncate(FD(file), at) == 0;
}

int HostFileSeek(HostFile file, int64_t distance, int origin, uint64_t *position)
{
    off_t at = lseek(FD(file), (off_t)distance, origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END);
    if (at < 0) return 0;
    *position = (uint64_t)at;
    return 1;
}

void HostFileClose(HostFile file) { close(FD(file)); }

int HostStdWrite(int handle, const void *buffer, unsigned int count, unsigned int *done)
{
    ssize_t wrote = write(handle == 1 ? 1 : 2, buffer, count);
    *done = wrote > 0 ? (unsigned int)wrote : 0;
    return wrote >= 0;
}

int HostConsoleKeyReady(void) { return 0; }
int HostConsoleKey(void) { int c = getchar(); return c == EOF ? 27 : c; }

long HostPathAttributes(const char *path)
{
    RESOLVED(real, path);
    struct stat st;
    if (stat(real, &st) != 0) return -1;
    long attributes = S_ISDIR(st.st_mode) ? 0x10 : 0x20;
    if (!(st.st_mode & S_IWUSR)) attributes |= 0x01;
    return attributes;
}

int HostPathIsDir(const char *path) { long a = HostPathAttributes(path); return a >= 0 && (a & 0x10); }
int HostPathIsFile(const char *path) { long a = HostPathAttributes(path); return a >= 0 && !(a & 0x10); }

long long HostPathSize(const char *path)
{
    RESOLVED(real, path);
    struct stat st;
    if (stat(real, &st) != 0 || S_ISDIR(st.st_mode)) return -1;
    return (long long)st.st_size;
}

int HostPathModified(const char *path, long long *size, uint64_t *stamp)
{
    RESOLVED(real, path);
    struct stat st;
    if (stat(real, &st) != 0) return 0;
    if (size) *size = (long long)st.st_size;
    if (stamp) *stamp = (uint64_t)st.st_mtim.tv_sec * 10000000u + (uint64_t)st.st_mtim.tv_nsec / 100;
    return 1;
}

int HostPathModifiedLocal(const char *path, HostTime *time)
{
    RESOLVED(real, path);
    struct stat st;
    struct tm local;
    if (stat(real, &st) != 0 || !localtime_r(&st.st_mtime, &local)) return 0;
    fill_time(&local, 0, time);
    return 1;
}

int HostPathDelete(const char *path) { RESOLVED(real, path); return unlink(real) == 0; }
int HostPathDeleteForce(const char *path) { return HostPathDelete(path); }

int HostPathRename(const char *from, const char *to, int replace)
{
    RESOLVED(source, from);
    RESOLVED(target, to);
    struct stat st;
    if (!replace && lstat(target, &st) == 0) { errno = EEXIST; return 0; }   /* as MoveFile */
    return rename(source, target) == 0;
}

int HostPathCopy(const char *from, const char *to, int fail_if_exists)
{
    RESOLVED(source, from);
    RESOLVED(target, to);
    int in = open(source, O_RDONLY | O_CLOEXEC);
    if (in < 0) return 0;
    int out = open(target, O_WRONLY | O_CREAT | O_CLOEXEC | (fail_if_exists ? O_EXCL : O_TRUNC), 0644);
    if (out < 0) { close(in); return 0; }
    static char buffer[1 << 16];
    ssize_t got;
    int ok = 1;
    while ((got = read(in, buffer, sizeof buffer)) > 0)
        if (write(out, buffer, (size_t)got) != got) { ok = 0; break; }
    if (got < 0) ok = 0;
    /* Legacy save migration ranks slots by the original write time. */
    struct stat st;
    if (ok && fstat(in, &st) == 0) {
        const struct timespec times[2] = { st.st_atim, st.st_mtim };
        ok = futimens(out, times) == 0;
    } else ok = 0;
    close(in);
    if (close(out) != 0) ok = 0;
    if (!ok) unlink(target);
    return ok;
}

int HostPathMakeDir(const char *path) { RESOLVED(real, path); return mkdir(real, 0755) == 0; }

int HostPathPhysicalDir(const char *path, char *full, size_t size)
{
    RESOLVED(real, path);
    char *resolved = realpath(real, NULL);
    if (!resolved) return 0;
    int ok = strlen(resolved) < size;
    if (ok) strcpy(full, resolved);
    free(resolved);
    return ok;
}

void HostPathMakeDirs(const char *path)
{
    char p[HOST_PATH];
    resolve(path, p, sizeof p);
    for (char *s = p + 1; *s; ++s) {
        if (*s != '/') continue;
        *s = 0;
        mkdir(p, 0755);
        *s = '/';
    }
    mkdir(p, 0755);
}

void HostPathRemoveTree(const char *path)
{
    RESOLVED(real, path);
    DIR *dir = opendir(real);
    struct dirent *entry;
    while (dir && (entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[HOST_PATH];
        struct stat st;
        if (snprintf(child, sizeof child, "%s/%s", real, entry->d_name) >= (int)sizeof child) continue;
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) HostPathRemoveTree(child);
        else unlink(child);
    }
    if (dir) closedir(dir);
    rmdir(real);
}

/* Absolute and normalised by its text (".", ".." and repeated slashes), like GetFullPathName. */
int HostPathFull(const char *path, char *full, size_t size)
{
    char joined[HOST_PATH * 2];
    if (path[0] == '/' || path[0] == '\\') snprintf(joined, sizeof joined, "%s", path);
    else {
        char cwd[HOST_PATH];
        if (!getcwd(cwd, sizeof cwd)) return 0;
        snprintf(joined, sizeof joined, "%s/%s", cwd, path);
    }
    for (char *p = joined; *p; ++p) if (*p == '\\') *p = '/';
    char result[HOST_PATH * 2] = "";
    size_t length = 0;
    const char *rest = joined;
    while (*rest) {
        while (*rest == '/') ++rest;
        if (!*rest) break;
        const char *end = strchr(rest, '/');
        size_t n = end ? (size_t)(end - rest) : strlen(rest);
        if (n == 1 && rest[0] == '.') { rest += n; continue; }
        if (n == 2 && rest[0] == '.' && rest[1] == '.') {
            while (length > 0 && result[length - 1] != '/') --length;
            if (length > 0) --length;
            result[length] = 0;
            rest += n;
            continue;
        }
        if (length + 1 + n + 1 > sizeof result) return 0;
        result[length++] = '/';
        memcpy(result + length, rest, n);
        length += n;
        result[length] = 0;
        rest += n;
    }
    if (!length) strcpy(result, "/");
    if (strlen(result) >= size) return 0;
    strcpy(full, result);
    return 1;
}

int HostPathJoin(char *out, size_t size, const char *a, const char *b)
{
    return snprintf(out, size, "%s/%s", a, b) < (int)size;
}

int HostPathSetCurrent(const char *path) { RESOLVED(real, path); return chdir(real) == 0; }
int HostPathCurrent(char *out, size_t size) { return getcwd(out, size) != NULL; }

int HostDiskFree(const char *path, uint64_t *available, unsigned int *sector_count,
                 unsigned int *sector_bytes, unsigned int *free_clusters, unsigned int *total_clusters)
{
    RESOLVED(real, path ? path : ".");
    struct statvfs fs;
    if (statvfs(real, &fs) != 0) return 0;
    if (available) *available = (uint64_t)fs.f_bavail * fs.f_frsize;
    if (sector_count) {
        unsigned long cluster = fs.f_frsize ? fs.f_frsize : 4096;
        *sector_bytes = 512;
        *sector_count = (unsigned int)(cluster / 512 ? cluster / 512 : 1);
        *free_clusters = fs.f_bavail > 0xffffffffu ? 0xffffffffu : (unsigned int)fs.f_bavail;
        *total_clusters = fs.f_blocks > 0xffffffffu ? 0xffffffffu : (unsigned int)fs.f_blocks;
    }
    return 1;
}

int HostPathList(const char *folder, const char *pattern,
                 int (*visit)(const char *name, int is_dir, void *context), void *context)
{
    RESOLVED(real, folder);
    DIR *dir = opendir(real);
    if (!dir) return 0;
    struct dirent *entry;
    int going = 1;
    while (going && (entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (fnmatch(pattern, entry->d_name, FNM_CASEFOLD) != 0) continue;
        char child[HOST_PATH];
        struct stat st;
        if (snprintf(child, sizeof child, "%s/%s", real, entry->d_name) >= (int)sizeof child || lstat(child, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) continue;   /* links are skipped, as reparse points on Windows */
        going = visit(entry->d_name, S_ISDIR(st.st_mode), context);
    }
    closedir(dir);
    return 1;
}

int HostPathFromUtf8(const char *utf8, char *path, size_t size)
{
    if (strlen(utf8) >= size) return 0;
    strcpy(path, utf8);
    return 1;
}

int HostPathToUtf8(const char *path, char *utf8, size_t size) { return HostPathFromUtf8(path, utf8, size); }

/* ---- logging ------------------------------------------------------------------------------------ */

static int log_fd = -1, mirror_fd = -1, tee_read = -1;
static pthread_t tee_thread;
static int tee_running;

int HostOsStderrRedirected(void)
{
    struct stat st;
    if (fstat(2, &st) != 0) return 0;
    return S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode);
}

static void *tee_main(void *unused)
{
    (void)unused;
    static char buffer[16384];
    ssize_t got;
    while ((got = read(tee_read, buffer, sizeof buffer)) > 0) {
        if (write(log_fd, buffer, (size_t)got) < 0) { /* nothing to do */ }
        if (mirror_fd >= 0 && write(mirror_fd, buffer, (size_t)got) < 0) { /* the terminal went away */ }
    }
    return NULL;
}

/* The log file as stdout and stderr; with `console` the lines also go to the terminal the game
 * was started from (Linux has no console window to open). */
int HostOsOpenLog(const char *path, int console, int console_hidden, char *note, size_t note_size)
{
    (void)console_hidden;
    RESOLVED(real, path);
    log_fd = open(real, O_WRONLY | O_CREAT | O_EXCL | O_APPEND, 0644);
    if (log_fd < 0) return 0;
    int target = log_fd, mirrored = 0;
    if (console) {
        int pipe_fds[2];
        if (isatty(2) && (mirror_fd = dup(2)) >= 0 && pipe(pipe_fds) == 0) {
            tee_read = pipe_fds[0];
            if (pthread_create(&tee_thread, NULL, tee_main, NULL) == 0) {
                tee_running = 1;
                target = pipe_fds[1];
                mirrored = 1;
                snprintf(note, note_size, "the terminal");
            } else {
                close(pipe_fds[0]);
                close(pipe_fds[1]);
                close(mirror_fd);
                mirror_fd = -1;
                snprintf(note, note_size, "no terminal to show it on");
            }
        } else {
            if (mirror_fd >= 0) { close(mirror_fd); mirror_fd = -1; }
            snprintf(note, note_size, "no terminal to show it on");
        }
    }
    fflush(stdout);
    fflush(stderr);
    dup2(target, 1);
    dup2(target, 2);
    if (target != log_fd) close(target);   /* 1 and 2 are the pipe's only write ends: HostOsCloseLog ends the thread */
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    return mirrored ? 2 : 1;
}

void HostOsCloseLog(void)
{
    if (!tee_running) return;
    fflush(stderr);
    dup2(log_fd, 1);
    dup2(log_fd, 2);   /* the pipe's last write end closes: the thread ends */
    pthread_join(tee_thread, NULL);
    tee_running = 0;
}

int HostOsLinkTime(char *text, size_t size)
{
    snprintf(text, size, "?");
    return 0;
}

/* ---- child processes ------------------------------------------------------------------------- */

static char **own_arguments(void)
{
    static char buffer[16384];
    static char *argv[256];
    int fd = open("/proc/self/cmdline", O_RDONLY);
    ssize_t length = fd >= 0 ? read(fd, buffer, sizeof buffer - 1) : -1;
    if (fd >= 0) close(fd);
    int count = 0;
    for (ssize_t at = 0; length > 0 && at < length && count < 255; at += (ssize_t)strlen(buffer + at) + 1)
        argv[count++] = buffer + at;
    argv[count] = NULL;
    return argv;
}

unsigned long HostOsRunChild(const char *image)
{
    char **argv = own_arguments();
    pid_t parent = getpid();
    pid_t child = fork();
    if (child < 0) {
        fprintf(stderr, "Launch: could not start %s (error %d)\n", image, errno);
        return 1;
    }
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);   /* the game ends with this process */
        if (getppid() != parent) _exit(1);
        setenv("JA_LAUNCH_CHILD", "1", 1);
        char *fallback[2] = { (char *)image, NULL };
        execv(image, argv[0] ? argv : fallback);
        _exit(127);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) { }
    if (WIFEXITED(status)) return (unsigned long)WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128ul + (unsigned long)WTERMSIG(status);
    return 1;
}

int HostOsFreshImage(int attempt, char *image, size_t size)
{
    (void)attempt;
    return snprintf(image, size, "%s", HostOsExePath()) < (int)size && image[0];
}

void HostOsFreshImageDone(const char *image) { (void)image; }
void HostOsRemoveStaleImages(void) { }

void HostOsOpenDocument(const char *path)
{
    pid_t child = fork();
    if (child == 0) {
        execlp("xdg-open", "xdg-open", path, (char *)NULL);
        _exit(127);
    }
}
