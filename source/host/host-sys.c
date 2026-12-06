/* The system layer of the feature modules: see host-sys.h. Win32 first, POSIX below. */
#if !(defined(_WIN32) && !defined(HOST_SYS_FORCE_POSIX))
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1
#endif
#include "host-sys.h"
#include "host-clock.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ---- shared by both: the virtual clock (host-clock.h) ------------------------------------------ */

uint32_t host_virtual_step_ns;
uint64_t host_virtual_ns;

int host_virtual_local_time(HostTime *time)
{
    if (!host_virtual_step_ns) return 0;
    static const unsigned char month_days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    uint64_t ms = host_virtual_ns / 1000000, seconds = ms / 1000 + 12 * 3600;   /* from 2026-01-05 00:00 */
    unsigned days = (unsigned)(seconds / 86400), day = 5 + days, month = 1, year = 2026;
    unsigned length;
    while (day > (length = month_days[month - 1] + (unsigned)(month == 2 && year % 4 == 0))) {
        day -= length;
        if (++month > 12) { month = 1; ++year; }
    }
    time->year = year;
    time->month = month;
    time->day = day;
    time->day_of_week = (1 + days) % 7;   /* 2026-01-05 is a Monday */
    time->hour = (unsigned)(seconds % 86400 / 3600);
    time->minute = (unsigned)(seconds % 3600 / 60);
    time->second = (unsigned)(seconds % 60);
    time->millisecond = (unsigned)(ms % 1000);
    return 1;
}

/* ---- shared by both: matching and case-insensitive comparison --------------------------------- */

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

int host_wildcard_match(const char *pattern, const char *name)
{
    const char *star = NULL, *resume = NULL;
    while (*name) {
        if (*pattern == '*') {
            star = pattern++;
            resume = name;
        } else if (*pattern == '?' || (*pattern && lower((unsigned char)*pattern) == lower((unsigned char)*name))) {
            ++pattern;
            ++name;
        } else if (star) {
            pattern = star + 1;
            name = ++resume;
        } else {
            return 0;
        }
    }
    while (*pattern == '*') ++pattern;
    return *pattern == '\0';
}

int host_strcpy(char *out, size_t size, const char *text)
{
    if (!size) return 0;
    size_t length = strlen(text);
    size_t copy = length < size ? length : size - 1;
    memcpy(out, text, copy);
    out[copy] = '\0';
    return copy == length;
}

int host_strcat(char *out, size_t size, const char *text)
{
    size_t used = strnlen(out, size);
    if (used >= size) return 0;
    return host_strcpy(out + used, size - used, text);
}

char *host_strdup(const char *text)
{
    size_t length = strlen(text) + 1;
    char *copy = malloc(length);
    if (copy) memcpy(copy, text, length);
    return copy;
}

int host_snprintf(char *out, size_t size, const char *format, ...)
{
    va_list args;
    if (!size) return -1;
    va_start(args, format);
    int length = vsnprintf(out, size, format, args);
    va_end(args);
    if (length < 0) { out[0] = '\0'; return -1; }
    if ((size_t)length >= size) { out[size - 1] = '\0'; return -1; }
    return length;
}


#if defined(HOST_SYS_WIN32)
/* ============================================================================================== */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <share.h>

int host_stricmp(const char *a, const char *b) { return _stricmp(a, b); }
int host_strnicmp(const char *a, const char *b, size_t count) { return _strnicmp(a, b, count); }

size_t host_getenv(const char *name, char *out, size_t size)
{
    return GetEnvironmentVariableA(name, out, (DWORD)size);
}

size_t host_exe_path(char *out, size_t size)
{
    return GetModuleFileNameA(NULL, out, (DWORD)size);
}

