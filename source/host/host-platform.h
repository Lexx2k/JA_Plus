/* The platform layer of the host: everything the game host needs from the operating system and
 * from a window system, behind one interface.
 *
 * Two parts, each with two implementations:
 *
 *   operating system   host-platform-os-win32.c (Windows)  host-platform-os-posix.c (Linux)
 *                      time, the fixed-address memory the DOS program needs, the fault handler
 *                      that turns the guest's interrupt, port and BIOS-area instructions into
 *                      host calls, files of the guest's DOS file layer, paths, processes.
 *
 *   window system      host-platform-win32.c (Win32/GDI/winmm, the reference backend; built by
 *                      source\build\build-host.cmd)  host-platform-sdl.c (SDL3; built by CMake)
 *                      window, presentation, keyboard and mouse, sound output, message boxes,
 *                      the folder dialog and the disc progress window.
 *
 * The host core (host.c and the modules) only calls these functions. What the window shows is
 * decided by the core (HostComposePicture, HostCompose); a backend only puts it on the screen.
 */
#ifndef HOST_PLATFORM_H
#define HOST_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include "host-clock.h"

#ifdef _WIN32
#define HOST_PATH 260          /* MAX_PATH: the Windows file layer's limit */
#define HOST_SLASH '\\'
#define HOST_SLASH_TEXT "\\"
#else
#define HOST_PATH 1024
#define HOST_SLASH '/'
#define HOST_SLASH_TEXT "/"
#endif

#if defined(_MSC_VER)
#define HOST_NORETURN __declspec(noreturn)
#define HOST_ALIGN16 __declspec(align(16))
#else
#define HOST_NORETURN __attribute__((noreturn))
#define HOST_ALIGN16 __attribute__((aligned(16)))
#endif

typedef struct HostRect { long left, top, right, bottom; } HostRect;

/* ==== operating system ======================================================================= */

uint64_t HostOsTicks(void);            /* milliseconds since some fixed point (GetTickCount64) */
unsigned HostOsDoubleClickMs(void);
uint64_t HostOsCounter(void);          /* high-resolution counter ... */
uint64_t HostOsCounterFrequency(void); /* ... and its ticks per second */
void HostOsSleep(unsigned int milliseconds);
HOST_NORETURN void HostOsExit(int status);
unsigned long HostOsLastError(void);   /* GetLastError / errno, for log lines */
unsigned long HostOsProcessId(void);

void HostOsLocalTime(HostTime *time);

/* Runs the game (everything after the launcher) and returns or exits with its status. The 64-bit
 * Windows build runs it on a fresh thread: Windows puts the first thread's stack over the video
 * memory at 0xA0000 in a process without large addresses. Elsewhere it is just game(). */
int HostOsRunGame(int (*game)(void));
void HostOsProfileStart(void);   /* JA_PROFILE=<file>: sample where the game thread runs (Windows only) */

const char *HostOsExePath(void);       /* full path of the running program, or "" */
uintptr_t HostOsImageBase(void);       /* load address of the program, for fault offsets */
const char *HostOsGetEnv(const char *name);
void HostOsSetEnv(const char *name, const char *value); /* NULL or "" removes it */

/* Memory. HostOsMapFixed: read/write memory at exactly `address` (the DOS program's video memory
 * and its start-up area), or NULL when something else lies there. */
void *HostOsMapFixed(uintptr_t address, size_t size);
void *HostOsAllocate(size_t size);     /* read/write, zero-filled, below 4 GB */
int HostOsMakeExecutable(void *address, size_t size);
int HostOsPrepareCode(void);           /* the translated code section writable (Linux; the Windows link does it) */
void HostOsReserveFixed(uintptr_t address, size_t size); /* test aid: take a range (JA_LAUNCH_TEST_VGA) */
void HostOsDescribeRange(uintptr_t from, uintptr_t to);  /* what lies in a range, into the log */

/* Faults. The translated program reaches DOS through instructions the host must catch: the
 * guest's own interrupt table (ud2), in/out (privileged), and the BIOS data area (0x400-0x4FF).
 * The handler sees a portable copy of the registers and returns 1 to continue at cpu->eip. */
typedef struct HostCpu {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, eflags, eip;
} HostCpu;
enum { HostFaultAccess = 1, HostFaultIllegal, HostFaultPrivileged, HostFaultSingleStep, HostFaultOther };
enum { HostAccessRead = 0, HostAccessWrite = 1, HostAccessExecute = 8, HostAccessUnknown = -1 };
typedef struct HostFault {
    int kind;
    unsigned long code;                /* the system's own code (exception code, signal number) */
    const unsigned char *pc;           /* the faulting instruction */
    uintptr_t address;                 /* HostFaultAccess: the data address */
    int operation;                     /* HostFaultAccess: HostAccess* */
} HostFault;
typedef int (*HostFaultHandler)(const HostFault *fault, HostCpu *cpu);
void HostOsInstallFaultHandler(HostFaultHandler handler);

