/* The small system layer of the feature modules (host-mods*.c, host-maps.c): files, folders,
 * environment, time, and the few string functions that C itself lacks or that the Windows C
 * library spells differently. The modules use only standard C plus this header, so they build
 * unchanged on Windows, Linux and macOS.
 *
 * host-sys.c has two implementations: Win32 (when _WIN32 is defined and HOST_SYS_FORCE_POSIX is
 * not) and POSIX. The Win32 one calls exactly what the modules called before (the ANSI "...A"
 * functions, the secure C library functions with _TRUNCATE), so the Windows build behaves as it
 * did. Paths are char strings: the ANSI code page on Windows (as before), UTF-8 elsewhere.
 *
 * Return conventions follow the calls they replace: "1 = done, 0 = failed" for actions, and the
 * Windows rule "length, or the size needed when it does not fit" for host_getenv and
 * host_exe_path.
 */
#ifndef HOST_SYS_H
#define HOST_SYS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "host-clock.h"

#if defined(_WIN32) && !defined(HOST_SYS_FORCE_POSIX)
#define HOST_SYS_WIN32 1
#define HOST_MAX_PATH  260          /* MAX_PATH: the buffers keep the sizes they had */
#define HOST_SEP       "\\"
#define HOST_SEP_CHAR  '\\'
#else
#define HOST_SYS_POSIX 1
#define HOST_MAX_PATH  1024
#define HOST_SEP       "/"
#define HOST_SEP_CHAR  '/'
#endif

#define HOST_MIN(a, b) ((a) < (b) ? (a) : (b))
#define HOST_MAX(a, b) ((a) > (b) ? (a) : (b))
#define HOST_COUNT(a)  (sizeof(a) / sizeof((a)[0]))

/* ---- strings ------------------------------------------------------------------------------ */

/* snprintf that always ends the text: when it does not fit, the text is cut at size - 1 and the
 * result is -1 (Windows: _snprintf_s(out, size, _TRUNCATE, ...)). Otherwise the length. */
int host_snprintf(char *out, size_t size, const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;
/* Copies / appends as much of text as fits and always ends the result (strncpy_s / strncat_s
 * with _TRUNCATE). 1 when all of it fitted. */
int host_strcpy(char *out, size_t size, const char *text);
int host_strcat(char *out, size_t size, const char *text);
int host_stricmp(const char *a, const char *b);               /* ASCII case-insensitive */
int host_strnicmp(const char *a, const char *b, size_t count);
char *host_strdup(const char *text);                          /* malloc'd copy, NULL when out of memory */

/* ---- environment and program -------------------------------------------------------------- */

/* Copies the variable into out. Returns its length, 0 when it is not set or empty, or the size
 * needed (>= size) when it does not fit (GetEnvironmentVariableA). */
size_t host_getenv(const char *name, char *out, size_t size);
/* Full path of the running program. Returns its length, 0 on failure, or size when it did not fit
 * (GetModuleFileNameA). */
size_t host_exe_path(char *out, size_t size);
/* Folder of the running program, without a separator at the end. 1 when it fits. */
int host_exe_dir(char *out, size_t size);

/* ---- files and folders -------------------------------------------------------------------- */

typedef struct HostFileInfo {
    int is_dir;
    uint64_t size;
    int64_t modified;     /* last write time; only compared for equality (Win32: FILETIME, POSIX: ns) */
} HostFileInfo;

int host_path_exists(const char *path);          /* a file or a folder */
int host_file_exists(const char *path);          /* a file, not a folder */
int host_dir_exists(const char *path);
int host_file_info(const char *path, HostFileInfo *info);   /* 0 when it does not exist */
int host_mkdir(const char *path);                /* one level; 1 when made, 0 when not (also when it exists) */
int host_mkdirs(const char *path);               /* with its parents; 1 when the folder exists afterwards */
int host_rmdir(const char *path);                /* removes an empty directory only */
int host_plain_directory(const char *path);     /* excludes symlinks and Win32 reparse points */
/* Pin the plain parent while renaming its entry: 1 moved, -1 absent, 0 failed. */
int host_rename_child(const char *parent, const char *child, const char *target);
int host_remove_private_tree(const char *path);  /* removes links themselves, never follows them */
FILE *host_try_file_lock(const char *path);       /* exclusive until fclose or process exit */
int host_delete_file(const char *path);
int host_copy_file(const char *from, const char *to);       /* replaces to */
/* Puts from in place of to, replacing it, in one step where the system allows (MoveFileEx with
 * MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH; rename on POSIX). */
int host_replace_file(const char *from, const char *to);

/* Opens like fopen; on Windows like fopen_s (the file is not shared while open), which is what
 * the modules used. */
FILE *host_fopen(const char *path, const char *mode);

/* The whole file in one malloc'd block with a 0 byte after it. Returns 1 when read, 0 when the
 * file cannot be opened or read, -1 when it is larger than limit (*size says how large). */
int host_read_file(const char *path, size_t limit, unsigned char **data, size_t *size);

/* Calls each(name, is_dir, context) for the entries of folder whose name matches pattern
 * (* and ?, letters in any case, as on Windows). A non-zero return stops the listing. Returns
 * the number of entries passed, -1 when the folder cannot be listed. Names are the bare names.
 * Entries may be deleted from inside the callback. */
typedef int (*HostDirEach)(const char *name, int is_dir, void *context);
int host_list_dir(const char *folder, const char *pattern, HostDirEach each, void *context);
/* The matching rule of host_list_dir, for callers that need it. */
int host_wildcard_match(const char *pattern, const char *name);

/* ---- time --------------------------------------------------------------------------------- */

/* Milliseconds since some start, wrapping at 2^32 like GetTickCount. */
uint32_t host_ticks_ms(void);

void host_local_time(HostTime *now);

#endif