int host_path_exists(const char *path)
{
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

int host_file_exists(const char *path)
{
    DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

int host_dir_exists(const char *path)
{
    DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

int host_file_info(const char *path, HostFileInfo *info)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) return 0;
    info->is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    info->size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    info->modified = (int64_t)(((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime);
    return 1;
}

int host_mkdir(const char *path) { return CreateDirectoryA(path, NULL) != 0; }
int host_rmdir(const char *path) { return RemoveDirectoryA(path) != 0; }
FILE *host_try_file_lock(const char *path) { return _fsopen(path, "ab", _SH_DENYRW); }
int host_delete_file(const char *path) { return DeleteFileA(path) != 0; }
int host_copy_file(const char *from, const char *to) { return CopyFileA(from, to, FALSE) != 0; }

int host_replace_file(const char *from, const char *to)
{
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

FILE *host_fopen(const char *path, const char *mode)
{
    FILE *file = NULL;
    if (fopen_s(&file, path, mode) != 0) return NULL;
    return file;
}

int host_read_file(const char *path, size_t limit, unsigned char **data, size_t *size)
{
    *data = NULL;
    *size = 0;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER length;
    int result = 0;
    if (GetFileSizeEx(file, &length)) {
        *size = (size_t)length.QuadPart;
        if ((unsigned long long)length.QuadPart > limit) {
            result = -1;
        } else {
            unsigned char *bytes = malloc((size_t)length.QuadPart + 1);
            DWORD read = 0;
            if (bytes && (length.QuadPart == 0 ||
                          (ReadFile(file, bytes, (DWORD)length.QuadPart, &read, NULL) && read == (DWORD)length.QuadPart))) {
                bytes[length.QuadPart] = 0;
                *data = bytes;
                result = 1;
            } else {
                free(bytes);
            }
        }
    }
    CloseHandle(file);
    return result;
}

int host_list_dir(const char *folder, const char *pattern, HostDirEach each, void *context)
{
    char search_path[MAX_PATH];
    WIN32_FIND_DATAA found;
    if (host_snprintf(search_path, sizeof search_path, "%s\\%s", folder, pattern) < 0) return -1;
    HANDLE search = FindFirstFileA(search_path, &found);
    if (search == INVALID_HANDLE_VALUE) return -1;
    int count = 0;
    int stopped = 0;
    do {
        ++count;
        if (each(found.cFileName, (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, context)) { stopped = 1; break; }
    } while (FindNextFileA(search, &found));
    if (!stopped && GetLastError() != ERROR_NO_MORE_FILES) count = -1;
    FindClose(search);
    return count;
}

uint32_t host_ticks_ms(void)
{
    if (host_virtual_step_ns) return (uint32_t)(host_virtual_ns / 1000000);
    return GetTickCount();
}

void host_local_time(HostTime *now)
{
    if (host_virtual_local_time(now)) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    now->year = t.wYear;
    now->month = t.wMonth;
    now->day = t.wDay;
    now->hour = t.wHour;
    now->minute = t.wMinute;
    now->second = t.wSecond;
    now->day_of_week = t.wDayOfWeek;
    now->millisecond = t.wMilliseconds;
}

#else
/* ============================================================================================== */
#if defined(_WIN32)
#include <share.h>
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

int host_stricmp(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        int x = lower((unsigned char)*a), y = lower((unsigned char)*b);
        if (x != y || !x) return x - y;
    }
}

int host_strnicmp(const char *a, const char *b, size_t count)
{
    for (; count; --count, ++a, ++b) {
        int x = lower((unsigned char)*a), y = lower((unsigned char)*b);
        if (x != y || !x) return x - y;
    }
    return 0;
}

size_t host_getenv(const char *name, char *out, size_t size)
{
    const char *value = getenv(name);
    size_t length = value ? strlen(value) : 0;
    if (!length) { if (size) out[0] = '\0'; return 0; }
    if (length >= size) return length + 1;
    memcpy(out, value, length + 1);
    return length;
}

size_t host_exe_path(char *out, size_t size)
{
    if (!size) return 0;
#if defined(__linux__) || defined(__CYGWIN__)
    ssize_t length = readlink("/proc/self/exe", out, size);
    if (length <= 0) return 0;
    if ((size_t)length >= size) { out[size - 1] = '\0'; return size; }
    out[length] = '\0';
    return (size_t)length;
#elif defined(__APPLE__)
    char raw[4096], real[4096];
    uint32_t room = sizeof raw;
    if (_NSGetExecutablePath(raw, &room) != 0) return 0;
    const char *path = realpath(raw, real) ? real : raw;
    size_t length = strlen(path);
    if (length >= size) { memcpy(out, path, size - 1); out[size - 1] = '\0'; return size; }
    memcpy(out, path, length + 1);
    return length;
#elif defined(__FreeBSD__)
    ssize_t length = readlink("/proc/curproc/file", out, size);
    if (length <= 0) return 0;
    if ((size_t)length >= size) { out[size - 1] = '\0'; return size; }
    out[length] = '\0';
    return (size_t)length;
#else
    out[0] = '\0';   /* no portable way: callers fall back as when the path does not fit */
    return 0;
#endif
}

static int stat_path(const char *path, struct stat *st)
{
    return stat(path, st) == 0;
}

int host_path_exists(const char *path) { struct stat st; return stat_path(path, &st); }
int host_file_exists(const char *path) { struct stat st; return stat_path(path, &st) && !S_ISDIR(st.st_mode); }
int host_dir_exists(const char *path) { struct stat st; return stat_path(path, &st) && S_ISDIR(st.st_mode); }

int host_file_info(const char *path, HostFileInfo *info)
{
    struct stat st;
    if (!stat_path(path, &st)) return 0;
    info->is_dir = S_ISDIR(st.st_mode) != 0;
    info->size = (uint64_t)st.st_size;
#if defined(__APPLE__)
    info->modified = (int64_t)st.st_mtimespec.tv_sec * 1000000000 + st.st_mtimespec.tv_nsec;
#elif defined(_WIN32)
    info->modified = (int64_t)st.st_mtime * 1000000000;   /* MinGW test build: seconds only */
#else
    info->modified = (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec;
#endif
    return 1;
}

int host_mkdir(const char *path)
{
#if defined(_WIN32)
    return mkdir(path) == 0;   /* MinGW (syntax and test builds of this branch) */
#else
    return mkdir(path, 0777) == 0;
#endif
}

int host_rmdir(const char *path) { return rmdir(path) == 0; }
FILE *host_try_file_lock(const char *path)
{
#if defined(_WIN32)
    return _fsopen(path, "ab", _SH_DENYRW);
#else
    FILE *file = fopen(path, "ab");
    struct flock lock = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    if (file && fcntl(fileno(file), F_SETLK, &lock) != 0) { fclose(file); return NULL; }
    return file;
#endif
}
int host_delete_file(const char *path) { return unlink(path) == 0; }

int host_copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in) return 0;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return 0; }
    char buffer[65536];
    size_t got;
    int good = 1;
    while ((got = fread(buffer, 1, sizeof buffer, in)) > 0)
        if (fwrite(buffer, 1, got, out) != got) { good = 0; break; }
    if (ferror(in)) good = 0;
    fclose(in);
    if (fclose(out) != 0) good = 0;
    if (!good) unlink(to);
    return good;
}

int host_replace_file(const char *from, const char *to)
{
#if !defined(_WIN32)
    int fd = open(from, O_RDONLY);   /* MOVEFILE_WRITE_THROUGH: the data is on the disk first */
    if (fd >= 0) { fsync(fd); close(fd); }
#endif
    return rename(from, to) == 0;
}

FILE *host_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}

int host_read_file(const char *path, size_t limit, unsigned char **data, size_t *size)
{
    *data = NULL;
    *size = 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    struct stat st;
    int result = 0;
    if (fstat(fileno(file), &st) == 0 && !S_ISDIR(st.st_mode)) {
        *size = (size_t)st.st_size;
        if ((unsigned long long)st.st_size > limit) {
            result = -1;
        } else {
            unsigned char *bytes = malloc((size_t)st.st_size + 1);
            if (bytes && fread(bytes, 1, (size_t)st.st_size, file) == (size_t)st.st_size) {
                bytes[st.st_size] = 0;
                *data = bytes;
                result = 1;
            } else {
                free(bytes);
            }
        }
    }
    fclose(file);
    return result;
}

int host_list_dir(const char *folder, const char *pattern, HostDirEach each, void *context)
{
    DIR *dir = opendir(folder);
    if (!dir) return -1;
    /* Names first, then the calls: the callback may delete entries. */
    char **names = NULL;
    size_t count = 0, room = 0;
    struct dirent *entry;
    int failed = 0;
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) { failed = errno != 0; break; }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") ||
            !host_wildcard_match(pattern, entry->d_name)) continue;
        if (count == room) {
            size_t more = room ? room * 2 : 32;
            char **grown = realloc(names, more * sizeof *names);
            if (!grown) { failed = 1; break; }
            names = grown;
            room = more;
        }
        names[count] = host_strdup(entry->d_name);
        if (!names[count]) { failed = 1; break; }
        ++count;
    }
    closedir(dir);
    int passed = 0, stop = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!stop) {
            char path[HOST_MAX_PATH * 2];
            struct stat st;
            int is_dir = host_snprintf(path, sizeof path, "%s/%s", folder, names[i]) >= 0 &&
                         stat(path, &st) == 0 && S_ISDIR(st.st_mode);
            ++passed;
            stop = each(names[i], is_dir, context) != 0;
        }
        free(names[i]);
    }
    free(names);
    return !failed && passed ? passed : -1;   /* as FindFirstFile: no match is a failure */
}

