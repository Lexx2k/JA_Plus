/* Stage 1 ptrofs experiment: generated from x64\host\host64.c by make-host-ptrofs.js for the llasm
   -ptrofs build. Guest addresses are offsets from pointer_offset (= cpu->_pointer_offset); the guest 4 GB
   window lies above 4 GB. Every change against host64.c is marked "ptrofs:". Original header follows.

   Stage 1 experiment: minimal 64-bit Windows host for the unpatched game translated by SR's x64
   output. A cut-down copy of src\host\host.c and host-timer.c: DOS and DPMI interrupts, file access,
   timers, keyboard queue, mouse callback, VGA frame. No window and no sound: frames are written
   as BMP files on request (probe events), exactly as the hidden test mode of the real host does.

   What differs from the 32-bit host:
   - guest addresses are 32-bit values, converted with G(); host pointers handed to the guest
     go through P32(), which stops the program if one does not fit (the exe is linked below 2 GB
     with /LARGEADDRESSAWARE:NO, so they always fit);
   - the guest is entered through RunGuest/CallGuest (startup64.asm) with an SR _stack block;
   - interrupts, ports and low-memory moves arrive as plain C calls from SR's x64-support files,
     no exception handler is needed for them. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { void *esp; void *stack_bottom, *stack_top; } _stack;   /* SR x64_stack.h */

typedef struct Registers {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, flags, eip;
} Registers;

typedef struct RealRegisters {
    uint32_t edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    uint16_t flags, es, ds, fs, gs, ip, cs, sp, ss;
} RealRegisters;

extern void RunGuest(_stack *stack);
extern void CallGuest(_stack *stack, uint32_t address, const uint32_t regs[4], uint32_t stack_argument);
extern char guest_entry, stack_start, guest_mouse_handler;
extern unsigned char guest_keys[], guest_key_read, guest_key_write, guest_key_count, guest_intro_skip;
uint32_t X86_InterruptFlag = 1;

static _stack guest_stack;
static void run_benchmarks(void);
static unsigned char low[0x100000], ports[65536], logged_port[65536];
static unsigned char startup[32];
static uint32_t vectors[256], real_vectors[256];
static unsigned char *conventional;
static size_t conventional_used = 0x2000;
static uint32_t descriptor_base[32];
static unsigned int descriptor_count;
static HANDLE files[32];
static ULONGLONG started, video_started;
static unsigned int interrupt_log_count;
static unsigned int mouse_x = 320, mouse_y = 100;
static unsigned int mouse_min_x, mouse_max_x = 639, mouse_min_y, mouse_max_y = 199;
static unsigned int mouse_buttons, mouse_callback_mask;
static unsigned int mouse_event_read, mouse_event_count;
static uint32_t mouse_events[32][4];
uint32_t mouse_delivery[4];   /* 32-bit twin only */
static const char *write_root;
static unsigned char *video;
static unsigned int display_mode = 3;
static unsigned int dac_component;
static uint64_t clock_start, clock_frequency, next_frame;
static struct { BITMAPINFOHEADER header; RGBQUAD colors[256]; } vga_bitmap;
static struct ProbeEvent { unsigned int elapsed, first, second; char action[8]; } probe_events[256];
static unsigned int probe_count, probe_next;
static const char *probe_event_path;
static ULONGLONG probe_last_read;
static uint64_t tick_calls;
uint32_t guest_calls;   /* also counted by startup32.asm */
static uint32_t last_guest_pc;

/* ptrofs: guest address <-> host pointer. pointer_offset is the host address of guest address 0. */
uint64_t pointer_offset;
#define G(address) ((void *)(uintptr_t)(pointer_offset + (uint32_t)(address)))

static uint32_t P32(const void *pointer)
{
    uint64_t offset = (uint64_t)(uintptr_t)pointer - pointer_offset;
    if (!pointer) return 0;
    if ((uint64_t)(uintptr_t)pointer < pointer_offset || offset >> 32) {
        fprintf(stderr, "Host pointer %p is outside the guest window at %p\n", pointer, (void *)(uintptr_t)pointer_offset);
        ExitProcess(102);
    }
    return (uint32_t)offset;
}

/* ptrofs: DOS memory blocks (int 21h AH=48h) come from an arena reserved inside the guest window,
   committed in 64 KB steps (host64.c: VirtualAlloc(NULL, ...), also 64 KB granular and zeroed). */
static unsigned char *arena_base, *arena_next, *arena_end;

static void *guest_alloc(size_t bytes)
{
    size_t size = (bytes + 0xffff) & ~(size_t)0xffff;
    if (!arena_base || size > (size_t)(arena_end - arena_next)) return NULL;
    void *block = VirtualAlloc(arena_next, size, MEM_COMMIT, PAGE_READWRITE);
    if (block) arena_next += size;
    return block;
}

static uint64_t clock_ticks(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return (uint64_t)value.QuadPart;
}

static uint32_t dos_ticks(void)
{
    return (uint32_t)((GetTickCount64() - started) * 1193182 / 65536000);
}

static uint64_t elapsed_microseconds(void)
{
    uint64_t ticks = clock_ticks() - clock_start;
    return (ticks / clock_frequency) * 1000000 + (ticks % clock_frequency) * 1000000 / clock_frequency;
}

/* ---- timers (host-timer.c with 32-bit guest callback addresses) ---- */

typedef struct GuestTimer { uint32_t callback; uint64_t period, due; int running; } GuestTimer;
static GuestTimer timers[32];
static uint64_t next_deadline = UINT64_MAX;
static unsigned int next_timer, dispatch_count;
uint32_t guest_timer_callback;   /* 32-bit twin: dispatched by startup32.asm */
int guest_timer_active;

static GuestTimer *get_timer(int handle)
{
    if (handle < 0 || handle >= 32) return NULL;
    return timers[handle].callback ? &timers[handle] : NULL;
}

static void update_deadline(void)
{
    next_deadline = UINT64_MAX;
    for (unsigned int i = 0; i < 32; ++i)
        if (timers[i].running && timers[i].due < next_deadline) next_deadline = timers[i].due;
}

uint32_t HostRegisterTimer(const uint32_t *args)
{
    if (!args[0]) return (uint32_t)-1;
    for (unsigned int i = 0; i < 32; ++i) {
        if (!timers[i].callback) {
            timers[i] = (GuestTimer){ args[0], clock_frequency / 18, 0, 0 };
            return i;
        }
    }
    return (uint32_t)-1;
}