/* The guest's DOS files. Access 0 read, 1 write, 2 both; create 1 = create or truncate. */
typedef intptr_t HostFile;             /* 0 = none */
HostFile HostFileOpen(const char *path, unsigned int access, int create);
int HostFileRead(HostFile file, void *buffer, unsigned int count, unsigned int *done);
int HostFileWrite(HostFile file, const void *buffer, unsigned int count, unsigned int *done);
int HostFileTruncate(HostFile file);   /* end of file at the current position */
int HostFileSeek(HostFile file, int64_t distance, int origin, uint64_t *position);
void HostFileClose(HostFile file);
int HostStdWrite(int handle, const void *buffer, unsigned int count, unsigned int *done); /* 1 stdout, 2 stderr */
int HostConsoleKeyReady(void);         /* a key waiting on the console (no game window) */
int HostConsoleKey(void);

/* Paths. Attributes as DOS reports them (0x10 folder, 0x01 read-only, ...); -1 when missing. */
long HostPathAttributes(const char *path);
int HostPathIsDir(const char *path);
int HostPathIsFile(const char *path);
long long HostPathSize(const char *path);  /* -1 when missing or a folder */
int HostPathDelete(const char *path);      /* also a read-only file when force */
int HostPathDeleteForce(const char *path);
int HostPathRename(const char *from, const char *to, int replace);
int HostPathCopy(const char *from, const char *to, int fail_if_exists);
int HostPathMakeDir(const char *path);     /* 1 = created, 0 = failed (HostPathExists tells why) */
void HostPathMakeDirs(const char *path);   /* every folder of a folder path */
void HostPathRemoveTree(const char *path);
int HostPathFull(const char *path, char *full, size_t size); /* absolute and normalised; 0 = failed */
int HostPathPhysicalDir(const char *path, char *full, size_t size); /* existing directory, following links */
int HostPathJoin(char *out, size_t size, const char *a, const char *b);
int HostPathSetCurrent(const char *path);
int HostPathCurrent(char *out, size_t size);
int HostPathModified(const char *path, long long *size, uint64_t *stamp); /* stamp: system file time */
int HostPathModifiedLocal(const char *path, HostTime *time); /* last write, local time */
int HostDiskFree(const char *path, uint64_t *available, unsigned int *sector_count,
                 unsigned int *sector_bytes, unsigned int *free_clusters, unsigned int *total_clusters);
/* Calls visit(name, is_dir, context) for every entry of `folder` whose name matches the pattern
 * (* and ?, no case); stops when visit returns 0. 0 = the folder could not be read. */
int HostPathList(const char *folder, const char *pattern,
                 int (*visit)(const char *name, int is_dir, void *context), void *context);
/* Names in settings.json are UTF-8; the file layer takes the system's own (the ANSI code page on
 * Windows, UTF-8 elsewhere). 0 = not representable. */
int HostPathFromUtf8(const char *utf8, char *path, size_t size);
int HostPathToUtf8(const char *path, char *utf8, size_t size);

/* Start-up and logging (host-launch.c). */
int HostOsStderrRedirected(void);      /* stderr is a file or a pipe (a test or a script) */
int HostOsOpenLog(const char *path, int console, int console_hidden, char *note, size_t note_size);
void HostOsCloseLog(void);             /* end of a supervised start: flush console mirror */
int HostOsLinkTime(char *text, size_t size); /* when the program was linked, "" if unknown */
/* Runs `image` (this program or a copy) with the same arguments, environment plus
 * JA_LAUNCH_CHILD=1, the same standard handles; the child ends with this process. Exit status. */
unsigned long HostOsRunChild(const char *image);
/* A program image for a fresh start after "could not map video memory": Windows needs a copy
 * under a new name (a new load address); elsewhere the program itself. */
int HostOsFreshImage(int attempt, char *image, size_t size);
void HostOsFreshImageDone(const char *image);
void HostOsRemoveStaleImages(void);
void HostOsOpenDocument(const char *path); /* the log file in the user's viewer */

/* ==== window system ========================================================================== */

/* The core, for the backends. */
int HostDisplayActive(void);           /* mode 13h with video memory: the game picture is shown */
const unsigned char *HostFrame(void);  /* the 320 x 200 frame */
const uint32_t *HostPalette(void);     /* 256 entries 0x00RRGGBB */
/* The picture (the part of the window without the black bars) as the window shows it, when it
 * is not just the frame scaled (zoomed-out map, bullet tracer): picture_w x picture_h pixels,
 * 0x00RRGGBB. NULL: show the frame scaled to the picture (nearest pixel). */