uint32_t host_ticks_ms(void)
{
    if (host_virtual_step_ns) return (uint32_t)(host_virtual_ns / 1000000);
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u);
}

void host_local_time(HostTime *now)
{
    if (host_virtual_local_time(now)) return;
    time_t seconds = time(NULL);
    struct tm t;
#if defined(_WIN32)
    localtime_s(&t, &seconds);   /* MinGW test build */
#else
    localtime_r(&seconds, &t);
#endif
    now->year = (unsigned)t.tm_year + 1900u;
    now->month = (unsigned)t.tm_mon + 1u;
    now->day = (unsigned)t.tm_mday;
    now->hour = (unsigned)t.tm_hour;
    now->minute = (unsigned)t.tm_min;
    now->second = (unsigned)t.tm_sec;
    now->day_of_week = (unsigned)t.tm_wday;
    now->millisecond = 0;
}

#endif

/* ---- shared: built on the functions above ------------------------------------------------------ */

int host_exe_dir(char *out, size_t size)
{
    size_t length = host_exe_path(out, size);
    if (!length || length >= size) { if (size) out[0] = '\0'; return 0; }
    char *slash = strrchr(out, HOST_SEP_CHAR);
#if defined(HOST_SYS_WIN32)
    char *other = strrchr(out, '/');
    if (other && (!slash || other > slash)) slash = other;
#endif
    if (!slash) { out[0] = '\0'; return 0; }
    *slash = '\0';
    return 1;
}