uint32_t HostSetTimerPeriod(const uint32_t *args)
{
    GuestTimer *timer = get_timer((int)args[0]);
    if (!timer || !args[1]) return 0;
    timer->period = (clock_frequency * args[1]) / 1000000;
    if (!timer->period) timer->period = 1;
    if (timer->running) {
        timer->due = clock_ticks() + timer->period;
        update_deadline();
    }
    fprintf(stderr, "Guest timer %d interval %u us\n", (int)args[0], args[1]);
    return 0;
}

uint32_t HostSetTimerFrequency(const uint32_t *args)
{
    uint32_t period[2] = { args[0], args[1] ? 1000000 / args[1] : 0 };
    return HostSetTimerPeriod(period);
}

uint32_t HostStartTimer(const uint32_t *args)
{
    GuestTimer *timer = get_timer((int)args[0]);
    if (timer && !timer->running) {
        timer->running = 1;
        timer->due = clock_ticks() + timer->period;
        update_deadline();
    }
    return 0;
}

uint32_t HostReleaseTimer(const uint32_t *args)
{
    GuestTimer *timer = get_timer((int)args[0]);
    if (timer) {
        *timer = (GuestTimer){ 0 };
        update_deadline();
    }
    return 0;
}

static void timer_poll(void)
{
    if (guest_timer_active || guest_timer_callback || next_deadline == UINT64_MAX) return;
    uint64_t now = clock_ticks();
    if (now < next_deadline) return;
    for (unsigned int i = 0; i < 32; ++i) {
        unsigned int index = (next_timer + i) % 32;
        GuestTimer *timer = &timers[index];
        if (!timer->running || now < timer->due) continue;
        timer->due += timer->period;
        if (now > timer->due && now - timer->due > 4 * timer->period)
            timer->due = now + timer->period;
        guest_timer_callback = timer->callback;
        next_timer = (index + 1) % 32;
        ++dispatch_count;
        update_deadline();
        return;
    }
}

/* ---- sound library stand-ins: no sound in this experiment ---- */

static uint32_t audio_dummy[64];
uint32_t HostAudioNothing(const uint32_t *args) { (void)args; return 0; }
uint32_t HostAudioDriver(const uint32_t *args) { (void)args; return P32(audio_dummy); }
uint32_t HostAudioHandle(const uint32_t *args) { (void)args; return P32(audio_dummy + 32); }
uint32_t HostAudioDone(const uint32_t *args) { (void)args; return 2; }
uint32_t HostAudioOne(const uint32_t *args) { (void)args; return 1; }
uint32_t HostAudioMinusOne(const uint32_t *args) { (void)args; return (uint32_t)-1; }

/* ---- keyboard, mouse, probe events, frame capture ---- */

static uint16_t peek_key(void)
{
    if (!guest_key_count) return 0;
    const unsigned char *entry = guest_keys + (guest_key_read & 15) * 5;
    return (uint16_t)(entry[2] | (entry[3] << 8));
}

static uint16_t pop_key(void)
{
    uint16_t key = peek_key();
    if (guest_key_count) {
        guest_key_read = (guest_key_read + 1) & 15;
        --guest_key_count;
    }
    return key;
}

static void push_key(unsigned int scan, unsigned int translated, unsigned int modifiers)
{
    if (!scan || guest_key_count >= 16) return;
    unsigned char *entry = guest_keys + (guest_key_write & 15) * 5;
    entry[0] = (unsigned char)modifiers;
    entry[1] = 0;
    entry[2] = (unsigned char)translated;
    entry[3] = (unsigned char)scan;
    entry[4] = (unsigned char)scan;
    guest_key_write = (guest_key_write + 1) & 15;
    ++guest_key_count;
}

static void queue_mouse(unsigned int event)
{
    event &= mouse_callback_mask;
    if (!event || mouse_event_count == 32) return;
    uint32_t *item = mouse_events[(mouse_event_read + mouse_event_count) % 32];
    item[0] = event;
    item[1] = mouse_buttons;
    item[2] = mouse_x;
    item[3] = mouse_y;
    ++mouse_event_count;
}

static void capture_frame_to(const char *path)
{
    FILE *out = path ? fopen(path, "wb") : NULL;
    if (!out) return;
    BITMAPFILEHEADER file_header = { 0 };
    file_header.bfType = 0x4d42;
    file_header.bfOffBits = sizeof(file_header) + sizeof(vga_bitmap);
    file_header.bfSize = file_header.bfOffBits + 64000;
    fwrite(&file_header, sizeof(file_header), 1, out);
    fwrite(&vga_bitmap, sizeof(vga_bitmap), 1, out);
    fwrite(video, 64000, 1, out);
    fclose(out);
    fprintf(stderr, "Captured VGA framebuffer in %s\n", path);
}

static void read_probe_events(void)
{
    FILE *file = probe_event_path ? fopen(probe_event_path, "r") : NULL;
    if (!file) return;
    probe_count = 0;
    while (probe_count < 256) {
        struct ProbeEvent *event = &probe_events[probe_count];
        if (fscanf(file, "%u %7s %u %u", &event->elapsed, event->action, &event->first, &event->second) != 4)
            break;
        ++probe_count;
    }
    fclose(file);
}

static void finish(const char *why, unsigned int code)
{
    fprintf(stderr, "%s; %llu timer checks, %llu guest callbacks, last guest position %08X\n",
            why, (unsigned long long)tick_calls, (unsigned long long)guest_calls, last_guest_pc);
    ExitProcess(code);
}