const uint32_t *HostComposePicture(int picture_w, int picture_h);
/* The 320 x 200 frame scaled to width x height, nearest pixel (stride in pixels). */
void HostScaleFrame(uint32_t *out, int stride, int width, int height, const unsigned char *frame, const uint32_t *colours);
/* Scale a 320 x 200 modal picture and draw its software pointer. */
const uint32_t *HostModalPicture(const uint32_t *source, unsigned revision, int mx, int my, int width, int height);
/* The whole client area as shown (bars, picture) into pixels (stride in pixels). */
void HostCompose(uint32_t *pixels, int width, int height, int stride);
void HostNotePaint(void);              /* a presentation reached the window */
const char *HostWindowTitle(void);     /* the game window's title, with the version (JA_BUILD_NUMBER) */
/* Input, in client pixels; event bits 1 move, 2/4 left down/up, 8/16 right, 32/64 middle. */
enum { HostMouseShift = 128 }; /* Shift held at button-down, in a live or recorded event */
void HostOnMouse(unsigned int event, int client_x, int client_y);
void HostOnFocusLost(void);            /* another window gets the button releases from now on */
void HostOnWheel(int delta);           /* 120 per notch, positive away from the player */
/* A key: PC scan code (set 1), the character it types (0 none), modifier bits as the BIOS keeps
 * them (1 right shift, 2 left shift, 4 ctrl, 8 alt, 16 scroll, 32 num, 64 caps lock), kind 0
 * plain key, 1 Alt + letter, 2 F10; repeat 1 for auto-repeat. */
void HostOnKey(unsigned int scan, unsigned int character, unsigned int modifiers, int kind, int repeat);
void HostOnClose(void);                /* the window was closed */
void HostOnPlacementChanged(void);     /* moved or sized by the player: remember it */
int HostOnRestorePlacement(HostRect *normal, int *maximized); /* the remembered placement */
void HostOnSavePlacement(const HostRect *normal, int maximized);

/* Window settings for the backends (host-mods-window.c). */
int HostWindowReadSettings(int *fullscreen, long *width, long *height);
void HostWindowNoteFullscreen(int on);
int HostWindowFullscreen(void);
int HostWindowWide(void); /* last computed picture uses expanded tactical coordinates */
int HostWideTacticalActive(void);
void HostWaitForTacticalFrame(void);
int HostTacticalFramePending(void);
int HostWideInventoryVisible(void);
int HostTacticalOverviewActive(void);
void HostWindowPicture(const HostRect *client, HostRect *picture);

/* The backend. */
int HostDisplayCreate(void);           /* the window (hidden), client 1280 x 800 */
int HostDisplayExists(void);
void HostDisplayShow(void);            /* first show: placement, settings.json size and mode */
void HostDisplayApplySettings(void);   /* settings.json size, mode and aspect again (settings screen) */
void HostDisplayHide(void);            /* text mode */
int HostDisplayVisible(void);
void HostDisplayClient(int *width, int *height);
void HostDisplayWarpPointer(int client_x, int client_y);   /* move the real pointer (game mouse warps); only while the window has the focus and the pointer is in it */
void HostDisplayPresent(void);         /* show the current frame now */
void HostDisplayPump(void);            /* handle window and input events */
void HostDisplayRelease(void);         /* release a confined pointer */
void HostDisplaySavePlacement(void);   /* remember where the window is (settings.json) */
unsigned int HostKeyModifiers(void);   /* the modifier bits of HostOnKey, as the keyboard is now */
int HostDisplayReadBack(uint32_t *pixels, int width, int height); /* what is on screen */
void HostDisplayReportPointer(void);   /* report the real pointer again (zoom changes the view) */
void HostOnScreenshot(void);
void HostDisplayPostKey(unsigned int vk, int alt); /* scripted input (JA_PROBE_EVENTS) */
void HostDisplayPostMouse(unsigned int event, int client_x, int client_y);
void HostDisplayPostClose(void);
int HostKeyLeftCtrl(void);             /* the left Ctrl key is down */
const char *HostDisplayName(void);     /* "Windows" or "SDL", for log lines */

/* Message boxes (host-launch.c). Buttons: */
enum { HostAskOk, HostAskOkCancel, HostAskYesNo };
enum { HostIconInfo, HostIconWarning, HostIconError };
enum { HostAnswerOk = 1, HostAnswerCancel = 2, HostAnswerYes = 6, HostAnswerNo = 7 }; /* IDOK ... */
int HostAsk(const char *utf8_text, int buttons, int icon, int default_no);
int HostPickFolder(const char *title, char *utf8, size_t size); /* 0 = cancelled */
void HostProgressOpen(void);
void HostProgressText(const char *text);
void HostProgressClose(void);

/* Sound output: render(out, frames) fills interleaved stereo 16-bit samples. */
int HostAudioOpen(unsigned int rate, unsigned int block_frames, void (*render)(short *out, unsigned int frames));
void HostAudioClose(void);
typedef struct HostThread HostThread;
HostThread *HostThreadStart(int (*work)(void *), void *context);
void HostThreadJoin(HostThread *thread);
typedef struct HostMutex HostMutex;
HostMutex *HostMutexCreate(void);
void HostMutexLock(HostMutex *mutex);
void HostMutexUnlock(HostMutex *mutex);
void HostMutexDestroy(HostMutex *mutex);

#endif