#if defined(_WIN32)
#if !defined(HOST_SYS_WIN32)
#include <windows.h>
#endif
int host_plain_directory(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

static int remove_private_child(const char *name, int is_dir, void *context)
{
    (void)is_dir;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    char child[HOST_MAX_PATH];
    return host_snprintf(child, sizeof child, "%s\\%s", (const char *)context, name) < 0 ||
           !host_remove_private_tree(child);
}

int host_rename_child(const char *parent, const char *child, const char *target)
{
    HANDLE h = CreateFileA(parent, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION info;
    char source[HOST_MAX_PATH];
    int ok = GetFileInformationByHandle(h, &info) && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
             !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !strpbrk(child, "/\\") && strcmp(child, ".") &&
             strcmp(child, "..") && host_snprintf(source, sizeof source, "%s\\%s", parent, child) >= 0;
    if (ok && !MoveFileA(source, target)) ok = GetLastError() == ERROR_FILE_NOT_FOUND ? -1 : 0;
    CloseHandle(h);
    return ok;
}

int host_remove_private_tree(const char *path)
{
    /* Open the directory itself and deny renames while its children are enumerated. */
    HANDLE h = CreateFileA(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(h, &info)) {
        CloseHandle(h);
        return 0;
    }
    DWORD a = info.dwFileAttributes;
    if ((a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT))
        host_list_dir(path, "*", remove_private_child, (void *)path);
    CloseHandle(h);
    return a & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryA(path) != 0 : DeleteFileA(path) != 0;
}
#else
int host_plain_directory(const char *path)
{
    struct stat s;
    return lstat(path, &s) == 0 && S_ISDIR(s.st_mode);
}

static int remove_private_at(int parent, const char *name)
{
    struct stat s;
    if (fstatat(parent, name, &s, AT_SYMLINK_NOFOLLOW) != 0) return errno == ENOENT;
    if (!S_ISDIR(s.st_mode)) return unlinkat(parent, name, 0) == 0;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return 0;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return 0;
    }
    int ok = 1;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (!remove_private_at(fd, entry->d_name)) {
            ok = 0;
            break;
        }
    }
    closedir(dir);
    return ok && unlinkat(parent, name, AT_REMOVEDIR) == 0;
}

int host_rename_child(const char *parent, const char *child, const char *target)
{
    if (!child[0] || strchr(child, '/') || !strcmp(child, ".") || !strcmp(child, "..")) return 0;
    int fd = open(parent, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return 0;
    int ok = renameat(fd, child, AT_FDCWD, target) == 0 ? 1 : (errno == ENOENT ? -1 : 0);
    close(fd);
    return ok;
}

int host_remove_private_tree(const char *path) { return remove_private_at(AT_FDCWD, path); }
#endif

int host_mkdirs(const char *path)
{
    char work[HOST_MAX_PATH * 2];
    if (host_dir_exists(path)) return 1;
    if (host_snprintf(work, sizeof work, "%s", path) < 0) return 0;
    size_t length = strlen(work);
    while (length > 1 && (work[length - 1] == '/' || work[length - 1] == HOST_SEP_CHAR)) work[--length] = '\0';
    for (size_t i = 1; i < length; ++i) {
        if (work[i] != '/' && work[i] != HOST_SEP_CHAR) continue;
        if (i == 2 && work[1] == ':') continue;   /* C:\ */
        char keep = work[i];
        work[i] = '\0';
        if (!host_dir_exists(work)) host_mkdir(work);
        work[i] = keep;
    }
    host_mkdir(work);
    return host_dir_exists(work);
}