static void post_probe_events(ULONGLONG elapsed)
{
    if (probe_event_path && elapsed - probe_last_read >= 250) {
        probe_last_read = elapsed;
        read_probe_events();
    }
    while (probe_next < probe_count && elapsed >= probe_events[probe_next].elapsed) {
        const struct ProbeEvent *event = &probe_events[probe_next++];
        fprintf(stderr, "Probe event %s %u %u at %llu ms\n", event->action, event->first, event->second, elapsed);
        if (strcmp(event->action, "key") == 0) {
            unsigned int scan = MapVirtualKeyA(event->first, MAPVK_VK_TO_VSC);
            unsigned int translated = event->first == VK_ESCAPE ? 27 : event->first == VK_RETURN ? 13 :
                (event->first >= 'A' && event->first <= 'Z') ? event->first + 32 :
                (event->first >= '0' && event->first <= '9') || event->first == ' ' ? event->first : 0;
            push_key(scan, event->second ? 0 : translated, event->second ? 8 : 0);
        } else if (strcmp(event->action, "close") == 0) {
            finish("Probe closed the game", 0);
        } else if (strcmp(event->action, "capture") == 0) {
            const char *prefix = getenv("JA_CAPTURE_PREFIX");
            char path[MAX_PATH];
            if (prefix && _snprintf_s(path, sizeof(path), _TRUNCATE, "%s-%u.bmp", prefix, event->first) >= 0)
                capture_frame_to(path);
        } else {
            unsigned int kind = strcmp(event->action, "move") == 0 ? 1 : strcmp(event->action, "down") == 0 ? 2 :
                                strcmp(event->action, "up") == 0 ? 4 : 0;
            mouse_x = max(mouse_min_x, min(event->first, mouse_max_x));       /* 640 x 400 probe space */
            mouse_y = max(mouse_min_y, min(event->second / 2, mouse_max_y));
            if (kind == 2) mouse_buttons |= 1;
            if (kind == 4) mouse_buttons &= ~1u;
            if (kind) queue_mouse(kind);
        }
    }
}

static void pump(void)
{
    uint64_t microseconds = elapsed_microseconds();
    if (microseconds < next_frame) return;
    next_frame += 16667;
    if (next_frame <= microseconds) next_frame = microseconds + 16667;
    post_probe_events(GetTickCount64() - (video_started ? video_started : started));
}

/* Called from SR_CheckTimer (startup64.asm) on every translated call and backward jump. */
void HostTick64(uint32_t guest_pc)
{
    ++tick_calls;
    last_guest_pc = guest_pc;
    timer_poll();
    if (X86_InterruptFlag) {
        uint32_t tick = dos_ticks();
        memcpy(low + 0x46c, &tick, sizeof(tick));
    }
    pump();
#ifdef _WIN64   /* the 32-bit twin dispatches the timer callback in startup32.asm and has no mouse */
    if (guest_timer_callback) {
        static const uint32_t no_regs[4];
        uint32_t callback = guest_timer_callback;
        guest_timer_callback = 0;
        guest_timer_active = 1;
        ++guest_calls;
        CallGuest(&guest_stack, callback, no_regs, 0);
        guest_timer_active = 0;
    }
    if (mouse_event_count) {
        uint32_t regs[4];   /* eax = event, ebx = buttons, ecx = x, edx = y */
        memcpy(regs, mouse_events[mouse_event_read], sizeof(regs));
        mouse_event_read = (mouse_event_read + 1) % 32;
        --mouse_event_count;
        ++guest_calls;
        CallGuest(&guest_stack, P32(&guest_mouse_handler), regs, 0);
    }
#else
    if (mouse_event_count && !mouse_delivery[0]) {   /* delivered by startup32.asm */
        memcpy(mouse_delivery, mouse_events[mouse_event_read], sizeof(mouse_delivery));
        mouse_event_read = (mouse_event_read + 1) % 32;
        --mouse_event_count;
    }
#endif
}

/* ---- DOS services ---- */

static void set_ax(Registers *r, uint32_t value)
{
    r->eax = (r->eax & 0xffff0000) | (value & 0xffff);
}

static void dos_error(Registers *r, unsigned int code)
{
    r->flags |= 1;
    set_ax(r, code);
}

static const char *map_guest_path(const char *path, char mapped[MAX_PATH])
{
    const char *sound_config = getenv("JA_SOUND_CFG");
    if (sound_config && _stricmp(path, "sound.cfg") == 0) return sound_config;
    if (path[0] && path[1] == ':') {
        const char *root = NULL;
        switch (path[0] | 0x20) {
        case 'c': root = "."; break;
        case 'd': root = getenv("JA_CD_ROOT"); break;
        }
        const char *relative = path + 2;
        while (*relative == '\\' || *relative == '/') ++relative;
        if (!root || _snprintf_s(mapped, MAX_PATH, _TRUNCATE, "%s\\%s", root, relative) < 0) {
            fprintf(stderr, "DOS drive path needs a drive mapping: %s\n", path);
            return NULL;
        }
        path = mapped;
    }
    return path;
}

static int user_file_path(const char *path, char mapped[MAX_PATH])
{
    const char *root = write_root;
    if (!root || !*path) return 0;
    const char *relative = path;
    if (path[1] == ':') {
        if ((path[0] | 0x20) != 'c') return 0;
        relative += 2;
    }
    while (*relative == '\\' || *relative == '/') ++relative;
    char scratch[MAX_PATH], parent[MAX_PATH];
    if (strchr(relative, ':') ||
        _snprintf_s(scratch, MAX_PATH, _TRUNCATE, "%s\\%s", root, relative) < 0) return 0;
    DWORD root_length = GetFullPathNameA(root, MAX_PATH, parent, NULL);
    DWORD path_length = GetFullPathNameA(scratch, MAX_PATH, mapped, NULL);
    if (!root_length || root_length >= MAX_PATH || !path_length || path_length >= MAX_PATH ||
        path_length <= root_length || mapped[root_length] != '\\' ||
        _strnicmp(parent, mapped, root_length) != 0) return 0;
    return 1;
}

static void create_user_parent(char path[MAX_PATH])
{
    char parent[MAX_PATH];
    DWORD length = GetFullPathNameA(write_root, MAX_PATH, parent, NULL);
    if (!length || length >= MAX_PATH) return;
    CreateDirectoryA(parent, NULL);
    for (char *p = path + length + 1; *p; ++p) {
        if (*p != '\\') continue;
        *p = '\0';
        CreateDirectoryA(path, NULL);
        *p = '\\';
    }
}

static int open_guest_file(const char *path, unsigned int mode, DWORD disposition)
{
    char overlay[MAX_PATH];
    char mapped[MAX_PATH];
    const char *base = map_guest_path(path, mapped);
    int has_overlay = user_file_path(path, overlay);
    int overlay_exists = has_overlay && GetFileAttributesA(overlay) != INVALID_FILE_ATTRIBUTES;
    DWORD access = mode == 0 ? GENERIC_READ : mode == 1 ? GENERIC_WRITE : GENERIC_READ | GENERIC_WRITE;
    if (mode) {
        if (!has_overlay) return -1;   /* never writes into the game folder */
        create_user_parent(overlay);
        if (disposition == OPEN_EXISTING && !overlay_exists && base) CopyFileA(base, overlay, TRUE);
        path = overlay;
    } else {
        path = overlay_exists ? overlay : base;
    }
    if (!path) return -1;
    HANDLE file = CreateFileA(path, access, FILE_SHARE_READ, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return -1;
    for (int i = 5; i < 32; ++i) {
        if (files[i] == NULL) {
            files[i] = file;
            fprintf(stderr, "Opened DOS file %s as %d\n", path, i);
            return i;
        }
    }
    CloseHandle(file);
    return -1;
}

static void dos_interrupt(Registers *r)
{
    SYSTEMTIME now;
    unsigned int ah = (r->eax >> 8) & 0xff;
    unsigned int handle = r->ebx & 0xffff;
    unsigned int count = r->ecx & 0xffff;
    DWORD result = 0;
    int opened;
    switch (ah) {
    case 0x09: {
        const char *message = G(r->edx);
        for (unsigned int i = 0; i < 4096 && message[i] != '$'; ++i) fputc(message[i], stderr);
        return;
    }
    case 0x19: set_ax(r, 2); return;
    case 0x25:
        fprintf(stderr, "Set DOS vector %02X to %08X\n", r->eax & 0xff, r->edx);
        vectors[r->eax & 0xff] = r->edx;
        return;
    case 0x2a:
        GetLocalTime(&now);
        r->ecx = now.wYear;
        r->edx = (now.wMonth << 8) | now.wDay;
        set_ax(r, now.wDayOfWeek);
        return;
    case 0x2c:
        GetLocalTime(&now);
        r->ecx = (now.wHour << 8) | now.wMinute;
        r->edx = (now.wSecond << 8) | (now.wMilliseconds / 10);
        return;
    case 0x30:
        r->eax = 0x42431607;
        r->edx = P32(startup);
        return;
    case 0x35:
        r->ebx = vectors[r->eax & 0xff];
        return;
    case 0x36: {
        DWORD sectors, bytes, available, total;
        unsigned int drive = r->edx & 0xff;
        if ((drive != 0 && drive != 3 && drive != 4) ||
            !GetDiskFreeSpaceA(NULL, &sectors, &bytes, &available, &total)) {
            set_ax(r, 0xffff);
        } else {
            set_ax(r, sectors);
            r->ebx = drive == 4 ? 0 : min(available, 0xffffu);
            r->ecx = bytes;
            r->edx = min(total, 0xffffu);
        }
        return;
    }
    case 0x3c:
        opened = open_guest_file(G(r->edx), 2, CREATE_ALWAYS);
        if (opened < 0) dos_error(r, 5);
        else set_ax(r, (uint32_t)opened);
        return;
    case 0x3d:
        opened = open_guest_file(G(r->edx), r->eax & 3, OPEN_EXISTING);
        if (opened < 0) dos_error(r, 2);
        else set_ax(r, (uint32_t)opened);
        return;
    case 0x3e:
        if (handle < 5 || handle >= 32 || !files[handle]) {
            dos_error(r, 6);
        } else {
            CloseHandle(files[handle]);
            files[handle] = NULL;
        }
        return;
    case 0x3f:
        if (handle >= 32 || !files[handle] || !ReadFile(files[handle], G(r->edx), count, &result, NULL))
            dos_error(r, 6);
        else
            set_ax(r, result);
        return;
    case 0x40:
        if (handle == 1 || handle == 2) {
            HANDLE output = GetStdHandle(handle == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
            if (WriteFile(output, G(r->edx), count, &result, NULL)) {
                set_ax(r, result);
                return;
            }
        }
        if (handle >= 5 && handle < 32 && files[handle] &&
            (count ? WriteFile(files[handle], G(r->edx), count, &result, NULL) : SetEndOfFile(files[handle]))) {
            set_ax(r, count ? result : 0);
            return;
        }
        dos_error(r, 5);
        return;
    case 0x41: {
        char path[MAX_PATH];
        if (!user_file_path(G(r->edx), path) || !DeleteFileA(path)) dos_error(r, 2);
        return;
    }
    case 0x42: {
        unsigned int origin = r->eax & 0xff;
        if (handle >= 32 || !files[handle] || origin > 2) {
            dos_error(r, 6);
            return;
        }
        LARGE_INTEGER distance, position;
        distance.QuadPart = (int32_t)((r->ecx << 16) | (r->edx & 0xffff));
        if (!SetFilePointerEx(files[handle], distance, &position, origin)) {
            dos_error(r, 25);
        } else {
            set_ax(r, position.LowPart);
            r->edx = position.LowPart >> 16;
        }
        return;
    }
    case 0x43: {
        char mapped[MAX_PATH];
        char overlay[MAX_PATH];
        const char *guest = G(r->edx);
        const char *path = map_guest_path(guest, mapped);
        if (user_file_path(guest, overlay) && GetFileAttributesA(overlay) != INVALID_FILE_ATTRIBUTES)
            path = overlay;
        DWORD attributes = path ? GetFileAttributesA(path) : INVALID_FILE_ATTRIBUTES;
        if ((r->eax & 0xff) != 0) dos_error(r, 1);
        else if (attributes == INVALID_FILE_ATTRIBUTES) dos_error(r, 2);
        else r->ecx = attributes & 0x37;
        return;
    }
    case 0x44:
        if ((r->eax & 0xff) != 0) dos_error(r, 1);
        else if (handle < 3) r->edx = 0x80 | (handle == 0 ? 1 : 2);
        else if (handle < 32 && files[handle]) r->edx = 2;
        else dos_error(r, 6);
        return;
    case 0x48: {
        size_t bytes = r->eax & 0x80000000u ? r->ebx : (size_t)(r->ebx & 0xffff) * 16;
        void *block = bytes ? guest_alloc(bytes) : NULL;   /* ptrofs: inside the guest window */
        if (block) r->eax = P32(block);
        else dos_error(r, 8);
        return;
    }
    case 0x4a:
        return;
    case 0x4c:
        fprintf(stderr, "DOS exit status %u\n", r->eax & 0xff);
        finish("Game ended", r->eax & 0xff);
    case 0x56: {
        char old_path[MAX_PATH], new_path[MAX_PATH];
        if (!user_file_path(G(r->edx), old_path) || !user_file_path(G(r->edi), new_path)) {
            dos_error(r, 5);
            return;
        }
        create_user_parent(new_path);
        if (!MoveFileA(old_path, new_path)) dos_error(r, 2);
        return;
    }
    default:
        fprintf(stderr, "Unsupported DOS AH=%02X\n", ah);
        dos_error(r, 1);
        return;
    }
}

void X86_InterruptProcedure(unsigned int number, Registers *r);

static void dpmi_interrupt(Registers *r)
{
    unsigned int selector = r->ebx & 0xffff;
    unsigned int index = selector >= 0x1007 ? (selector - 0x1007) / 8 : 32;
    unsigned int vector = r->ebx & 0xff;
    switch (r->eax & 0xffff) {
    case 0x0006: {
        if (index >= descriptor_count || selector != 0x1007 + index * 8) {
            dos_error(r, 0x8022);
            return;
        }
        uint32_t base = descriptor_base[index];
        r->ecx = (r->ecx & 0xffff0000) | (base >> 16);
        r->edx = (r->edx & 0xffff0000) | (base & 0xffff);
        return;
    }
    case 0x0100: {
        size_t bytes = (size_t)(r->ebx & 0xffff) * 16;
        if (!bytes || bytes > 0x10000 - conventional_used || descriptor_count >= 32) {
            r->ebx = (uint32_t)((0x10000 - conventional_used) / 16);
            dos_error(r, 8);
            return;
        }
        uint32_t base = P32(conventional + conventional_used);
        memset(G(base), 0, bytes);
        conventional_used += bytes;
        descriptor_base[descriptor_count] = base;
        set_ax(r, base >> 4);
        r->edx = (r->edx & 0xffff0000) | (0x1007 + descriptor_count++ * 8);
        return;
    }
    case 0x0200:
        r->ecx = (r->ecx & 0xffff0000) | (real_vectors[vector] >> 16);
        r->edx = (r->edx & 0xffff0000) | (real_vectors[vector] & 0xffff);
        return;
    case 0x0201:
        real_vectors[vector] = (r->ecx << 16) | (r->edx & 0xffff);
        return;
    case 0x0300: {
        RealRegisters *real = G(r->edi);
        Registers call = { real->edi, real->esi, real->ebp, real->sp, real->ebx,
                           real->edx, real->ecx, real->eax, real->flags, real->ip };
        fprintf(stderr, "Real-mode interrupt %02X AX=%04X\n", vector, real->eax & 0xffff);
        X86_InterruptProcedure(vector, &call);
        real->eax = call.eax;
        real->ebx = call.ebx;
        real->ecx = call.ecx;
        real->edx = call.edx;
        real->esi = call.esi;
        real->edi = call.edi;
        real->flags = (uint16_t)call.flags;
        return;
    }
    case 0x0600:
    case 0x0601:
        return;
    default:
        fprintf(stderr, "Unsupported DPMI AX=%04X\n", r->eax & 0xffff);
        dos_error(r, 0x8001);
        return;
    }
}

static int set_video_mode(unsigned int mode)
{
    if (mode == 3) { display_mode = 3; return 1; }
    if (mode != 0x13 || !video) return 0;
    if (!vga_bitmap.header.biSize) {
        vga_bitmap.header.biSize = sizeof(BITMAPINFOHEADER);
        vga_bitmap.header.biWidth = 320;
        vga_bitmap.header.biHeight = -200;
        vga_bitmap.header.biPlanes = 1;
        vga_bitmap.header.biBitCount = 8;
        vga_bitmap.header.biClrUsed = 256;
        for (unsigned int i = 0; i < 256; ++i)
            vga_bitmap.colors[i] = (RGBQUAD){ (BYTE)i, (BYTE)i, (BYTE)i, 0 };
    }
    memset(video, 0, 64000);
    display_mode = mode;
    video_started = GetTickCount64();
    fprintf(stderr, "VGA mode 13h ready at %p (no window in this experiment)\n", video);
    return 1;
}

/* Called by SR's x64-support/asm_int.asm; r points at the registers pushed on the guest stack. */
void X86_InterruptProcedure(unsigned int number, Registers *r)
{
    unsigned int function = r->eax & 0xff00;
    if ((number != 0x21 || (function != 0x2c00 && function != 0x4000 && function != 0x4300))
        && interrupt_log_count++ < 160)
        fprintf(stderr, "int %02X AX=%04X BX=%04X CX=%04X DX=%08X at %08X\n",
                number, r->eax & 0xffff, r->ebx & 0xffff, r->ecx & 0xffff, r->edx, r->eip);
    r->flags &= ~1u;
    switch (number & 0xff) {
    case 0x10:
        if ((r->eax & 0xff00) == 0 && set_video_mode(r->eax & 0x7f)) return;
        if ((r->eax & 0xff00) == 0x0f00) {
            set_ax(r, 0x2800 | display_mode);
            r->ebx &= ~0xff00u;
            return;
        }
        break;
    case 0x16:
        if (((r->eax >> 8) & 0xff) == 1 || ((r->eax >> 8) & 0xff) == 0x11) {
            pump();
            if (guest_key_count) { r->flags &= ~0x40u; set_ax(r, peek_key()); }
            else r->flags |= 0x40;
        } else {
            while (!guest_key_count) { pump(); Sleep(5); }
            set_ax(r, pop_key());
        }
        return;
    case 0x1a:
        if (((r->eax >> 8) & 0xff) == 0) {
            uint32_t ticks = dos_ticks();
            r->ecx = ticks >> 16;
            r->edx = ticks & 0xffff;
            set_ax(r, 0);
            return;
        }
        break;
    case 0x21:
        dos_interrupt(r);
        return;
    case 0x31:
        dpmi_interrupt(r);
        return;
    case 0x33:
        switch (r->eax & 0xffff) {
        case 0:
            set_ax(r, 0xffff);
            r->ebx = 3;
            return;
        case 1: case 2:
            return;
        case 3:
            r->ebx = mouse_buttons;
            r->ecx = mouse_x;
            r->edx = mouse_y;
            return;
        case 4:
            mouse_x = max(mouse_min_x, min(r->ecx & 0xffff, mouse_max_x));
            mouse_y = max(mouse_min_y, min(r->edx & 0xffff, mouse_max_y));
            return;
        case 7:
            mouse_min_x = r->ecx & 0xffff;
            mouse_max_x = r->edx & 0xffff;
            return;
        case 8:
            mouse_min_y = r->ecx & 0xffff;
            mouse_max_y = r->edx & 0xffff;
            return;
        case 0x0c:
            fprintf(stderr, "Guest requested DOS mouse callbacks mask=%04X address=%08X\n", r->ecx & 0xffff, r->edx);
            if (!r->ecx || r->edx == P32(&guest_mouse_handler)) {
                mouse_callback_mask = r->ecx & 0x7f;
                return;
            }
            dos_error(r, 1);
            return;
        }
        break;
    }
    fprintf(stderr, "Unsupported interrupt %02X AX=%04X\n", number, r->eax & 0xffff);
    dos_error(r, 1);
}

uint32_t X86_InPortProcedure(unsigned int number, unsigned int width)
{
    unsigned int port = number & 0xffff;
    if (!logged_port[port]) {
        fprintf(stderr, "Read port %04X width %u\n", port, width);
        logged_port[port] = 1;
    }
    if (port == 0x3da) {
        unsigned int phase = (unsigned int)(elapsed_microseconds() % 14268);
        return phase >= 12960 ? 9 : (phase % 35 >= 29);
    }
    return ports[port];
}

void X86_OutPortProcedure(unsigned int number, unsigned int width, uint32_t value)
{
    unsigned int port = number & 0xffff;
    if (!logged_port[port]) {
        fprintf(stderr, "Write port %04X width %u\n", port, width);
        logged_port[port] = 1;
    }
    ports[port] = (unsigned char)value;
    if (port == 0x3c8) {
        dac_component = (value & 0xff) * 3;
    } else if (port == 0x3c9) {
        RGBQUAD *color = &vga_bitmap.colors[dac_component / 3];
        BYTE level = (BYTE)((value & 0x3f) * 255 / 63);
        switch (dac_component % 3) {
        case 0: color->rgbRed = level; break;
        case 1: color->rgbGreen = level; break;
        case 2: color->rgbBlue = level; break;
        }
        dac_component = (dac_component + 1) % (256 * 3);
    }
}

uint32_t X86_ReadMemProcedure(unsigned int address, unsigned int width)
{
    uint32_t value = 0;
    if (width <= 4 && address <= sizeof(low) - width) memcpy(&value, low + address, width);
    return value;
}

void X86_WriteMemProcedure(unsigned int address, unsigned int width, uint32_t value)
{
    if (width <= 4 && address <= sizeof(low) - width) memcpy(low + address, &value, width);
}

static LONG CALLBACK report_fault(EXCEPTION_POINTERS *fault)
{
    EXCEPTION_RECORD *record = fault->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION &&
        record->ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION &&
        record->ExceptionCode != EXCEPTION_PRIV_INSTRUCTION &&
        record->ExceptionCode != EXCEPTION_INT_DIVIDE_BY_ZERO &&
        record->ExceptionCode != EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT *cpu = fault->ContextRecord;
    uintptr_t image_base = (uintptr_t)GetModuleHandleA(NULL);
    fprintf(stderr, "Guest fault %08lX at %p image-relative offset %08llX\n", record->ExceptionCode,
            record->ExceptionAddress, (unsigned long long)((uintptr_t)record->ExceptionAddress - image_base));
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        fprintf(stderr, "Guest memory operation %llu at %p\n",
                (unsigned long long)record->ExceptionInformation[0], (void *)record->ExceptionInformation[1]);
#ifdef _WIN64
    fprintf(stderr, "Guest registers EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESP(r11)=%08X ESI=%08X EDI=%08X EBP=%08X\n",
            (uint32_t)cpu->Rax, (uint32_t)cpu->Rbx, (uint32_t)cpu->Rcx, (uint32_t)cpu->Rdx, (uint32_t)cpu->R11,
            (uint32_t)cpu->Rsi, (uint32_t)cpu->Rdi, (uint32_t)cpu->Rbp);
    fprintf(stderr, "Host RSP=%p R8=%p R9=%p R10=%p, last timer check from %08X\n", (void *)cpu->Rsp,
            (void *)cpu->R8, (void *)cpu->R9, (void *)cpu->R10, last_guest_pc);
    {
        MEMORY_BASIC_INFORMATION info;
        const unsigned char *code = record->ExceptionAddress;
        if (VirtualQuery(code, &info, sizeof(info)) && info.State == MEM_COMMIT && !(info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
            fprintf(stderr, "Bytes at fault:");
            for (unsigned int i = 0; i < 24; ++i) fprintf(stderr, " %02X", code[i]);
            fputc('\n', stderr);
        }
    }
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)   /* ptrofs */
        fprintf(stderr, "Guest address of the fault: %08llX (window at %p)\n",
                (unsigned long long)(record->ExceptionInformation[1] - pointer_offset), (void *)(uintptr_t)pointer_offset);
    uint32_t guest_esp = (uint32_t)cpu->R11;
    if (guest_esp > P32(&stack_start) - 0x10000 && guest_esp < P32(&stack_start) - 32) {
        const uint32_t *stack = G(guest_esp);
        fprintf(stderr, "Guest stack:");
        for (unsigned int i = 0; i < 12; ++i) fprintf(stderr, " %08X", stack[i]);
        fputc('\n', stderr);
    }
#else
    (void)cpu;
#endif
    finish("Fault", 100);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* In a 64-bit process linked with /LARGEADDRESSAWARE:NO Windows places the first thread's stack
   at 0x60000-0x160000, on top of the VGA address 0xA0000. The game therefore runs on a second
   thread, started after the first one has ended and its stack has been released. */
static HANDLE first_thread;

/* ptrofs: the guest window. llasm -ptrofs keeps code and data in the exe image and stores their guest
   addresses as (host address - pointer_offset), so the window [pointer_offset, pointer_offset + 4 GB)
   must contain the image. The exe is linked with ASLR (high-entropy, above 4 GB); the window starts
   JA_PTROFS_GAP_MB (default 16) MB below the image, 64 KB aligned (moved in 1 MB steps if taken). Guest
   0-0x10FFFF is reserved there; 0x10000-0x10FFFF committed: PSP/environment, DOS conventional blocks, VGA
   at 0xA0000; guest 0-0xFFFF stays inaccessible like address 0 in a normal process. DOS blocks come from
   an arena reserved after the image. */
extern void glue_set_pointer_offset(uint64_t offset);   /* glue-ptrofs.c: cpu block + llasm pointer init */

static int setup_guest_window(void)
{
    uintptr_t image = (uintptr_t)GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(image + ((const IMAGE_DOS_HEADER *)image)->e_lfanew);
    uintptr_t image_end = image + nt->OptionalHeader.SizeOfImage;
    const char *gap_text = getenv("JA_PTROFS_GAP_MB");
    uint64_t gap = (uint64_t)(gap_text ? strtoul(gap_text, NULL, 0) : 16) << 20;
    uintptr_t base = (image - gap) & ~(uintptr_t)0xffff;
    if (image < UINT64_C(0x100000000)) {
        fprintf(stderr, "ptrofs: image at %p is below 4 GB; link with /dynamicbase /highentropyva\n", (void *)image);
        return 1;
    }
    if (gap < 0x200000 || image_end - base > UINT64_C(0xF0000000)) {
        fprintf(stderr, "ptrofs: bad window gap %llu MB\n", (unsigned long long)(gap >> 20));
        return 1;
    }
    /* Only guest 0-0x10FFFF must be free and reserved (as SR's initialize_pointer_offset does); the rest of the
       gap may hold other allocations of the process. If the wanted start is taken, try 1 MB steps down, then up. */
    const uintptr_t low_size = 0x110000;
    uintptr_t wanted = base;
    void *low_block = NULL;
    for (int step = 0; step < 4096 && !low_block; ++step) {
        int64_t delta = step < 2048 ? -(int64_t)step : (int64_t)(step - 2047);
        base = wanted + (uintptr_t)(delta * 0x100000);
        if (base + low_size > image || image_end - base > UINT64_C(0xE0000000)) continue;
        low_block = VirtualAlloc((void *)base, low_size, MEM_RESERVE, PAGE_NOACCESS);
        if (low_block && low_block != (void *)base) { VirtualFree(low_block, 0, MEM_RELEASE); low_block = NULL; }
    }
    if (!low_block) {
        fprintf(stderr, "ptrofs: no free 1 MB + 128 KB for guest low memory below the image %p\n", (void *)image);
        return 1;
    }
    if (base != wanted)
        fprintf(stderr, "ptrofs: %p was taken, window moved by %lld MB\n", (void *)wanted,
                (long long)((int64_t)(base - wanted) >> 20));
    if (!VirtualAlloc((void *)(base + 0x10000), 0x100000, MEM_COMMIT, PAGE_READWRITE)) {
        fprintf(stderr, "ptrofs: could not commit guest low memory: %lu\n", GetLastError());
        return 1;
    }
    pointer_offset = base;
    const char *arena_text = getenv("JA_PTROFS_ARENA_MB");
    size_t arena_size = (size_t)(arena_text ? strtoul(arena_text, NULL, 0) : 512) << 20;
    MEMORY_BASIC_INFORMATION info;
    for (uintptr_t at = (image_end + 0xffff) & ~(uintptr_t)0xffff;
         at + arena_size <= base + UINT64_C(0x100000000) && VirtualQuery((void *)at, &info, sizeof(info));
         at = ((uintptr_t)info.BaseAddress + info.RegionSize + 0xffff) & ~(uintptr_t)0xffff) {
        if (info.State != MEM_FREE || (uintptr_t)info.BaseAddress + info.RegionSize < at + arena_size) continue;
        arena_base = VirtualAlloc((void *)at, arena_size, MEM_RESERVE, PAGE_NOACCESS);
        if (arena_base) break;
    }
    if (!arena_base) {
        fprintf(stderr, "ptrofs: no room for the DOS memory arena in the guest window\n");
        return 1;
    }
    arena_next = arena_base;
    arena_end = arena_base + arena_size;
    glue_set_pointer_offset(pointer_offset);
    fprintf(stderr, "ptrofs: guest window %p-%p, image %p-%p = guest %08X-%08X, "
            "VGA %p = guest 000A0000, arena %p = guest %08X (%u MB)\n",
            (void *)base, (void *)(base + UINT64_C(0xFFFFFFFF)), (void *)image, (void *)image_end,
            P32((void *)image), (uint32_t)(image_end - base), G(0xa0000), (void *)arena_base, P32(arena_base),
            (unsigned)(arena_size >> 20));
    return 0;
}
static DWORD WINAPI game_thread(void *unused);

static void block_low_4g(void)   /* ptrofs */
{
    MEMORY_BASIC_INFORMATION info;
    uint64_t blocked = 0;
    unsigned int regions = 0;
    for (uintptr_t at = 0x10000; at < UINT64_C(0x100000000) && VirtualQuery((void *)at, &info, sizeof(info));
         at = (uintptr_t)info.BaseAddress + info.RegionSize) {
        if (info.State != MEM_FREE) continue;
        uintptr_t start = ((uintptr_t)info.BaseAddress + 0xffff) & ~(uintptr_t)0xffff;
        uintptr_t end = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (end > UINT64_C(0x100000000)) end = UINT64_C(0x100000000);
        if (end > start && VirtualAlloc((void *)start, end - start, MEM_RESERVE, PAGE_NOACCESS)) {
            blocked += end - start;
            ++regions;
        }
    }
    fprintf(stderr, "ptrofs: blocked %llu MB below 4 GB in %u ranges (JA_PTROFS_BLOCK_LOW4G)\n",
            (unsigned long long)(blocked >> 20), regions);
}

int main(void)
{
    if (getenv("JA_PTROFS_BLOCK_LOW4G")) block_low_4g();
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &first_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    if (!CreateThread(NULL, 0x100000, game_thread, NULL, 0, NULL)) return 105;
    ExitThread(0);
}

static DWORD WINAPI game_thread(void *unused)
{
    (void)unused;
    WaitForSingleObject(first_thread, INFINITE);
    CloseHandle(first_thread);
    fprintf(stderr, "64-bit experiment host, image base %p, pointer size %u\n", GetModuleHandleA(NULL), (unsigned)sizeof(void *));
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    clock_frequency = (uint64_t)frequency.QuadPart;
    clock_start = clock_ticks();
    probe_event_path = getenv("JA_PROBE_EVENTS");
    read_probe_events();
    if (setup_guest_window()) return 101;   /* ptrofs: window, low memory, arena, pointer initialization */
    video = G(0xa0000);                      /* ptrofs: VGA at guest 0xA0000 = pointer_offset + 0xA0000 */
    unsigned char *psp = G(0x20000);         /* ptrofs: the first block host64.c tries */
    /* ptrofs: no executable tile buffer; tile programs are interpreted (glue-ptrofs.c ja_tile_program) */
    conventional = psp;
    unsigned char *env = psp + 0x1000;
    uint16_t env_segment = (uint16_t)(P32(env) >> 4);   /* ptrofs: segment of the guest address */
    uint32_t psp_address = P32(psp);
    uint32_t stack_address = P32(&stack_start);
    const char environment[] = "PATH=C:\\\0\0\1\0C:\\JA.EXE";
    memcpy(env, environment, sizeof(environment));
    memcpy(psp + 0x2c, &env_segment, sizeof(env_segment));
    psp[0x81] = '\r';
    memcpy(low, psp, 256);
    memcpy(startup + 0x10, &psp_address, sizeof(psp_address));
    memcpy(startup + 0x1c, &stack_address, sizeof(stack_address));
    write_root = getenv("JA_WRITE_ROOT");
    started = GetTickCount64();
    AddVectoredExceptionHandler(1, report_fault);
    guest_stack.esp = &stack_start;
    if (getenv("JA_BENCH")) {
        run_benchmarks();
        finish("Benchmarks done", 0);
    }
    fprintf(stderr, "Calling guest entry %p with guest stack %p\n", &guest_entry, &stack_start);
    RunGuest(&guest_stack);
    finish("Guest entry returned", 0);
    return 0;
}

/* ---- patch hooks (see x64\patch-listing.sh) ---- */

extern unsigned char guest_current_sector, guest_sector_quest_items[];
static unsigned int title_ticks, drop_hooks;

/* Port of src\patches\patch-map-drops.ps1. The 32-bit patch computes the three arguments in
   assembly and calls HostMapEnemyDrops; here the hook line carries no logic and the arguments
   are read in C. The real HostMapEnemyDropsImpl (host-maps.c) is not part of this experiment. */
void HostHook_map_enemy_drops(Registers *r)
{
    unsigned int sector = guest_current_sector;
    unsigned char *soldier = G(r->esi);
    unsigned int quest_item = guest_sector_quest_items[sector * 0xb1];
    ++drop_hooks;
    fprintf(stderr, "Hook map_enemy_drops: sector %u soldier %p (actor %u) quest item %u\n",
            sector, (void *)soldier, soldier[0x17a], quest_item);
    /* HostMapEnemyDropsImpl(sector, soldier, quest_item); */
}

void HostHook_title_tick(Registers *r)
{
    (void)r;
    if (++title_ticks == 1 || title_ticks % 50 == 0)
        fprintf(stderr, "Hook title_tick: %u calls\n", title_ticks);
}

/* ---- micro-benchmarks of translated code (JA_BENCH=1): run before the game starts ---- */

extern void CallGuestPlain(_stack *stack, uint32_t address, const uint32_t regs[4]);
extern char guest_sprintf, guest_remap_rect;   /* loc_75668, loc_52481 */

static void call_guest_cdecl(const char *function, const uint32_t *args, unsigned int count)
{
    static const uint32_t no_regs[4];
    void *saved = guest_stack.esp;
    uint32_t *sp = (uint32_t *)saved - count;
    memcpy(sp, args, count * sizeof(uint32_t));
    guest_stack.esp = sp;
    CallGuestPlain(&guest_stack, P32(function), no_regs);
    guest_stack.esp = saved;
}

extern uint32_t ja_checks_off;   /* startup asm: SR_CheckTimer returns at once while this is set */

static void run_benchmark_set(const char *label, unsigned int sprintf_calls, unsigned int remap_passes)
{
    static char buffer[256];
    static const char format[] = "%d %s %x %5d|%c";
    static const char text[] = "hello";
    static unsigned char table[512], picture[64000];
    uint32_t args[7] = { P32(buffer), P32(format), 123456, P32(text), 0xBEEF, 42, 'z' };
    uint64_t start = clock_ticks(), checks = tick_calls;
    for (unsigned int i = 0; i < sprintf_calls; ++i) call_guest_cdecl(&guest_sprintf, args, 7);
    uint64_t middle = clock_ticks(), middle_checks = tick_calls;
    fprintf(stderr, "Benchmark %s sprintf: %u calls in %.1f ms = %.1f ns per call (%llu host ticks), result \"%s\"\n", label,
            sprintf_calls, (middle - start) * 1000.0 / clock_frequency, (middle - start) * 1e9 / clock_frequency / sprintf_calls,
            (unsigned long long)(middle_checks - checks), buffer);
    unsigned char *remap = (unsigned char *)(((uintptr_t)table + 255) & ~(uintptr_t)255);   /* table on a 256-byte boundary */
    for (unsigned int i = 0; i < 256; ++i) remap[i] = (unsigned char)(255 - i);
    for (unsigned int i = 0; i < 64000; ++i) picture[i] = (unsigned char)(i * 7);
    uint32_t rect[5] = { P32(picture), 320, 200, 320, P32(remap) };   /* dest, width, height, stride, table */
    for (unsigned int i = 0; i < remap_passes; ++i) call_guest_cdecl(&guest_remap_rect, rect, 5);
    uint64_t end = clock_ticks();
    unsigned int sum = 0;
    for (unsigned int i = 0; i < 64000; ++i) sum += picture[i];
    fprintf(stderr, "Benchmark %s remap_rect: %u x 64000 pixels in %.1f ms = %.2f ns per pixel (%llu host ticks), checksum %u\n", label,
            remap_passes, (end - middle) * 1000.0 / clock_frequency, (end - middle) * 1e9 / clock_frequency / remap_passes / 64000,
            (unsigned long long)(tick_calls - middle_checks), sum);
}

static void run_benchmarks(void)
{
    run_benchmark_set("with host ticks", 300000, 200);
    ja_checks_off = 1;
    run_benchmark_set("translated code only", 3000000, 4000);
    ja_checks_off = 0;
}
