#include "host-text.h"
/* The host core: what DOS, the BIOS and the VGA card did for the translated game (files, timer,
 * keyboard, mouse, video memory, interrupts), on top of the platform layer (host-platform.h).
 * Nothing in here calls the operating system or a window system directly. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-clock.h"
#include "host-hook.h"
#include "host-timer.h"
#include "host-menu.h"
#include "host-input-trace.h"
#include "host-maps.h"
#include "host-campaign-scripts.h"
#include "host-zoom.h"
#include "host-png.h"
#include "host-custom-merc.h"

#ifdef _WIN32
#define path_compare _strnicmp
#define name_prefix_compare _strnicmp
#define name_compare _stricmp
#else
#include <strings.h>
#define path_compare strncmp
#define name_prefix_compare strncasecmp
#define name_compare strcasecmp
#endif

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

/* Keep the build sequence across the Git history rewrite. Build 335 starts at commit count 8. */
#ifndef JA_BUILD_NUMBER
#define JA_BUILD_NUMBER 0
#endif
#define JA_RELEASE_VERSION "1.0"
enum { JA_COMMIT_BASELINE = 8, JA_BUILD_BASELINE = 335 };
static char window_title[64];

typedef struct Registers {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, flags, eip;
} Registers;

typedef struct RealRegisters {
    uint32_t edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    uint16_t flags, es, ds, fs, gs, ip, cs, sp, ss;
} RealRegisters;

extern void RunGuest(void);
extern void HostModsApply(void);
extern void HostStashLoad(void);
extern char guest_entry, stack_start;
#ifndef JA_LLASM
extern const unsigned char guest_interrupt_table[];
#endif
extern unsigned char guest_tile_code[];
extern unsigned char guest_keys[], guest_key_read, guest_key_write, guest_key_count;
extern void guest_mouse_handler(void);
extern unsigned char guest_intro_skip;
extern uint32_t guest_mouse_event, guest_mouse_left, guest_mouse_x, guest_mouse_y;
void HostGroupMouse(unsigned int event);
/* host-portrait-overlay.c: floating portraits (settings.json "portraitOverlay") */
const uint32_t *HostPortraitPaint(int width, int height, const unsigned char *frame, const uint32_t *palette,
                                  const uint32_t *under);
unsigned char *HostModsInstalledPixels(const char *name, int *width, int *height, unsigned char palette[768]);
const char *HostModsDataDir(void);
unsigned char HostModsNearestColour(const unsigned char *palette, const unsigned char *allowed, const unsigned char *rgb);
int HostPortraitWideBox(int y, int *left, int *right);
const unsigned char *HostPortraitPointerBackground(HostRect *bounds, int *stride);
/* host-detailed-portraits.c: faces from the big portraits (settings.json "detailedPortraits") */
const uint32_t *HostDetailedPortraitsPaint(int width, int height, const unsigned char *frame, const uint32_t *palette,
                                           const uint32_t *composed);
const uint32_t *HostDetailedPortraitsLayer(int width,int height,const unsigned char *frame,const uint32_t *palette,unsigned *revision);
int HostDetailedPortraitsOverMap(int left,int right);
const unsigned char *HostDetailedPortraitsRows(unsigned parent);
unsigned HostZoomPaintRevision(void);
const unsigned *HostZoomRowRevisions(unsigned parent);
void HostPortraitMouse(int x, int y, int width, int height, int allow_box,
                       unsigned int *mouse_x, unsigned int *mouse_y);
int HostPortraitDisplayPoint(unsigned int mouse_x, unsigned int mouse_y, int *x, int *y);
unsigned int HostPortraitMaxY(unsigned int max_y);
/* host-options-screen.c: the settings screen of the tactical map (modal like the A.I.M. form) */
int HostOptionsScreenVisible(void);
int HostSlotQuestionActive(void);
int HostOptionsQuestionVisible(void);
const uint32_t *HostOptionsScreenPicture(int width, int height, int native_x, int native_y);
void HostOptionsScreenMouse(unsigned event, int x, int y);
void HostOptionsScreenKey(unsigned scan, unsigned character, unsigned modifiers);
void HostOptionsScreenWheel(int notches);
/* a modal host screen has the input and the picture */
static int modal_screen(void) { return HostCustomMercVisible() || HostOptionsScreenVisible(); }

extern uint32_t X86_InPortProcedure(unsigned int number, unsigned int width);
extern void X86_OutPortProcedure(unsigned int number, unsigned int width, uint32_t value);
extern void HostAudioShutdown(void);
uint32_t X86_InterruptFlag = 1;

int HostQuickSelect(void);    /* host-mods-window.c: settings.json "quickSelect" */
int HostLaunchStart(void);     /* host-launch.c: game folder, disc, defaults, log; -1 = run the game here */
int HostLaunchVgaFailed(void); /* host-launch.c: runs a fresh copy of the exe, returns its exit status */
void HostWindowPicture(const HostRect *client, HostRect *picture); /* where the game picture sits inside the window (black bars around it) */
static int user_file_path(const char *path, char mapped[HOST_PATH]);
static void create_user_parent(char path[HOST_PATH]);

static void leave_display(void)
{
    if (!HostDisplayExists()) return;
    HostDisplayRelease();
    HostDisplaySavePlacement();
}

void HostGameExit(const char *message)
{
    leave_display();
    fprintf(stderr, "Closing Windows game: %.159s\n", message);
    HostAudioShutdown();
    HostHookReport();
    HostOsExit(0);
}

void HookEndingRating(HookRegs *r)
{
    fprintf(stderr, "%.159s\n", (const char *)guest_ptr(r->eax));
}

static unsigned char low[0x100000], ports[65536], logged_port[65536];
static unsigned char startup[32];
static uint32_t vectors[256];
static uint32_t real_vectors[256];
static unsigned char *conventional;
static size_t conventional_used = 0x2000;
static uintptr_t descriptor_base[32];
static unsigned int descriptor_count;
static HostFile files[32];
static unsigned dos_write_failures;
unsigned HostDosWriteFailures(void) { return dos_write_failures; }
#include "host-merc-packs.h"
static HostMapAsset map_assets[32];
static unsigned char campaign_script_assets[32];
static unsigned char merc_pack_assets[32];
static uint64_t started;
static uint32_t last_tick;
static unsigned int interrupt_log_count;
static unsigned int mouse_x = 320, mouse_y = 100;
static unsigned int mouse_min_x, mouse_max_x = 639, mouse_min_y, mouse_max_y = 199;
static unsigned int mouse_buttons;
/* A tactical message owns a fresh click through release, even if a keyboard
 * dismissal or timeout brings the map back while the button is still down. */
GUEST_LABEL(loc_92DCC);
static unsigned notice_buttons;
static unsigned ignored_buttons;   /* pressed outside the picture: the release is dropped too */
static int notice_accepts_click, notice_clicked;

void HookNoticeInputOpen(HookRegs *r)
{
    (void)r;
    notice_accepts_click = G8(GL(loc_92DCC)) != 0;
    notice_clicked = 0;
}

void HookNoticeInputPoll(HookRegs *r)
{
    if (notice_clicked) r->eax = 1;
}

void HookNoticeInputClose(HookRegs *r)
{
    (void)r;
    notice_accepts_click = notice_clicked = 0;
}

static unsigned int mouse_callback_mask;
static unsigned int mouse_event_read, mouse_event_count;
static uint32_t mouse_events[32][4];
uint32_t mouse_delivery[4];
static const char *write_root;
static int replay_session; /* remains set after the final recorded event */
static HostRect saved_window_rect;
static int saved_window_maximized;
static const char window_placement_file[] = "window-placement.txt";
static unsigned char *video;
static unsigned int display_mode = 3;
static unsigned int dac_component;
static uint64_t clock_start, clock_frequency, next_frame;
static uint64_t video_started, input_started;
static int observed_pixels;
static int observed_palette;
static int captured_frame;
static int input_probe;
static unsigned int input_probe_mouse_seen;
static uint64_t input_probe_mouse_release;
static unsigned int capture_delay = 3000;
static unsigned int frame_count;
static unsigned int frame_paints;
static uint64_t last_presentation, longest_frame_gap;
static uint64_t frames_started;
static struct ProbeEvent {
    unsigned int elapsed, first, second;
    char action[8];
} probe_events[4096];
static unsigned int probe_count, probe_next;
static const char *probe_event_path;
static uint64_t probe_last_read;
static void capture_frame_to(const char *path);
static void capture_window_to(const char *path, int presented);
static uint32_t palette[256];   /* 0x00RRGGBB, the layout of the RGBQUAD entries of a DIB */
static int palette_ready;
static uint32_t trace_pc[24];
static unsigned int trace_position;
static int trace_active;

/* Windows' MulDiv: a * b / c rounded to the nearest whole number. */
static int mul_div(int a, int b, int c)
{
    if (!c) return -1;
    int64_t product = (int64_t)a * b;
    int64_t half = (c < 0 ? -c : c) / 2;
    int negative = (product < 0) != (c < 0);
    return (int)((product + (negative ? -half : half) * (c < 0 ? -1 : 1)) / c);
}

static uint32_t dos_ticks(void)
{
    /* every checkpoint asks; the value only changes with the millisecond */
    static uint64_t last_ms = UINT64_MAX;
    static uint32_t last_value;
    uint64_t ms = HostOsTicks();
    if (ms != last_ms) { last_ms = ms; last_value = (uint32_t)((ms - started) * 1193182 / 65536000); }
    return last_value;
}

static uint64_t elapsed_microseconds(void)
{
    uint64_t ticks = HostOsCounter() - clock_start;
    return (ticks / clock_frequency) * 1000000 + (ticks % clock_frequency) * 1000000 / clock_frequency;
}

static unsigned int input_elapsed(void)
{
    uint64_t origin = input_started ? input_started : started;
    return (unsigned int)(HostOsTicks() - origin);
}

static void read_probe_events(void)
{
    if (!probe_event_path) return;
    FILE *file = fopen(probe_event_path, "r");
    if (!file) return;
    probe_count = 0;
    while (probe_count < COUNT(probe_events)) {
        struct ProbeEvent *event = &probe_events[probe_count];
        if (fscanf(file, "%u %7s %u %u", &event->elapsed, event->action, &event->first, &event->second) != 4)
            break;
        ++probe_count;
    }
    static int warned;
    unsigned int ignored_time; char ignored_action[8];
    if (probe_count == COUNT(probe_events) && !warned && fscanf(file, "%u %7s", &ignored_time, ignored_action) == 2) {
        warned = 1;
        fprintf(stderr, "Probe events: more than %u in %s, the rest is ignored\n", (unsigned int)COUNT(probe_events), probe_event_path);
    }
    fclose(file);
}

static void post_probe_events(uint64_t elapsed)
{
    if (probe_event_path && elapsed - probe_last_read >= 250) {
        probe_last_read = elapsed;
        read_probe_events();
    }
    while (probe_next < probe_count && elapsed >= probe_events[probe_next].elapsed) {
        const struct ProbeEvent *event = &probe_events[probe_next++];
        if (strcmp(event->action, "key") == 0) {
            HostDisplayPostKey(event->first, event->second != 0);
        } else if (strcmp(event->action, "chord") == 0) {
            /* Physical scan and held modifier bits, independent of desktop keyboard state. */
            HostOnKey(event->first, 0, event->second, 0, 0);
        } else if (strcmp(event->action, "blur") == 0) {
            HostOnFocusLost();   /* what losing the focus does to held buttons */
        } else if (strcmp(event->action, "close") == 0) {
            HostDisplayPostClose();
        } else if (strcmp(event->action, "wheel") == 0) {
            /* "wheel <notches up> <notches down>" */
            HostOnWheel(120 * (int)event->first - 120 * (int)event->second);
        } else if (strcmp(event->action, "capture") == 0) {
            const char *prefix = getenv("JA_CAPTURE_PREFIX");
            char path[HOST_PATH];
            if (prefix && snprintf(path, sizeof(path), "%s-%u.bmp", prefix, event->first) > 0 &&
                strlen(path) < sizeof(path) - 1) {
                if (event->second) capture_window_to(path, event->second == 2);
                else capture_frame_to(path);
            }
        } else {
            int width, height;
            HostDisplayClient(&width, &height);
            HostRect client = { 0, 0, width, height }, picture;
            HostWindowPicture(&client, &picture);
            int x = picture.left + mul_div((int)event->first, picture.right - picture.left, 640);
            int y = picture.top + mul_div((int)event->second, picture.bottom - picture.top, 400);
            if (strcmp(event->action, "move") == 0) HostDisplayPostMouse(1, x, y);
            if (strcmp(event->action, "down") == 0) HostDisplayPostMouse(2, x, y);
            if (strcmp(event->action, "sdown") == 0) HostDisplayPostMouse(2 | HostMouseShift, x, y);
            if (strcmp(event->action, "up") == 0) HostDisplayPostMouse(4, x, y);
            if (strcmp(event->action, "rdown") == 0) HostDisplayPostMouse(8, x, y);
            if (strcmp(event->action, "rup") == 0) HostDisplayPostMouse(16, x, y);
        }
        fprintf(stderr, "Probe event %s %u %u at %llu ms\n", event->action, event->first, event->second,
                (unsigned long long)elapsed);
    }
}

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

/* Per-entry bookkeeping outside the DOS event's five-byte layout. */
unsigned char host_key_repeat[16], host_key_resolved[16], host_key_left_ctrl[16];
static void push_key(unsigned int scan, unsigned int translated, unsigned int modifiers, int resolved)
{
    if (HostCustomMercVisible()) {
        HostCustomMercKey(scan, translated, modifiers);
        return;
    }
    if (HostOptionsScreenVisible()) {
        HostOptionsScreenKey(scan, translated, modifiers);
        return;
    }
    if (!scan || guest_key_count >= 16) return;
    host_key_left_ctrl[guest_key_write & 15] = (unsigned char)((modifiers & 4) && (HostInputTraceReplaying() || HostKeyLeftCtrl()));
    host_key_repeat[guest_key_write & 15] = 0;
    host_key_resolved[guest_key_write & 15] = (unsigned char)resolved;
    unsigned char *entry = guest_keys + (guest_key_write & 15) * 5;
    entry[0] = (unsigned char)modifiers;
    entry[1] = 0;
    entry[2] = (unsigned char)translated;
    entry[3] = (unsigned char)scan;
    entry[4] = (unsigned char)scan;
    guest_key_write = (guest_key_write + 1) & 15;
    ++guest_key_count;
}

/* One key for the DOS keyboard queue (what queue_key did with the Windows keyboard state). */
static void queue_key(unsigned int scan, unsigned int translated, unsigned int modifiers, int alt_x, int resolved)
{
    if (!scan || (guest_key_count >= 16 && !modal_screen())) return;
    if (alt_x) {
        modifiers |= 8;
        translated = 0;
    }
    push_key(scan, translated, modifiers, resolved);
    HostInputTraceRecord(input_elapsed(), InputTraceKey,
                         scan, (unsigned char)translated, modifiers, resolved);
    if (scan == 0x01) fprintf(stderr, "Delivered Escape to the DOS keyboard queue\n");
}

unsigned int host_move_click_shift;
enum { TurnOpeningPress = 256, TurnOpeningMs = 120 };
static uint64_t turn_press_deadline;
static unsigned delivered_turn_press;

void HookTurnOpening(HookRegs *r)
{
    (void)r;
    turn_press_deadline = HostOsTicks() + TurnOpeningMs;
    /* A press already delivered to DOS may still be waiting for its release.
       Also mark pending presses that DOS will receive after this handoff. */
    delivered_turn_press = TurnOpeningPress;
    for (unsigned i = 0; i < mouse_event_count; ++i) {
        uint32_t *queued = mouse_events[(mouse_event_read + i) % COUNT(mouse_events)];
        if (queued[0] & 2u) queued[0] |= TurnOpeningPress;
    }
}

void HookTurnMovePress(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, delivered_turn_press != 0);
}
void HostDoorVideoMouse(unsigned event); /* host-mods-options.c */

static void queue_mouse(unsigned int event)
{
    unsigned int shift = event & HostMouseShift;
    event &= ~HostMouseShift;
    unsigned down = event == 2 ? 1u : event == 8 ? 2u : 0u;
    unsigned turn_tag = 0;
    if (event == 2 && turn_press_deadline) {
        if (HostOsTicks() < turn_press_deadline) turn_tag = TurnOpeningPress;
        else turn_press_deadline = 0;
    }
    unsigned up = event == 4 ? 1u : event == 16 ? 2u : 0u;
    if (up & notice_buttons) {
        notice_buttons &= ~up;
        return;
    }
    HostDoorVideoMouse(event);
    if (HostCustomMercVisible()) {
        HostCustomMercMouse(event, (int)(mouse_x / 2), (int)mouse_y);
        return;
    }
    if (HostOptionsScreenVisible()) {
        HostOptionsScreenMouse(event, (int)(mouse_x / 2), (int)mouse_y);
        return;
    }
    if (notice_accepts_click && down) {
        notice_buttons |= down;
        notice_clicked = 1;
        return;
    }
    if (!HostOptionsQuestionVisible()) HostGroupMouse(event);
    event &= mouse_callback_mask;
    if (!event || mouse_event_count == COUNT(mouse_events)) return;
    uint32_t *item = mouse_events[(mouse_event_read + mouse_event_count) % COUNT(mouse_events)];
    item[0] = event | shift | turn_tag;
    item[1] = mouse_buttons & ~notice_buttons;
    item[2] = mouse_x;
    item[3] = mouse_y;
    ++mouse_event_count;
}

/* host-portrait-overlay.c: the pointer keeps its place in the window when the layout changes. */
void HostMouseSet(unsigned int x, unsigned int y)
{
    mouse_x = x;
    mouse_y = y;
}

static void replay_input(unsigned int elapsed)
{
    InputTraceEvent event;
    while (HostInputTraceReadDue(elapsed, &event)) {
        switch (event.type) {
        case InputTraceKey:
            if (event.a <= 255 && event.b <= 255 && event.c <= 127)
                push_key(event.a, event.b, event.c, event.d == 1);
            break;
        case InputTraceMouse:
            if ((event.a == (2 | HostMouseShift) || (event.a && event.a <= 64 && !(event.a & (event.a - 1)))) && event.b <= 7 &&
                event.c <= 65535 && event.d <= 65535) {
                mouse_buttons = event.b;
                mouse_x = event.c;
                mouse_y = event.d;
                queue_mouse(event.a);
            }
            break;
        case InputTraceFault:
            fprintf(stderr, "Input replay reached recorded fault %08X at image offset %08X\n",
                    event.a, event.b);
            break;
        }
    }
}

/* ---- what the window shows -------------------------------------------------------------------- */

int HostDisplayActive(void) { return display_mode == 0x13 && video != NULL; }
const unsigned char *HostFrame(void) { return video; }
const uint32_t *HostPalette(void) { return palette; }
void HostNotePaint(void) { ++frame_paints; }
const char *HostWindowTitle(void) { return window_title; }

void HookVersionNotice(HookRegs *r)
{
    r->eax = guest_addr(HostWindowTitle());
}

/* The first output pixel sampling this source coordinate under nearest-neighbour scaling. */
static int modal_boundary(int64_t coord, int source_size, int output_size)
{
    if (coord <= 0) return 0;
    if (coord >= source_size) return output_size;
    return (int)((coord * output_size + source_size - 1) / source_size);
}

/* The source column of each output column for a 320-wide picture, kept until the width changes: a
 * 64-bit division per pixel took most of the time of these pictures. NULL without memory. */
static const int *scale_columns(int width)
{
    static int *table, table_width;
    if (table && table_width == width) return table;
    int *next = realloc(table, (size_t)width * sizeof *table);
    if (!next) return NULL;
    table = next;
    table_width = width;
    for (int x = 0; x < width; ++x) table[x] = (int)((int64_t)x * 320 / width);
    return table;
}

void HostScaleFrame(uint32_t *out, int stride, int width, int height, const unsigned char *frame, const uint32_t *colours)
{
    if (width <= 0 || height <= 0) return;
    const int *columns = scale_columns(width);
    int last = -1;
    for (int y = 0; y < height; ++y, out += stride) {
        int row = (int)((int64_t)y * 200 / height);
        if (row == last) {   /* the same frame row again */
            memcpy(out, out - stride, (size_t)width * sizeof *out);
            continue;
        }
        last = row;
        const unsigned char *line = frame + row * 320;
        if (columns) for (int x = 0; x < width; ++x) out[x] = colours[line[columns[x]]];
        else for (int x = 0; x < width; ++x) out[x] = colours[line[(int64_t)x * 320 / width]];
    }
}

static void paint_modal_region(uint32_t *out, const uint32_t *source, int width, int height,
                               int left, int top, int right, int bottom, int mx, int my)
{
    const int *columns = scale_columns(width);
    int last = -1;
    for (int y = top; y < bottom; ++y) {
        int iy = (int)((int64_t)y * 200 / height);
        if (iy == last) {
            uint32_t *row = out + (size_t)y * width + left;
            memcpy(row, row - width, (size_t)MAX(0, right - left) * sizeof *row);
            continue;
        }
        last = iy;
        for (int x = left; x < right; ++x) {
            int ix = columns ? columns[x] : (int)((int64_t)x * 320 / width);
            uint32_t colour = source[iy * 320 + ix];
            int64_t dx = (int64_t)ix - mx, dy = (int64_t)iy - my;
            if (dx >= 0 && dx <= dy && dy <= 7)
                colour = dx == 0 || dx == dy || dy == 7 ? 0x150805 : 0xd82b16;
            out[(size_t)y * width + x] = colour;
        }
    }
}

const uint32_t *HostModalPicture(const uint32_t *source, unsigned revision, int mx, int my, int width, int height)
{
    static uint32_t *pixels;
    static size_t capacity;
    static const uint32_t *last_source;
    static unsigned last_revision;
    static int last_w, last_h, last_x, last_y;
    if (width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / sizeof *pixels / (size_t)height) return NULL;
    if (last_source != source || last_revision != revision || last_w != width || last_h != height) {
        size_t needed = (size_t)width * height;
        if (needed > capacity) {
            uint32_t *next = realloc(pixels, needed * sizeof *pixels);
            if (!next) return NULL;
            pixels = next;
            capacity = needed;
        }
        paint_modal_region(pixels, source, width, height, 0, 0, width, height, mx, my);
        last_source = source;
        last_revision = revision;
        last_w = width;
        last_h = height;
    } else if (mx != last_x || my != last_y) {
        /* Restore the old footprint and paint the new one. Using the current cursor for
         * both regions also covers overlapping footprints and partially clipped arrows. */
        for (int i = 0; i < 2; ++i) {
            int x = i ? mx : last_x, y = i ? my : last_y;
            paint_modal_region(pixels, source, width, height,
                               modal_boundary(x, 320, width), modal_boundary(y, 200, height),
                               modal_boundary((int64_t)x + 8, 320, width),
                               modal_boundary((int64_t)y + 8, 200, height), mx, my);
        }
    }
    last_x = mx;
    last_y = my;
    return pixels;
}

int HostWideTacticalActive(void)
{
    return HostDisplayActive() && !HostMenuVisible() && !modal_screen() && !HostOptionsQuestionVisible() &&
           HostZoomTacticalMode(video) > 0;
}

int HostTacticalOverviewActive(void)
{
    return HostDisplayActive() && !HostMenuVisible() && !modal_screen() && !HostOptionsQuestionVisible() &&
           HostZoomTacticalMode(video) == 0;
}

/* The guest still dispatches against a 320x200 frame. The map gains the entire
 * surplus between the two portrait columns; the command and item bars stay centered. */
typedef struct WideLayout {
    HostRect area;
    int width, core, offset, left, right, source_width;
} WideLayout;

static int wide_layout(WideLayout *l, int w, int h)
{
    if (!HostWindowWide() || w <= 0 || h <= 0 || !HostZoomWideMap(video, &l->area)) return 0;
    int core = (int)(((int64_t)h * 320 + 100) / 200);
    if (core <= 0 || core >= w || l->area.right <= l->area.left) return 0;
    l->width = w;
    l->core = core;
    l->offset = (w - core) / 2;
    l->left = (int)(((int64_t)l->area.left * core + 319) / 320);
    l->right = w - core + (int)(((int64_t)l->area.right * core + 319) / 320);
    int native_map = l->area.right - l->area.left;
    l->source_width = (int)(((int64_t)(l->right - l->left) * 320 + native_map - 1) / native_map);
    return l->source_width >= w;
}

/* Scaled x in the original guest frame. units is either the mouse range (640),
 * the guest resolution (320), or the intermediate compositor resolution. */
static int wide_field_x(const WideLayout *l, int x, int units)
{
    if (x < l->left) return (int)((int64_t)x * units / l->core);
    if (x >= l->right) return (int)((int64_t)(x - l->width + l->core) * units / l->core);
    int span = l->right - l->left;
    return (int)(((int64_t)l->area.left * span + (int64_t)(x-l->left) * (l->area.right-l->area.left))
                  * units / ((int64_t)span * 320));
}

/* Inverse of the field and toolbar mappings, in half-pixel DOS mouse units. */
static int wide_output_x(const WideLayout *l, int sx, int sy)
{
    if (sy < l->area.top || sy >= l->area.bottom)
        return l->offset + (int)((int64_t)sx * l->core / 640);
    if (sx < 2*l->area.left)
        return (int)((int64_t)sx * l->core / 640);
    if (sx >= 2*l->area.right)
        return l->width-l->core + (int)((int64_t)sx * l->core / 640);
    return l->left + (int)((int64_t)(sx-2*l->area.left) * (l->right-l->left) /
                          (2*(l->area.right-l->area.left)));
}

static int wide_box_x(const WideLayout *l, int x, int left)
{
    return left ? x - (l->width-l->core) : x;
}

static int wide_inventory_layout(WideLayout *l,int width,int height)
{
    if (!HostWindowWide() || !HostWideInventoryVisible() || height <= 0) return 0;
    l->width = width;
    l->core = (int)(((int64_t)height*320+100)/200);
    if (l->core <= 0 || l->core >= width) return 0;
    l->offset = (width-l->core)/2;
    l->left = (int)(((int64_t)48*l->core+319)/320);
    l->right = width-l->core+(int)(((int64_t)272*l->core+319)/320);
    return 1;
}

/* Physical x in the original centered 320-pixel frame, at final display scale.
 * The two extensions between panel and portrait rails have no inventory controls. */
static int wide_inventory_local_x(const WideLayout *l,int x,int fy)
{
    int pos=x-l->offset;
    if (fy >= 14 && fy < 182) {
        if (x < l->left) return x;
        if (x >= l->right) return x-l->width+l->core;
        if (pos < l->left || pos >= l->right-l->width+l->core) return -1;
    }
    return pos >= 0 && pos < l->core ? pos : -1;
}

typedef struct WideColumn { int field, hud_field, center, edge, center_vga, edge_vga, field_vga; } WideColumn;
static uint32_t *wide_picture;
static int field_picture_height, inventory_width, inventory_height, inventory_has_backdrop;
static uint32_t *inventory_picture;
static int *inventory_columns;
static int wide_pointer_decoration, wide_pointer_x, wide_pointer_y;
static int capturing_inventory_field;
static int last_client_x, last_client_y, have_client_pointer;

static void wide_inventory_pointer_context(int active)
{
    static int previous;
    if (previous == active) return;
    previous=active;
    wide_pointer_decoration=0;
    if (have_client_pointer) HostOnMouse(1,last_client_x,last_client_y);
}

static void wide_draw_decoration(uint32_t *pixels,int width,int height)
{
    if (!wide_pointer_decoration) return;
    int cursor=MAX(1,(height+100)/200);
    for (int j=0; j<8*cursor && wide_pointer_y+j<height; ++j) {
        for (int i=0; i/cursor<=j/cursor && wide_pointer_x+i<width; ++i) {
            if (wide_pointer_y+j<0 || wide_pointer_x+i<0) continue;
            pixels[(size_t)(wide_pointer_y+j)*width+wide_pointer_x+i] =
                i/cursor == 0 || i/cursor == j/cursor || j/cursor == 7 ? 0x150805 : 0xd82b16;
        }
    }
}
static size_t wide_capacity;
static WideColumn *wide_columns;
static WideLayout previous_layout;
static unsigned char *wide_top_strip, *wide_bottom_strip;
enum { WingWidth = 512, ToolbarHeight = 14 };
static unsigned char toolbar_wings[2*WingWidth*ToolbarHeight];
static int have_toolbar_wings;
static unsigned char wood_wings[320*200];
static int have_wood_wings;

/* Indexed menu art already carries VGA indices. Match RGB exports to the
 * original artwork palette so they also follow the live palette during fades. */
int HostLoadMenuTexture(const char *name, unsigned char *out, unsigned width, unsigned height,
                        int native_indices, const unsigned char palette[768])
{
    const char *data = HostModsDataDir();
    char folder[HOST_PATH], path[HOST_PATH];
    if (!data || !HostPathJoin(folder,sizeof folder,data,"menu") ||
        !HostPathJoin(path,sizeof path,folder,name)) return 0;
    size_t count = (size_t)width * height;
    HostPngInfo info;
    if (native_indices && HostInterfacePngDecode(path,HOST_PNG_INDEX8,out,count,&info))
        return info.width == width && info.height == height;
    unsigned char *rgba = malloc(count*4);
    int ok = rgba && HostInterfacePngDecode(path,HOST_PNG_RGBA,rgba,count*4,&info) &&
             info.width == width && info.height == height;
    if (ok) {
        unsigned char allowed[256], indices[256];
        uint32_t keys[256] = {0};
        memset(allowed,1,sizeof allowed);
        for (size_t i = 0; i < count; ++i) {
            const unsigned char *p = rgba + i*4;
            uint32_t key = 0x1000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
            unsigned slot = (p[0]*31u + p[1]*17u + p[2]) & 255u;
            if (keys[slot] != key) {
                keys[slot] = key;
                indices[slot] = HostModsNearestColour(palette,allowed,p);
            }
            out[i] = indices[slot];
        }
    }
    free(rgba);
    return ok;
}

/* Read the clean stock command and pocket strips, before JA adds items or buttons.
 * The tactical back buffer is reused by the island map and cannot supply these pixels. */
static unsigned char *wide_strip(const char *name, int expected_height, unsigned char palette[768])
{
    int width = 0, height = 0;
    unsigned char *pixels = HostModsInstalledPixels(name,&width,&height,palette);
    if (pixels && (width != 320 || height != expected_height)) { free(pixels); return NULL; }
    return pixels;
}

static int wide_buffers(const WideLayout *l, int h)
{
    if ((size_t)l->width > SIZE_MAX / sizeof *wide_picture / (size_t)h) return 0;
    size_t size = (size_t)l->width * h;
    if (size > wide_capacity) {
        uint32_t *p = realloc(wide_picture, size * sizeof *p);
        if (!p) return 0;
        wide_picture = p;
        wide_capacity = size;
    }
    if (!wide_columns || memcmp(&previous_layout, l, sizeof *l)) {
        WideColumn *p = realloc(wide_columns, (size_t)l->width * sizeof *p);
        if (!p) return 0;
        wide_columns = p;
        previous_layout = *l;
        for (int x = 0; x < l->width; ++x) {
            p[x].field = wide_field_x(l,x,l->source_width);
            p[x].hud_field = wide_field_x(l,x,l->core);
            p[x].center = x < l->offset || x >= l->offset+l->core ? -1 :
                          x-l->offset;
            p[x].edge = wide_box_x(l,x,x >= l->width/2);
            p[x].center_vga = (int)((int64_t)p[x].center*320/l->core);
            p[x].edge_vga = (int)((int64_t)p[x].edge*320/l->core);
            p[x].field_vga = (int)((int64_t)p[x].hud_field*320/l->core);
        }
    }
    return 1;
}

/* A cursor crossing a panel edge uses the transform at its tip for the whole sprite. */
static void wide_draw_cursor(const WideLayout *l, int height, const HostRect *pointer,
                             const unsigned char *under, int stride)
{
    int left = wide_output_x(l, 2 * pointer->left, pointer->top);
    int top = modal_boundary(pointer->top, 200, height);
    int bottom = modal_boundary(pointer->bottom, 200, height);
    int right = MIN(l->width, left + modal_boundary(pointer->right - pointer->left, 320, l->core));
    for (int y = top; y < bottom; ++y) {
        int fy = (int)((int64_t)y * 200 / height);
        const unsigned char *saved = under + (fy - pointer->top) * stride;
        const unsigned char *sprite = video + fy * 320 + pointer->left;
        uint32_t *out = wide_picture + (size_t)y * l->width;
        for (int x = left; x < right; ++x) {
            int fx = (int)((int64_t)(x - left) * 320 / l->core);
            if (sprite[fx] != saved[fx]) out[x] = palette[sprite[fx]];
        }
    }
}

static const uint32_t *wide_compose(const WideLayout *l, int height)
{
    if (!wide_buffers(l,height)) return NULL;
    field_picture_height = height;
    HostRect pointer = {0};
    int stride = 0;
    const unsigned char *under = HostPortraitPointerBackground(&pointer, &stride);
    int seam_cursor = under && !wide_pointer_decoration &&
        ((pointer.top < l->area.top && pointer.bottom > l->area.top) ||
         (pointer.top < l->area.bottom && pointer.bottom > l->area.bottom));
    const unsigned char *frame = video;
    if (seam_cursor) {
        /* Include the offscreen portrait page read by HostPortraitPaint. */
        static unsigned char clean[320 * 400];
        memcpy(clean, video, sizeof clean);
        for (int y = pointer.top; y < pointer.bottom; ++y)
            memcpy(clean + y * 320 + pointer.left, under + (y - pointer.top) * stride,
                   (size_t)(pointer.right - pointer.left));
        frame = clean;
    }
    const uint32_t *world = HostZoomPaint(l->source_width,height,frame,palette);
    /* Render the interface at its final physical scale. Only the map passes through the
     * wider intermediate; resampling the face renderer shifts its pixel boundaries. */
    const uint32_t *floating = HostPortraitPaint(l->core,height,frame,palette,NULL);
    unsigned hud_revision = 0, world_revision = HostZoomPaintRevision();
    const uint32_t *hud = floating ? floating : HostDetailedPortraitsLayer(l->core,height,frame,palette,&hud_revision);
    int map_faces = !floating && hud && HostDetailedPortraitsOverMap(l->area.left,l->area.right);
    static unsigned old_hud, old_world;
    static WideLayout old_layout;
    static int old_height, old_enabled, old_faces;
    static unsigned char old_frame[320*200];
    static uint32_t old_palette[256];
    int reuse = world_revision && !floating && !wide_pointer_decoration && !seam_cursor;
    int same_world = old_world == world_revision;
    const unsigned *row_revisions = HostZoomRowRevisions(old_world);
    /* a blinking or speaking face: only its rows */
    int same_hud = old_hud == hud_revision, shown_faces = hud ? 1 + map_faces : 0;
    const unsigned char *hud_rows = same_hud ? NULL : HostDetailedPortraitsRows(old_hud);
    int partial = reuse && old_enabled && (same_hud || (hud_rows && shown_faces == old_faces)) && height == old_height &&
                  !memcmp(l,&old_layout,sizeof *l) && !memcmp(old_palette,palette,sizeof old_palette) &&
                  (same_world || row_revisions);
    unsigned char frame_dirty[200];
    if (partial) {
        if (same_world && same_hud && !memcmp(old_frame,video,sizeof old_frame)) return wide_picture;
        for (int y=0; y<200; ++y)
            frame_dirty[y] = memcmp(old_frame+y*320,video+y*320,320) != 0 || (hud_rows && hud_rows[y]);
    }
    old_enabled = reuse;
    if (reuse) {
        old_faces=shown_faces;
        old_world=world_revision; old_hud=hud_revision; old_layout=*l; old_height=height;
        memcpy(old_frame,video,sizeof old_frame); memcpy(old_palette,palette,sizeof old_palette);
    }
    static int loaded_strips;
    if (!loaded_strips) {
        unsigned char stock_palette[768];
        wide_top_strip = wide_strip("TSTRIP.PCC",14,stock_palette);
        have_toolbar_wings = wide_top_strip && HostLoadMenuTexture("tactical-toolbar-wings.png",
            toolbar_wings,2*WingWidth,ToolbarHeight,1,stock_palette);
        wide_bottom_strip = wide_strip("BSTRIP.PCC",18,stock_palette);
        have_wood_wings = wide_bottom_strip && HostLoadMenuTexture("sector-stash-wood.png",
            wood_wings,320,200,0,stock_palette);
        loaded_strips = 1;
    }
    const unsigned char *decoration_under = wide_pointer_decoration ? under : NULL;
    for (int y=0; y<height; ++y) {
        int fy = (int)((int64_t)y*200/height);
        if (partial && !frame_dirty[fy] && (same_world || row_revisions[y] != world_revision)) continue;
        int map = fy >= l->area.top && fy < l->area.bottom;
        int top_bar = fy < l->area.top && fy < ToolbarHeight;
        int bx=0, end=0;
        int box = floating && HostPortraitWideBox(fy,&bx,&end);
        int offset = bx ? l->width-l->core : 0;
        int first = offset + (int)(((int64_t)bx*l->core+319)/320);
        int last = offset + (int)(((int64_t)end*l->core+319)/320);
        uint32_t *out = wide_picture + (size_t)y*l->width;
        const uint32_t *row = world ? world + (size_t)y*l->source_width : NULL;
        const uint32_t *hud_row = hud ? hud + (size_t)y*l->core : NULL;
        for (int x=0; x<l->width; ++x) {
            const WideColumn *col = &wide_columns[x];
            if (top_bar && col->center >= 0) {
                /* This live toolbar is already finished in VGA memory. Sample it at the
                 * classic scale directly; a second resize through the map distorts glyphs. */
                int fx = col->center_vga;
                unsigned char value = frame[fy*320+fx];
                if (decoration_under && fy >= pointer.top && fy < pointer.bottom &&
                    fx >= pointer.left && fx < pointer.right)
                    value = decoration_under[(fy-pointer.top)*stride+fx-pointer.left];
                if (wide_top_strip && (fx < 3 || fx >= 317)) {
                    const unsigned char *strip = wide_top_strip + fy*320;
                    if (value == strip[fx]) value = strip[fx < 3 ? 1 : fx-3];
                }
                out[x] = palette[value];
                continue;
            }
            if (box && x >= first && x < last) {
                out[x] = hud_row[col->edge];
                continue;
            }
            if (map && x >= l->left && x < l->right) {
                if (row && !map_faces) {
                    out[x] = row[col->field];
                } else {
                    int fx = col->field_vga;
                    uint32_t native = palette[frame[fy*320+fx]];
                    out[x] = row ? row[col->field] : native;
                    /* A speaking face may also cover the map. */
                    if (map_faces && hud_row[col->hud_field] != UINT32_MAX && hud_row[col->hud_field] != native)
                        out[x] = hud_row[col->hud_field];
                }
            } else if (map || col->center >= 0) {
                int sx = map ? col->edge : col->center;
                out[x] = hud_row && hud_row[sx] != UINT32_MAX ? hud_row[sx] :
                         palette[frame[fy*320 + (map ? col->edge_vga : col->center_vga)]];
            } else {
                int fx = (int)((int64_t)x*320/l->core);
                if (top_bar && wide_top_strip) {
                    const unsigned char *strip = wide_top_strip + fy*320;
                    int from_right = (int)((int64_t)(l->width-1-x)*320/l->core);
                    unsigned char value = strip[1];
                    if (fx < 3) value = strip[fx];
                    else if (from_right < 3) value = strip[319-from_right];
                    else if (have_toolbar_wings && fy > 0 && fy < ToolbarHeight-1) {
                        int left = x < l->offset;
                        int distance = left ? l->offset-1-x : x-l->offset-l->core;
                        int texel = MIN(WingWidth-1,(int)((int64_t)distance*320/l->core));
                        int sample = left ? WingWidth-1-texel : WingWidth+texel;
                        value = toolbar_wings[fy*2*WingWidth+sample];
                    }
                    out[x] = palette[value];
                } else if (fy >= l->area.bottom && fy >= 182 && wide_bottom_strip) {
                    unsigned char value = wide_bottom_strip[(fy-182)*320+52];
                    if (have_wood_wings && fy > 182 && fy < 199) {
                        int left = x < l->offset;
                        int distance = left ? l->offset-1-x : x-l->offset-l->core;
                        int texel = (int)((int64_t)distance*320/l->core);
                        /* Continue through broad bands on exceptionally wide screens. */
                        int band = ((texel/320)*17+(left ? 27 : 103))%181;
                        int sample = left ? 319-texel%320 : texel%320;
                        value = wood_wings[(band+fy-182)*320+sample];
                    }
                    out[x] = palette[value];
                } else out[x] = 0;
            }
        }
        /* The guest pointer is clamped to the toolbar edge in a decorative wing.
         * Restore its saved backing there before displaying the pointer in the wing. */
        if (decoration_under && !top_bar && fy >= pointer.top && fy < pointer.bottom) {
            int left = MAX(0, wide_output_x(l,2*pointer.left,fy)-1);
            int right = MIN(l->width, wide_output_x(l,2*pointer.right,fy)+2);
            for (int x=left; x<right; ++x) {
                int sx = map ? wide_columns[x].hud_field : wide_columns[x].center;
                if (sx < 0) continue;
                int fx = (int)((int64_t)sx*320/l->core);
                if (fx >= pointer.left && fx < pointer.right)
                    out[x] = palette[decoration_under[(fy-pointer.top)*stride+fx-pointer.left]];
            }
        }
    }
    if (seam_cursor) wide_draw_cursor(l, height, &pointer, under, stride);
    if (!capturing_inventory_field) wide_draw_decoration(wide_picture,l->width,height);
    return wide_picture;
}

GUEST_LABEL(loc_176C8);   /* redraw the current tactical view */
GUEST_LABEL(loc_284F13);  /* the map cursor and its action-point label are visible */
GUEST_LABEL(loc_92E4F);   /* caller has already given the inventory its pointer */

void HostCaptureInventoryField(const HookRegs *r)
{
    if (HostZoomInventoryActive()) return;
    inventory_has_backdrop=0;
    if (!field_picture_height || !HostWindowFullscreen()) return;
    /* Both the keyboard and the button set this flag before calling loc_54D50.
     * The saved field geometry is authoritative until inventory takes over. */
    unsigned char modal=G8(GL(loc_92E4F));
    G8(GL(loc_92E4F))=0;
    if (HostZoomTacticalMode(video) <= 0) { G8(GL(loc_92E4F))=modal; return; }
    WideLayout l=previous_layout;
    /* JA burns its tile cursor and action-point label into the terrain before the
     * frame copy (loc_16DD0 and loc_171E8). Take one normal field redraw without
     * them, only on entry; it supplies the same soldier and scenery layers. */
    HookRegs g=*r;
    unsigned char hovered=G8(GL(loc_284F13));
    int decoration=wide_pointer_decoration;
    capturing_inventory_field=1;
    G8(GL(loc_284F13))=0;
    g.eax=1;
    host_guest_call(&g,GL(loc_176C8),0,NULL);
    wide_pointer_decoration=1;  /* remove the separate native toolbar or pocket cursor */
    inventory_has_backdrop=wide_compose(&l,field_picture_height) != NULL;
    G8(GL(loc_284F13))=hovered;
    G8(GL(loc_92E4F))=modal;
    wide_pointer_decoration=decoration;
    capturing_inventory_field=0;
}

int HostWideInventoryVisible(void)
{
    return inventory_has_backdrop && HostZoomInventoryActive() &&
           !HostMenuVisible() && !modal_screen() && !HostOptionsQuestionVisible();
}

/* loc_54D50 replaces the native field with the inventory. Keep the last tactical
 * picture in the exposed gaps and draw the live inventory and portraits over it. */
static const uint32_t *wide_inventory(int w, int h)
{
    WideLayout layout = {0};
    if (!wide_inventory_layout(&layout,w,h) || (size_t)w > SIZE_MAX / sizeof *inventory_picture / (size_t)h) return NULL;
    int core = layout.core, offset = layout.offset;
    int init = inventory_width != w || inventory_height != h;
    if (init) {
        uint32_t *pixels = realloc(inventory_picture,(size_t)w*h*sizeof *pixels);
        if (!pixels) return NULL;
        inventory_picture = pixels;
        int *columns = realloc(inventory_columns,(size_t)w*2*sizeof *columns);
        if (!columns) return NULL;
        inventory_columns = columns;
        inventory_width = w;
        inventory_height = h;
        for (int x=0; x<w; ++x) {
            int panel = wide_inventory_local_x(&layout,x,0);
            int field = wide_inventory_local_x(&layout,x,14);
            columns[x] = panel < 0 ? -1 : (int)((int64_t)panel*320/core);
            columns[w+x] = field < 0 ? -1 : (int)((int64_t)field*320/core);
        }
    }
    static unsigned char last_frame[320*200];
    static uint32_t last_palette[256];
    static int last_decoration, last_cursor_y;
    static unsigned last_faces;
    unsigned faces_revision;
    const uint32_t *faces = HostDetailedPortraitsLayer(core,h,video,palette,&faces_revision);
    HostRect pointer = {0};
    int stride = 0;
    const unsigned char *under = wide_pointer_decoration ? HostPortraitPointerBackground(&pointer,&stride) : NULL;
    static int last_shown;
    const unsigned char *face_rows = last_faces == faces_revision ? NULL : HostDetailedPortraitsRows(last_faces);
    int redraw = init || wide_pointer_decoration != last_decoration || last_shown != (faces != NULL) ||
                 (last_faces != faces_revision && !face_rows) || memcmp(last_palette,palette,sizeof last_palette);
    last_faces = faces_revision;
    last_shown = faces != NULL;
    unsigned char dirty[200];
    for (int fy=0; fy<200; ++fy)
        dirty[fy] = redraw || (face_rows && face_rows[fy]) || memcmp(last_frame+fy*320,video+fy*320,320);
    memcpy(last_palette,palette,sizeof last_palette);
    memcpy(last_frame,video,sizeof last_frame);
    for (int y=0; y<h; ++y) {
        int fy = (int)((int64_t)y*200/h);
        if (!dirty[fy] && !(last_decoration && y >= last_cursor_y &&
            y < last_cursor_y+8*MAX(1,(h+100)/200))) continue;
        int field = fy >= 14 && fy < 182;
        const int *columns = inventory_columns + (field ? w : 0);
        const uint32_t *back = wide_picture + (size_t)((int64_t)y*field_picture_height/h)*previous_layout.width;
        uint32_t *out = inventory_picture + (size_t)y*w;
        for (int x=0; x<w; ++x) {
            int fx = columns[x];
            if (fx < 0) {
                uint32_t colour = back[w == previous_layout.width ? x : (int)((int64_t)x*previous_layout.width/w)];
                out[x] = field ? (colour >> 1) & 0x7f7f7f : colour;
            } else {
                unsigned char value = video[fy*320+fx];
                if (under && fy >= pointer.top && fy < pointer.bottom && fx >= pointer.left && fx < pointer.right)
                    value = under[(fy-pointer.top)*stride+fx-pointer.left];
                if (fy < ToolbarHeight && wide_top_strip && (fx < 3 || fx >= 317)) {
                    const unsigned char *strip = wide_top_strip + fy*320;
                    if (value == strip[fx]) value = strip[fx < 3 ? 1 : fx-3];
                }
                int sx = field && fx < 48 ? x : field && fx >= 272 ? x-(w-core) : x-offset;
                uint32_t face = faces ? faces[(size_t)y*core+sx] : UINT32_MAX;
                out[x] = face == UINT32_MAX ? palette[value] : face;
            }
        }
    }
    last_decoration = wide_pointer_decoration;
    last_cursor_y = wide_pointer_y;
    wide_draw_decoration(inventory_picture,w,h);
    return inventory_picture;
}

const uint32_t *HostComposePicture(int picture_w, int picture_h)
{
    int inventory = HostWindowWide() && HostWideInventoryVisible();
    wide_inventory_pointer_context(inventory);
    if (!HostDisplayActive() || HostMenuVisible()) return NULL;
    if (HostCustomMercVisible()) return HostCustomMercPicture(picture_w, picture_h);
    if (HostOptionsScreenVisible() || HostOptionsQuestionVisible())
        return HostOptionsScreenPicture(picture_w, picture_h, (int)mouse_x / 2, (int)mouse_y);
    if (inventory) return wide_inventory(picture_w,picture_h);
    inventory_width = 0;
    /* the floating portraits (which draw over the zoomed-out map themselves), else the zoom */
    WideLayout layout = {0};
    if (wide_layout(&layout, picture_w, picture_h)) return wide_compose(&layout, picture_h);
    if (!HostZoomInventoryActive() && !HostWindowFullscreen()) field_picture_height = 0;
    const uint32_t *world = HostZoomPaint(picture_w, picture_h, video, palette);
    const uint32_t *portraits = HostPortraitPaint(picture_w, picture_h, video, palette, world);
    if (portraits) return portraits;
    /* the faces beside the map from the big portraits (settings.json "detailedPortraits") */
    return HostDetailedPortraitsPaint(picture_w, picture_h, video, palette, world);
}

/* The client area as the window shows it: black bars, and the picture (the frame scaled to the
 * nearest pixel, or what the zoom composed). The same image the Windows build painted with GDI. */
void HostCompose(uint32_t *pixels, int width, int height, int stride)
{
    for (int y = 0; y < height; ++y) memset(pixels + (size_t)y * stride, 0, (size_t)width * 4);
    if (!HostDisplayActive() || width <= 0 || height <= 0) return;
    HostRect client = { 0, 0, width, height }, picture;
    HostWindowPicture(&client, &picture);
    int picture_w = picture.right - picture.left, picture_h = picture.bottom - picture.top;
    if (picture_w <= 0 || picture_h <= 0) return;
    const uint32_t *composed = HostComposePicture(picture_w, picture_h);
    uint32_t *out = pixels + (size_t)picture.top * stride + picture.left;
    if (!composed) HostScaleFrame(out, stride, picture_w, picture_h, video, palette);
    else for (int y = 0; y < picture_h; ++y)
        memcpy(out + (size_t)y * stride, composed + (size_t)y * picture_w, (size_t)picture_w * 4);
}

/* ---- input from the window ------------------------------------------------------------------- */

void HostOnMouse(unsigned int event, int client_x, int client_y)
{
    if (HostInputTraceReplaying()) return;
    last_client_x=client_x;
    last_client_y=client_y;
    have_client_pointer=1;
    unsigned shift = event & HostMouseShift;
    event &= ~HostMouseShift;
    unsigned int previous_buttons = mouse_buttons;
    unsigned int previous_x = mouse_x, previous_y = mouse_y;
    unsigned int down = event == 2 ? 1u : event == 8 ? 2u : event == 32 ? 4u : 0u;
    unsigned int up = event == 4 ? 1u : event == 16 ? 2u : event == 64 ? 4u : 0u;
    if (up & ignored_buttons) { ignored_buttons &= ~up; return; }
    switch (event) {
    case 1: break;
    case 2: mouse_buttons |= 1; break;
    case 4: mouse_buttons &= ~1u; break;
    case 8: mouse_buttons |= 2; break;
    case 16: mouse_buttons &= ~2u; break;
    case 32: mouse_buttons |= 4; break;
    case 64: mouse_buttons &= ~4u; break;
    default: return;
    }
    int width, height;
    HostDisplayClient(&width, &height);
    HostRect client = { 0, 0, width, height }, picture;
    HostWindowPicture(&client, &picture);
    int picture_w = picture.right - picture.left, picture_h = picture.bottom - picture.top;
    int x = MAX(0, MIN(client_x - (int)picture.left, picture_w - 1));
    int y = MAX(0, MIN(client_y - (int)picture.top, picture_h - 1));
    wide_pointer_decoration = 0;
    if (picture_w > 0 && picture_h > 0) {
        /* The window always covers the whole 640 x 200 mouse area. A range the game sets (menus
           limit the pointer to their box) clamps the pointer; it used to rescale the whole window
           onto the small range, which made the pointer crawl and sit away from the real one. */
        mouse_x = (unsigned int)mul_div(x, 639, MAX(1, picture_w - 1));
        mouse_y = (unsigned int)mul_div(y, 199, MAX(1, picture_h - 1));
        if (modal_screen() || HostOptionsQuestionVisible()) {
            mouse_x = (unsigned int)((int64_t)x * 320 / picture_w) * 2;
            mouse_y = (unsigned int)((int64_t)y * 200 / picture_h);
        } else {
            WideLayout l = {0};
            int inventory=wide_inventory_layout(&l,picture_w,picture_h);
            if (inventory || wide_layout(&l,picture_w,picture_h)) {
                int fy = (int)((int64_t)y*200/picture_h);
                int map = !inventory && fy >= l.area.top && fy < l.area.bottom;
                int bx, end, allow_box = 0;
                int native_x = map ? wide_field_x(&l,x,640) :
                               (int)((int64_t)(x-l.offset)*640/l.core);
                if (map && HostPortraitWideBox(fy,&bx,&end)) {
                    int pos = wide_box_x(&l,x,bx);
                    if (pos >= 0 && (int64_t)pos*320 >= (int64_t)bx*l.core &&
                        (int64_t)pos*320 < (int64_t)end*l.core) {
                        native_x = (int)((int64_t)pos*640/l.core);
                        allow_box = 1;
                    }
                }
                int outside = client_x < picture.left || client_x >= picture.right ||
                              client_y < picture.top || client_y >= picture.bottom;
                wide_pointer_decoration = !map && (x < l.offset || x >= l.offset+l.core);
                if (inventory) {
                    int pos=wide_inventory_local_x(&l,x,fy);
                    wide_pointer_decoration=pos < 0;
                    /* Park in the empty upper-left toolbar corner while the drawn
                     * pointer is over a gap; a released drag then hits no portrait or slot. */
                    native_x = pos < 0 ? 0 : (int)((int64_t)pos*640/l.core);
                    if (pos < 0) fy=0;
                }
                wide_pointer_x = x;
                wide_pointer_y = y;
                if ((outside || (wide_pointer_decoration && !notice_accepts_click)) && down) {
                    ignored_buttons |= down;
                    mouse_buttons = previous_buttons;
                    mouse_x = previous_x;
                    mouse_y = previous_y;
                    return;
                }
                mouse_x = (unsigned)MAX(0,MIN(native_x,639));
                mouse_y = (unsigned)fy;
                HostPortraitMouse((int)mouse_x, y, 640, picture_h, allow_box, &mouse_x, &mouse_y);
            } else {
                HostPortraitMouse(x, y, picture_w, picture_h, 1, &mouse_x, &mouse_y);
            }
            mouse_x = MAX(mouse_min_x, MIN(mouse_x, mouse_max_x));
            mouse_y = MAX(mouse_min_y, MIN(mouse_y, HostPortraitMaxY(mouse_max_y)));
        }
    }
    queue_mouse(event | shift);
    HostInputTraceRecord(input_elapsed(), InputTraceMouse,
                         event | shift, mouse_buttons, mouse_x, mouse_y);
}

/* Windows sends the release of a held button to the window that has the focus then, so the game
 * would go on seeing it held. Release it where the pointer is; on the host's own screens at the top
 * edge, where there is no button, so that nothing is pressed by it. */
void HostOnFocusLost(void)
{
    static const unsigned up[] = { 4, 16, 64 };
    if (HostInputTraceReplaying()) return;
    unsigned int y = mouse_y;
    if (modal_screen()) mouse_y = 0;
    for (unsigned i = 0; i < COUNT(up); ++i) {
        if (!(mouse_buttons & (1u << i))) continue;
        mouse_buttons &= ~(1u << i);
        queue_mouse(up[i]);
        HostInputTraceRecord(input_elapsed(), InputTraceMouse, up[i], mouse_buttons, mouse_x, mouse_y);
    }
    mouse_y = y;
    ignored_buttons = 0;
}

/* The item list of the preparation inventory screen and of the sector stash scrolls with the wheel
 * (host-mods-sector-stash.c). Their loops call HostListScreenSeen() on every pass; while that is
 * recent, a notch is kept for them (+1 up, -1 down) instead of zooming the map, and they take one
 * per pass with HostListWheelTake(). */
static uint64_t list_screen_seen;
static int list_screen_live, list_wheel, list_notches;

void HostListScreenSeen(void)
{
    list_screen_seen = HostOsTicks();
    list_screen_live = 1;
}

int HostListWheelTake(void)
{
    if (!list_wheel) return 0;
    int step = list_wheel > 0 ? 1 : -1;
    list_wheel -= step;
    return step;
}

/* The game moved the pointer (int 33h function 4; e.g. the tactical screen keeps it off the
   strip beside the map, loc_1432F / loc_143CA). Under DOS that stuck; here the next mouse event
   would bring back the real position and the two fight (the pointer flickers between the panel
   arrow and the map marker). So the real pointer goes there too: the inverse of HostOnMouse's
   mapping, rounded up so that mapping it back gives the same place or the next one. Not on the
   modal screens (their own mapping) and not while input is replayed. */
static void warp_pointer(void)
{
    if (HostInputTraceReplaying() || modal_screen()) return;
    int width, height;
    HostDisplayClient(&width, &height);
    HostRect client = { 0, 0, width, height }, picture;
    HostWindowPicture(&client, &picture);
    int picture_w = picture.right - picture.left, picture_h = picture.bottom - picture.top;
    if (picture_w <= 1 || picture_h <= 1) return;
    int x = (int)(((int64_t)mouse_x * (picture_w - 1) + 638) / 639);
    int y = (int)(((int64_t)mouse_y * (picture_h - 1) + 198) / 199);
    WideLayout l = {0};
    if (wide_inventory_layout(&l,picture_w,picture_h)) {
        int offset=l.offset;
        if (mouse_y >= 14 && mouse_y < 182) {
            if (mouse_x < 96) offset=0;
            else if (mouse_x >= 544) offset=l.width-l.core;
        }
        x=offset+(int)(((int64_t)mouse_x*l.core+639)/640);
        y=(int)((int64_t)(2*mouse_y+1)*picture_h/400);
        wide_pointer_decoration=0;
    } else if (wide_layout(&l,picture_w,picture_h)) {
        int fx, fy;
        if (HostPortraitDisplayPoint(mouse_x,mouse_y,&fx,&fy)) {
            x = (fx >= 160 ? l.width-l.core : 0) + (int)((int64_t)(2*fx+1)*l.core/640);
            y = (int)((int64_t)(2*fy+1)*picture_h/400);
        } else {
            int sx = (int)mouse_x, sy = (int)mouse_y;
            x = wide_output_x(&l,sx,sy);
            y = (int)((int64_t)(2*sy+1)*picture_h/400);
        }
        wide_pointer_decoration = 0;
    }
    HostDisplayWarpPointer((int)picture.left + x, (int)picture.top + y);
}

void HostOnWheel(int delta)
{
    if (HostCustomMercVisible() || HostOptionsQuestionVisible()) return;
    if (HostOptionsScreenVisible()) {
        static int notches;
        notches += delta;
        while (notches >= 120) { notches -= 120; HostOptionsScreenWheel(1); }
        while (notches <= -120) { notches += 120; HostOptionsScreenWheel(-1); }
        return;
    }
    if (list_screen_live && HostOsTicks() - list_screen_seen < 300) {
        list_notches += delta;
        while (list_notches >= 120) { list_notches -= 120; if (list_wheel < 8) ++list_wheel; }
        while (list_notches <= -120) { list_notches += 120; if (list_wheel > -8) --list_wheel; }
        return;
    }
    list_screen_live = 0;
    list_wheel = list_notches = 0;
    /* The wheel zooms the map: one notch is one press of the numpad + (towards the player) or
       - key, which the game handles on the tactical screen (patch-zoom). */
    static int wheel;
    wheel += delta;
    while (wheel >= 120 || wheel <= -120) {
        int zoom_in = wheel > 0;
        wheel += zoom_in ? -120 : 120;
        if (!HostInputTraceReplaying()) {
            queue_key(zoom_in ? 0x4e : 0x4a,zoom_in ? '+' : '-',HostKeyModifiers(),0,1);
        }
    }
}

#include "host-keybindings.h"
void HostOnKey(unsigned int scan, unsigned int character, unsigned int modifiers, int kind, int repeat)
{
    /* Alt + letter (Alt-X exit, Alt-S save, Alt-R restore) and F10 arrive as system keys. */
    if (HostInputTraceReplaying()) return;
    if (!HostControlsCapturing() && KeyScreenshot(scan,modifiers)) {
        if (!repeat) HostOnScreenshot();
        return;
    }
    if (HostControlsCapturing() && repeat) return;
    if (modal_screen() || HostOptionsQuestionVisible()) {
        queue_key(scan, character, modifiers, kind == 1, 0);
        return;
    }
    unsigned write = guest_key_write;
    queue_key(scan, character, modifiers, kind == 1, 0);
    if (write != guest_key_write) host_key_repeat[write & 15] = (unsigned char)repeat;
}

void HostOnClose(void)
{
    leave_display();
    HostAudioShutdown();
    fprintf(stderr, "Game window closed\n");
    HostHookReport();
    HostOsExit(0);
}

/* ---- window placement: [left, top, right, bottom, maximized] in settings.json ---- */
const char *HostSettingText(const char *key);
int HostSettingWrite(const char *key, const char *text);

int HostOnRestorePlacement(HostRect *normal, int *maximized)
{
    HostRect rect;
    int flag, end = 0;
    const char *value = HostSettingText("windowPlacement");
    if (value) {
        if (sscanf(value, " [ %8ld , %8ld , %8ld , %8ld , %1d ] %n",
                   &rect.left, &rect.top, &rect.right, &rect.bottom, &flag, &end) != 5 ||
            !end || value[end]) return 0;
    } else {
        char path[HOST_PATH], line[128], extra;
        if (!user_file_path(window_placement_file, path)) return 0;
        FILE *file = fopen(path, "r");
        if (!file) return 0;
        int valid = fgets(line, sizeof line, file) &&
            sscanf(line, "JA_WINDOW_1 %8ld %8ld %8ld %8ld %1d %c",
                   &rect.left, &rect.top, &rect.right, &rect.bottom, &flag, &extra) == 5;
        fclose(file);
        if (!valid) return 0;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top || (flag != 0 && flag != 1)) return 0;
    *normal = rect;
    *maximized = flag;
    if (!value) HostOnSavePlacement(&rect, flag);
    else {
        saved_window_rect = rect;
        saved_window_maximized = flag;
    }
    return 1;
}

void HostOnSavePlacement(const HostRect *normal, int maximized)
{
    if (replay_session || normal->right <= normal->left || normal->bottom <= normal->top ||
        (!memcmp(normal, &saved_window_rect, sizeof *normal) && (maximized != 0) == saved_window_maximized)) return;
    char value[96];
    snprintf(value, sizeof value, "[%ld, %ld, %ld, %ld, %d]",
             normal->left, normal->top, normal->right, normal->bottom, maximized != 0);
    if (!HostSettingWrite("windowPlacement", value)) return;
    saved_window_rect = *normal;
    saved_window_maximized = maximized != 0;
}
void HostOnPlacementChanged(void)
{
    HostDisplaySavePlacement();
}

static int set_video_mode(unsigned int mode)
{
    if (mode == 3) {
        leave_display();
        display_mode = 3;
        if (HostDisplayExists()) HostDisplayHide();
        return 1;
    }
    if (mode != 0x13) return 0;
    if (!video) return 0;
    if (!palette_ready) {
        palette_ready = 1;
        for (unsigned int i = 0; i < 256; ++i) palette[i] = i << 16 | i << 8 | i;
    }
    if (!HostDisplayExists() && !HostDisplayCreate()) return 0;
    memset(video, 0, 64000);
    display_mode = mode;
    video_started = HostOsTicks();
    if (!input_started) input_started = video_started;
    frames_started = video_started;
    frame_count = frame_paints = 0;
    last_presentation = longest_frame_gap = 0;
    if (!getenv("JA_HIDE_DISPLAY")) HostDisplayShow();
    fprintf(stderr, "Windows VGA mode 13h ready at %p, visible window=%d\n", (void *)video, HostDisplayVisible());
    return 1;
}

/* ---- captures ----------------------------------------------------------------------------------- */

static void put16(unsigned char *p, unsigned int v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, uint32_t v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }

/* BITMAPFILEHEADER and BITMAPINFOHEADER, top-down */
static void bitmap_headers(unsigned char header[54], int width, int height, unsigned int bits,
                           uint32_t colours, uint32_t image_size)
{
    memset(header, 0, 54);
    uint32_t offset = 54 + colours * 4;
    put16(header, 0x4d42);
    put32(header + 2, offset + (bits == 8 ? 64000 : image_size));
    put32(header + 10, offset);
    put32(header + 14, 40);
    put32(header + 18, (uint32_t)width);
    put32(header + 22, (uint32_t)-height);
    put16(header + 26, 1);
    put16(header + 28, bits);
    put32(header + 34, image_size);
    put32(header + 46, colours);
}

static void capture_frame_to(const char *path)
{
    if (!path) return;
    FILE *out = fopen(path, "wb");
    if (!out) return;
    unsigned char header[54];
    bitmap_headers(header, 320, 200, 8, 256, 0);
    fwrite(header, sizeof header, 1, out);
    fwrite(palette, sizeof palette, 1, out);
    fwrite(video, 64000, 1, out);
    fclose(out);
    fprintf(stderr, "Captured VGA framebuffer in %s\n", path);
}

static void capture_window_to(const char *path, int presented)
{
    int width, height;
    HostDisplayClient(&width, &height);
    if (width <= 0 || height <= 0) return;
    uint32_t size = (uint32_t)width * height * 4;
    uint32_t *pixels = malloc(size);
    if (!pixels) return;
    int captured = 1;
    if (presented) captured = HostDisplayReadBack(pixels, width, height);
    else HostCompose(pixels, width, height, width);
    FILE *out;
    if (captured && (out = fopen(path, "wb")) != NULL) {
        unsigned char header[54];
        bitmap_headers(header, width, height, 32, 0, size);
        fwrite(header, sizeof header, 1, out);
        fwrite(pixels, size, 1, out);
        fclose(out);
        fprintf(stderr, "Captured %s client (%d x %d) in %s\n", presented ? "presented" : "Windows", width, height, path);
    }
    free(pixels);
}

void HostOnScreenshot(void)
{
    static unsigned sequence;
    if (!HostDisplayActive() || HostInputTraceReplaying()) return;
    int width, height;
    HostDisplayClient(&width, &height);
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return;

    char exe[HOST_PATH], folder[HOST_PATH], path[HOST_PATH], name[96];
    if (snprintf(exe, sizeof exe, "%s", HostOsExePath()) >= (int)sizeof exe) return;
    char *slash = strrchr(exe, HOST_SLASH);
    if (!slash) return;
    *slash = 0;
    HostTime now;
    HostOsLocalTime(&now);
    snprintf(name, sizeof name, "japlus_%04u-%02u-%02u_%02u-%02u-%02u_%03u_%lu-%u.png",
             now.year, now.month, now.day, now.hour, now.minute, now.second, now.millisecond,
             HostOsProcessId(), ++sequence);
    if (!HostPathJoin(folder, sizeof folder, exe, "screenshots") ||
        !HostPathJoin(path, sizeof path, folder, name)) return;
    if (!HostPathIsDir(folder) && !HostPathMakeDir(folder) && !HostPathIsDir(folder)) {
        fprintf(stderr, "Could not create screenshot folder %s\n", folder);
        return;
    }

    uint32_t *pixels = malloc((size_t)width * height * sizeof *pixels);
    if (!pixels) return;
    HostCompose(pixels, width, height, width);
    FILE *out = fopen(path, "wbx");
    int saved = 0;
    if (out) {
        saved = host_png_write_rgb(out, pixels, (unsigned)width, (unsigned)height);
        if (fclose(out) != 0) saved = 0;
        if (!saved) HostPathDelete(path);
    }
    free(pixels);
    fprintf(stderr, "%s %s\n", saved ? "Saved screenshot" : "Could not save screenshot", path);
}

extern int host_bul_presents, host_bul_ticks, host_bul_dump; /* host-mods-ai.c: bullet log */
/* every picture given to the window (host-portrait-grow.c times its steps by them) */
uint32_t host_present_count;
const char *HostSettingsDir(void);
void HostAudioVirtualAdvance(void); /* host-audio.c */
void HostCustomMercPump(void)
{
    /* The modal creator suppresses guest timer checkpoints. Advance its 12 ms frame on
       the virtual clock too, so recorded input, blinking and preview audio stay in step. */
    if (host_virtual_step_ns) {
        host_virtual_ns += UINT64_C(12000000);
        HostAudioVirtualAdvance();
    }
    post_probe_events(HostOsTicks() - video_started);
    HostDisplayPump();
    replay_input(input_elapsed());
}

void HostTickImpl(uint32_t guest_pc)
{
    /* JA_CHECKPOINT_LOG=<from ns>,<to ns>: the checkpoints in that span of virtual time (diagnosis) */
    static int checkpoint_log; static unsigned long long log_from, log_to;
    if (!checkpoint_log) { const char *s = getenv("JA_CHECKPOINT_LOG"); checkpoint_log = s && sscanf(s, "%llu,%llu", &log_from, &log_to) == 2 ? 1 : 2; }
    if (checkpoint_log == 1 && host_virtual_ns >= log_from && host_virtual_ns <= log_to && guest_pc) fprintf(stderr, "Checkpoint pc %08X at %llu\n", guest_pc, (unsigned long long)host_virtual_ns);
    /* Form rendering can call the guest's font and sound routines. Do not pump
     * another window message from a checkpoint inside those calls. */
    if (modal_screen()) return;
    ++host_bul_ticks;
    if (host_virtual_step_ns) {
        host_virtual_ns += host_virtual_step_ns;
        HostAudioVirtualAdvance();
    }
    HostTimerPoll();
    if (X86_InterruptFlag) {
        last_tick = dos_ticks();
        memcpy(low + 0x46c, &last_tick, sizeof(last_tick));
    }
    if (!HostDisplayExists()) return;
    if (mouse_event_count && !mouse_delivery[0]) {
        memcpy(mouse_delivery, mouse_events[mouse_event_read], sizeof(mouse_delivery));
        /* Associate Shift with the press the guest is receiving, even when
           Windows or replay input queued several clicks in the same frame. */
        unsigned int event = mouse_delivery[0];
        mouse_delivery[0] = event & ~(HostMouseShift | TurnOpeningPress);
        if (mouse_delivery[0] == 2) {
            host_move_click_shift = !!(event & HostMouseShift);
            delivered_turn_press = event & TurnOpeningPress;
        }
        mouse_event_read = (mouse_event_read + 1) % COUNT(mouse_events);
        --mouse_event_count;
    }
    const uint64_t frame_interval = 16667;
    uint64_t microseconds = elapsed_microseconds();
    if (microseconds < next_frame) return;
    next_frame += frame_interval;
    if (next_frame <= microseconds) next_frame = microseconds + frame_interval;
    uint64_t now = HostOsTicks();
    post_probe_events(now - video_started);
    if (input_probe == 1 && now - video_started >= 2000) {
        HostDisplayPostKey(0x1b, 0);
        input_probe = 2;
    }
    HostDisplayPump();
    replay_input(input_elapsed());
    if (input_probe == 2 && guest_key_count) input_probe = 3;
    if (input_probe == 3 && !guest_key_count) {
        fprintf(stderr, "Input probe: translated game consumed Escape, intro skip flag=%u\n", guest_intro_skip);
        HostDisplayPostMouse(1, 240, 140);
        HostDisplayPostMouse(2, 240, 140);
        input_probe_mouse_release = now + 120;
        input_probe = 4;
    }
    if (input_probe == 4 && (guest_mouse_event == 2 || guest_mouse_event == 4) &&
        !(input_probe_mouse_seen & guest_mouse_event)) {
        input_probe_mouse_seen |= guest_mouse_event;
        fprintf(stderr, "Input probe: guest mouse event=%u left=%u x=%u y=%u\n",
                guest_mouse_event, guest_mouse_left, guest_mouse_x, guest_mouse_y);
    }
    if (input_probe_mouse_release && now >= input_probe_mouse_release) {
        HostDisplayPostMouse(4, 240, 140);
        input_probe_mouse_release = 0;
    }
    if (display_mode == 0x13) {
        ++frame_count;
        if (last_presentation && microseconds - last_presentation > longest_frame_gap)
            longest_frame_gap = microseconds - last_presentation;
        last_presentation = microseconds;
        if (now - frames_started >= 2000) {
            fprintf(stderr, "Host presents: %u frames in %llu ms, %u window paints, maximum gap %llu us\n",
                    frame_count, (unsigned long long)(now - frames_started), frame_paints,
                    (unsigned long long)longest_frame_gap);
            frame_count = frame_paints = 0;
            longest_frame_gap = 0;
            frames_started = now;
        }
        if (!observed_pixels) {
            unsigned int i = 1;
            while (i < 64000 && video[i] == video[0]) ++i;
            if (i < 64000) {
                observed_pixels = 1;
                fprintf(stderr, "Guest wrote non-uniform VGA pixels\n");
            }
        }
        if (observed_pixels && !captured_frame && now - video_started >= capture_delay) {
            captured_frame = 1;
            fprintf(stderr, "Guest timer checkpoint %p, callbacks %u, interrupt flag %u\n",
                    (void *)(uintptr_t)guest_pc, HostTimerDispatchCount(), X86_InterruptFlag);
            capture_frame_to(getenv("JA_VGA_CAPTURE"));
        }
        ++host_bul_presents;
        ++host_present_count;
        HostDisplayPresent();
        /* A synchronous paint can use the entire frame on a large display. Give
         * the game time to process the mouse and draw its next frame before
         * asking for another paint of the same pixels. */
        if (!host_virtual_step_ns) {
            uint64_t finished = elapsed_microseconds();
            if (finished >= next_frame) next_frame = finished + frame_interval;
        }
        /* Diagnosis aid ("bulletLog": 2): the window as shown is written to bullet-dump\paint-NNNN.bmp
           next to the exe for the first 40 presents after every shot (at most 120 files). */
        {
            static unsigned int dumped;
            if (host_bul_dump && host_bul_presents <= 40 && dumped < 120 && HostSettingsDir()) {
                char path[HOST_PATH];
                if (!dumped && HostPathJoin(path, sizeof path, HostSettingsDir(), "bullet-dump")) HostPathMakeDir(path);
                if (snprintf(path, sizeof path, "%s" HOST_SLASH_TEXT "bullet-dump" HOST_SLASH_TEXT "paint-%04u.bmp", HostSettingsDir(), dumped++) > 0)
                    capture_window_to(path, 1);
            }
        }
    }
}

/* ---- DOS ------------------------------------------------------------------------------------------ */

static void set_ax(Registers *r, uint32_t value)
{
    r->eax = (r->eax & 0xffff0000) | (value & 0xffff);
}

static void dos_error(Registers *r, unsigned int code)
{
    r->flags |= 1;
    set_ax(r, code);
}

static const char *map_guest_path(const char *path, char mapped[HOST_PATH])
{
    const char *sound_config = getenv("JA_SOUND_CFG");
    if (sound_config && name_compare(path, "sound.cfg") == 0) return sound_config;
    if (!name_compare(path, "JA_small.fnt") || !name_compare(path, "JA_m_ENG.fnt") ||
        !name_compare(path, "JA_big.fnt"))
        return HostLocalizedFontPath(path, mapped, HOST_PATH);
    if (path[0] && path[1] == ':') {
        const char *root = NULL;
        switch (path[0] | 0x20) {
        case 'c': root = "."; break;
        case 'd': root = getenv("JA_CD_ROOT"); break;
        }
        const char *relative = path + 2;
        while (*relative == '\\' || *relative == '/') ++relative;
        if (!root || snprintf(mapped, HOST_PATH, "%s" HOST_SLASH_TEXT "%s", root, relative) >= HOST_PATH) {
            fprintf(stderr, "DOS drive path needs a drive mapping: %s\n", path);
            return NULL;
        }
        path = mapped;
    }
    return path;
}

static int user_file_path(const char *path, char mapped[HOST_PATH])
{
    const char *root = write_root;
    if (!root || !*path) return 0;
    const char *relative = path;
    if (path[1] == ':') {
        if ((path[0] | 0x20) != 'c') return 0;
        relative += 2;
    }
    while (*relative == '\\' || *relative == '/') ++relative;
    static const char *const generated_dirs[] = {"AIM","DAT","DAY","EDT","INV","NAMES","PST","REL","SNDS"};
    size_t dir_len = strcspn(relative, "\\/");
    for (size_t i = 0; i < COUNT(generated_dirs); ++i) {
        if (dir_len == strlen(generated_dirs[i]) && !name_prefix_compare(relative, generated_dirs[i], dir_len)) {
            root = getenv("JA_ASSET_CACHE");
            if (!root) return 0;
            break;
        }
    }
    char scratch[HOST_PATH], parent[HOST_PATH];
    if (strchr(relative, ':') ||
        snprintf(scratch, HOST_PATH, "%s" HOST_SLASH_TEXT "%s", root, relative) >= HOST_PATH) return 0;
    if (!HostPathFull(root, parent, HOST_PATH) || !HostPathFull(scratch, mapped, HOST_PATH)) return 0;
    size_t root_length = strlen(parent), path_length = strlen(mapped);
    if (path_length <= root_length || mapped[root_length] != HOST_SLASH ||
        path_compare(parent, mapped, root_length) != 0) return 0;
    return 1;
}

static void create_user_parent(char path[HOST_PATH])
{
    char *slash = strrchr(path, HOST_SLASH);
    if (!slash) return;
    *slash = 0;
    HostPathMakeDirs(path);
    *slash = HOST_SLASH;
}

static int open_guest_file(const char *path, unsigned int mode, int create)
{
    char overlay[HOST_PATH];
    char mapped[HOST_PATH];
    char script_source[HOST_PATH] = {0};
    unsigned script_asset = mode == 0 ? HostCampaignScriptAsset(path, script_source, sizeof script_source) : 0;
    const char *source = *script_source ? script_source : path;
    HostMapAsset asset = mode == 0 ? HostMapsIdentify(source) : HostMapAssetNone;
    const char *base = map_guest_path(source, mapped);
    int has_overlay = user_file_path(source, overlay);
    int overlay_exists = has_overlay && HostPathAttributes(overlay) >= 0;
    if (replay_session && has_overlay && HostIsCampaignFile(path)) base = NULL;
    if (mode) {
        if (!has_overlay) return -1;
        create_user_parent(overlay);
        if (!create && !overlay_exists && base) HostPathCopy(base, overlay, 1);
        path = overlay;
    } else {
        path = overlay_exists ? overlay : base;
    }
    if (!path) return -1;
    HostFile file = HostFileOpen(path, mode, create);
    if (!file) return -1;
    for (int i = 5; i < (int)COUNT(files); ++i) {
        if (!files[i]) {
            files[i] = file;
            map_assets[i] = asset;
            campaign_script_assets[i] = (unsigned char)script_asset;
            merc_pack_assets[i] = (unsigned char)(mode == 0 && overlay_exists ? HostMercPackAsset(path) : 0);
            fprintf(stderr, "Opened DOS file %s as %d\n", path, i);
            return i;
        }
    }
    HostFileClose(file);
    return -1;
}

int HostReadSectorStash(int sector, unsigned char *data, unsigned int size)
{
    char name[16];
    static char overlay[HOST_PATH];
    snprintf(name, sizeof name, "sec%02d.tmp", sector);
    const char *path = name;
    if (write_root) {
        if (!HostPathJoin(overlay, sizeof overlay, write_root, name)) return 0;
        path = overlay;
    } else if (replay_session) return 0;
    HostFile file = HostFileOpen(path, 0, 0);
    if (!file) return 0;
    unsigned int count;
    int complete = HostFileRead(file, data, size, &count) && count == size;
    HostFileClose(file);
    return complete;
}

static void dos_interrupt(Registers *r)
{
    HostTime now;
    unsigned int ah = (r->eax >> 8) & 0xff;
    unsigned int handle = r->ebx & 0xffff;
    unsigned int count = r->ecx & 0xffff;
    unsigned int result = 0;
    int opened;
    switch (ah) {
    case 0x09: {
        const char *message = (const char *)(uintptr_t)r->edx;
        for (unsigned int i = 0; i < 4096 && message[i] != '$'; ++i)
            fputc(message[i], stderr);
        return;
    }
    case 0x19: set_ax(r, 2); return;
    case 0x25:
        fprintf(stderr, "Set DOS vector %02X to %08X\n", r->eax & 0xff, r->edx);
        vectors[r->eax & 0xff] = r->edx;
        return;
    case 0x2a:
        HostOsLocalTime(&now);
        r->ecx = now.year;
        r->edx = (now.month << 8) | now.day;
        set_ax(r, now.day_of_week);
        return;
    case 0x2c:
        HostOsLocalTime(&now);
        r->ecx = (now.hour << 8) | now.minute;
        r->edx = (now.second << 8) | (now.millisecond / 10);
        return;
    case 0x30:
        r->eax = 0x42431607;
        r->edx = (uint32_t)(uintptr_t)startup;
        return;
    case 0x35:
        r->ebx = vectors[r->eax & 0xff];
        return;
    case 0x36: {
        unsigned int sectors, bytes, available, total;
        unsigned int drive = r->edx & 0xff;
        if ((drive != 0 && drive != 3 && drive != 4) ||
            !HostDiskFree(NULL, NULL, &sectors, &bytes, &available, &total)) {
            set_ax(r, 0xffff);
        } else {
            set_ax(r, sectors);
            r->ebx = drive == 4 ? 0 : MIN(available, 0xffffu);
            r->ecx = bytes;
            r->edx = MIN(total, 0xffffu);
        }
        return;
    }
    case 0x3c:
        opened = open_guest_file((const char *)(uintptr_t)r->edx, 2, 1);
        if (opened < 0) dos_error(r, 5);
        else set_ax(r, (uint32_t)opened);
        return;
    case 0x3d:
        opened = open_guest_file((const char *)(uintptr_t)r->edx, r->eax & 3, 0);
        if (opened < 0) dos_error(r, 2);
        else set_ax(r, (uint32_t)opened);
        return;
    case 0x3e:
        if (handle < 5 || handle >= COUNT(files) || !files[handle]) {
            dos_error(r, 6);
        } else {
            HostFileClose(files[handle]);
            files[handle] = 0;
        }
        return;
    case 0x3f:
        /* The protected-mode Watcom reader uses the full ECX and EAX. */
        if (handle >= COUNT(files) || !files[handle] ||
            !HostFileRead(files[handle], (void *)(uintptr_t)r->edx, r->ecx, &result)) {
            dos_error(r, 6);
        } else {
            uint64_t end;
            if ((map_assets[handle] != HostMapAssetNone || merc_pack_assets[handle] || campaign_script_assets[handle]) && result &&
                HostFileSeek(files[handle], 0, 1, &end) &&
                end >= result && end <= 0xffffffffu) {
                if (map_assets[handle] != HostMapAssetNone)
                    HostMapsApplyRead(map_assets[handle], (unsigned long)(end - result),
                                      (unsigned char *)(uintptr_t)r->edx, result);
                if (campaign_script_assets[handle])
                    HostCampaignScriptRead(campaign_script_assets[handle], (unsigned long)(end - result),
                                           (unsigned char *)(uintptr_t)r->edx, result);
                if (merc_pack_assets[handle])
                    HostMercPackRead(merc_pack_assets[handle], (unsigned long)(end - result),
                                     (unsigned char *)(uintptr_t)r->edx, result);
            }
            r->eax = result;
        }
        return;
    case 0x40:
        if (handle == 1 || handle == 2) {
            if (HostStdWrite((int)handle, (void *)(uintptr_t)r->edx, count, &result)) {
                set_ax(r, result);
                return;
            }
        }
        if (handle >= 5 && handle < COUNT(files) && files[handle] &&
            (count ? HostFileWrite(files[handle], (void *)(uintptr_t)r->edx, count, &result)
                   : HostFileTruncate(files[handle]))) {
            if (count && result != count) ++dos_write_failures;
            set_ax(r, count ? result : 0);
            return;
        }
        ++dos_write_failures;
        dos_error(r, 5);
        return;
    case 0x41: {
        char path[HOST_PATH];
        if (!user_file_path((const char *)(uintptr_t)r->edx, path) || !HostPathDelete(path))
            dos_error(r, 2);
        return;
    }
    case 0x42: {
        unsigned int origin = r->eax & 0xff;
        if (handle >= COUNT(files) || !files[handle] || origin > 2) {
            dos_error(r, 6);
            return;
        }
        uint64_t position;
        int64_t distance = (int32_t)((r->ecx << 16) | (r->edx & 0xffff));
        if (!HostFileSeek(files[handle], distance, (int)origin, &position)) {
            dos_error(r, 25);
        } else {
            set_ax(r, (uint32_t)position);
            r->edx = (uint32_t)position >> 16;
        }
        return;
    }
    case 0x43: {
        char mapped[HOST_PATH];
        char overlay[HOST_PATH];
        const char *guest = (const char *)(uintptr_t)r->edx;
        const char *path = map_guest_path(guest, mapped);
        if (user_file_path(guest, overlay) &&
            (HostPathAttributes(overlay) >= 0 || (replay_session && HostIsCampaignFile(guest)))) path = overlay;
        long attributes = path ? HostPathAttributes(path) : -1;
        if ((r->eax & 0xff) != 0) dos_error(r, 1);
        else if (attributes < 0) dos_error(r, 2);
        else r->ecx = (uint32_t)attributes & 0x37;
        return;
    }
    case 0x44:
        if ((r->eax & 0xff) != 0) {
            dos_error(r, 1);
        } else if (handle < 3) {
            r->edx = 0x80 | (handle == 0 ? 1 : 2);
        } else if (handle < COUNT(files) && files[handle]) {
            r->edx = 2;
        } else {
            dos_error(r, 6);
        }
        if (getenv("JA_TRACE_STARTUP")) {
            trace_active = 1;
            r->flags |= 0x100;
        }
        return;
    case 0x48: {
        size_t bytes = r->eax & 0x80000000u ? r->ebx : (size_t)(r->ebx & 0xffff) * 16;
        void *block = bytes ? HostOsAllocate(bytes) : NULL;
        if (block) r->eax = (uint32_t)(uintptr_t)block;
        else dos_error(r, 8);
        return;
    }
    case 0x4a:
        // The Windows image already reserves the translated data and stack.
        return;
    case 0x4c:
        leave_display();
        fprintf(stderr, "DOS exit status %u\n", r->eax & 0xff);
        HostAudioShutdown();
        HostHookReport();
        HostOsExit((int)(r->eax & 0xff));
    case 0x56: {
        char old_path[HOST_PATH], new_path[HOST_PATH];
        if (!user_file_path((const char *)(uintptr_t)r->edx, old_path) ||
            !user_file_path((const char *)(uintptr_t)r->edi, new_path)) {
            dos_error(r, 5);
            return;
        }
        create_user_parent(new_path);
        if (!HostPathRename(old_path, new_path, 0)) dos_error(r, 2);
        return;
    }
    default:
        fprintf(stderr, "Unsupported DOS AH=%02X\n", ah);
        dos_error(r, 1);
        return;
    }
}

void X86_InterruptProcedureImpl(unsigned int number, Registers *r);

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
        uintptr_t base = descriptor_base[index];
        r->ecx = (r->ecx & 0xffff0000) | (uint32_t)(base >> 16);
        r->edx = (r->edx & 0xffff0000) | (uint32_t)(base & 0xffff);
        return;
    }
    case 0x0100: {
        size_t bytes = (size_t)(r->ebx & 0xffff) * 16;
        if (!bytes || bytes > 0x10000 - conventional_used || descriptor_count >= COUNT(descriptor_base)) {
            r->ebx = (uint32_t)((0x10000 - conventional_used) / 16);
            dos_error(r, 8);
            return;
        }
        uintptr_t base = (uintptr_t)(conventional + conventional_used);
        memset((void *)base, 0, bytes);
        conventional_used += bytes;
        descriptor_base[descriptor_count] = base;
        set_ax(r, (uint32_t)(base >> 4));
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
        RealRegisters *real = (RealRegisters *)(uintptr_t)r->edi;
        Registers call = { real->edi, real->esi, real->ebp, real->sp, real->ebx,
                           real->edx, real->ecx, real->eax, real->flags, real->ip };
        fprintf(stderr, "Real-mode interrupt %02X AX=%04X\n", vector, real->eax & 0xffff);
        X86_InterruptProcedureImpl(vector, &call);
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
        // No asynchronous DOS interrupt runs on these pages in this host.
        return;
    default:
        fprintf(stderr, "Unsupported DPMI AX=%04X\n", r->eax & 0xffff);
        dos_error(r, 0x8001);
        return;
    }
}

void host_hook_trace_interrupt(unsigned int number, uint32_t eax); /* host-hook.c: JA_HOOK_TRACE */
void X86_InterruptProcedureImpl(unsigned int number, Registers *r)
{
    host_hook_trace_interrupt(number, r->eax);
    unsigned int function = r->eax & 0xff00;
    if ((number != 0x21 || (function != 0x2c00 && function != 0x4000 && function != 0x4300))
        && interrupt_log_count++ < 160)
        fprintf(stderr, "int %02X AX=%04X BX=%04X CX=%04X DX=%08X at %p\n",
                number, r->eax & 0xffff, r->ebx & 0xffff, r->ecx & 0xffff,
                r->edx, (void *)(uintptr_t)r->eip);
    r->flags &= ~1u;
    switch (number & 0xff) {
    case 0x10:
        if ((r->eax & 0xff00) == 0 && set_video_mode(r->eax & 0x7f)) {
            if (display_mode == 0x13 && getenv("JA_TRACE_VIDEO")) {
                trace_active = 1;
                r->flags |= 0x100;
            }
            return;
        }
        if ((r->eax & 0xff00) == 0x0f00) {
            set_ax(r, 0x2800 | display_mode);
            r->ebx &= ~0xff00u;
            return;
        }
        break;
    case 0x16:
        if (((r->eax >> 8) & 0xff) == 1 || ((r->eax >> 8) & 0xff) == 0x11) {
            if (HostDisplayExists()) HostDisplayPump();
            if (guest_key_count) { r->flags &= ~0x40u; set_ax(r, peek_key()); }
            else if (HostConsoleKeyReady()) r->flags &= ~0x40u;
            else r->flags |= 0x40;
        } else {
            /* wait for a key; no checkpoint runs meanwhile, so the virtual clock is moved here
             * (1 ms a round), or scripted input after this point would never arrive */
            while (HostDisplayExists() && !guest_key_count && !HostConsoleKeyReady()) {
                if (host_virtual_step_ns) {
                    host_virtual_ns += 1000000;
                    HostAudioVirtualAdvance();
                }
                HostCustomMercPump();
                if (!host_virtual_step_ns) HostOsSleep(5);
            }
            set_ax(r, guest_key_count ? pop_key() : (unsigned int)HostConsoleKey());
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
            r->ebx = mouse_buttons & ~notice_buttons;
            r->ecx = mouse_x;
            r->edx = mouse_y;
            return;
        case 4:
            mouse_x = MAX(mouse_min_x, MIN(r->ecx & 0xffff, mouse_max_x));
            mouse_y = MAX(mouse_min_y, MIN(r->edx & 0xffff, HostPortraitMaxY(mouse_max_y)));
            warp_pointer();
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
            if (!r->ecx || r->edx == (uintptr_t)guest_mouse_handler) {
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

uint32_t X86_InPortProcedureImpl(unsigned int number, unsigned int width)
{
    unsigned int port = number & 0xffff;
    if (!logged_port[port]) {
        fprintf(stderr, "Read port %04X width %u\n", port, width);
        logged_port[port] = 1;
    }
    if (port == 0x3da) {
        /* The game waits for the retrace in loops that may not pass a timer checkpoint: on the
         * virtual clock every read moves the time on a little, or such a wait would never end. */
        if (host_virtual_step_ns) host_virtual_ns += 100;
        unsigned int phase = (unsigned int)(elapsed_microseconds() % 14268);
        return phase >= 12960 ? 9 : (phase % 35 >= 29);
    }
    return ports[port];
}

void X86_OutPortProcedureImpl(unsigned int number, unsigned int width, uint32_t value)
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
        uint32_t *color = &palette[dac_component / 3];
        uint32_t level = (value & 0x3f) * 255 / 63;
        if (level && !observed_palette) {
            observed_palette = 1;
            fprintf(stderr, "Guest uploaded non-black VGA palette entries\n");
        }
        switch (dac_component % 3) {
        case 0: *color = (*color & 0x00ffff) | level << 16; break;
        case 1: *color = (*color & 0xff00ff) | level << 8; break;
        case 2: *color = (*color & 0xffff00) | level; break;
        }
        dac_component = (dac_component + 1) % (256 * 3);
    }
}

uint32_t X86_ReadMemProcedureImpl(unsigned int address, unsigned int width)
{
    uint32_t value = 0;
    if (width <= 4 && address <= sizeof(low) - width)
        memcpy(&value, low + address, width);
    return value;
}

void X86_WriteMemProcedureImpl(unsigned int address, unsigned int width, uint32_t value)
{
    if (width <= 4 && address <= sizeof(low) - width)
        memcpy(low + address, &value, width);
}

/* ---- faults: the guest's interrupt table, in/out, the BIOS data area, crashes ----------------- */

static int report_fault(const HostFault *fault, HostCpu *cpu)
{
    if (fault->kind == HostFaultSingleStep) {
        if (!trace_active) return 0;
        trace_pc[trace_position++ % COUNT(trace_pc)] = cpu->eip;
        if (trace_position < 50000) {
            cpu->eflags |= 0x100;
        } else {
            cpu->eflags &= ~0x100u;
            trace_active = 0;
        }
        return 1;
    }
    if (fault->kind != HostFaultAccess && fault->kind != HostFaultIllegal && fault->kind != HostFaultPrivileged)
        return 0;
    const unsigned char *code = fault->pc;
#ifndef JA_LLASM
    /* The x86 build reaches DOS through faults; the llasm build calls the procedures directly
       (host-llasm.c), so a fault there is a crash of the host. */
    /* Linux reports in/out without port rights as an access fault; Windows as privileged. */
    if (fault->kind == HostFaultPrivileged || (fault->kind == HostFaultAccess && fault->operation == HostAccessUnknown)) {
        unsigned int prefix = code[0] == 0x66;
        unsigned int opcode = code[prefix];
        if ((opcode & 0xfc) == 0xe4 || (opcode & 0xfc) == 0xec) {
            unsigned int immediate = opcode < 0xec;
            unsigned int port = immediate ? code[prefix + 1] : cpu->edx & 0xffff;
            unsigned int width = (opcode & 1) ? (prefix ? 2 : 4) : 1;
            if (opcode & 2) {
                X86_OutPortProcedure(port, width, cpu->eax);
            } else {
                uint32_t mask = width == 4 ? 0xffffffffu : (1u << (width * 8)) - 1;
                cpu->eax = (cpu->eax & ~mask) | (X86_InPortProcedure(port, width) & mask);
            }
            cpu->eip += prefix + 1 + immediate;
            return 1;
        }
    }
    uintptr_t table_offset = (uintptr_t)code - (uintptr_t)guest_interrupt_table;
    if (fault->kind == HostFaultIllegal &&
        table_offset < 256 * 3 && table_offset % 3 == 0 &&
        code[0] == 0x0f && code[1] == 0x0b && code[2] == 0xc3) {
        Registers regs = { cpu->edi, cpu->esi, cpu->ebp, cpu->esp, cpu->ebx,
                           cpu->edx, cpu->ecx, cpu->eax, cpu->eflags, cpu->eip };
        X86_InterruptProcedureImpl((unsigned int)(table_offset / 3), &regs);
        cpu->edi = regs.edi;
        cpu->esi = regs.esi;
        cpu->ebx = regs.ebx;
        cpu->edx = regs.edx;
        cpu->ecx = regs.ecx;
        cpu->eax = regs.eax;
        cpu->eflags = regs.flags;
        cpu->eip += 2;
        return 1;
    }
    if (fault->kind == HostFaultAccess && fault->operation != HostAccessExecute &&
        fault->address >= 0x400 && fault->address < 0x500) {
        unsigned int width = code[0] == 0x66 ? 2 : 4;
        unsigned int prefix = width == 2;
        if ((code[prefix] & 0xfe) == 0xa0 || (code[prefix] & 0xfe) == 0xa2) {
            uint32_t address;
            memcpy(&address, code + prefix + 1, sizeof(address));
            if (address == fault->address) {
                if ((code[prefix] & 1) == 0) width = 1;
                uint32_t mask = width == 4 ? 0xffffffffu : ((1u << (width * 8)) - 1);
                if (code[prefix] & 2)
                    X86_WriteMemProcedureImpl(address, width, cpu->eax);
                else
                    cpu->eax = (cpu->eax & ~mask) | X86_ReadMemProcedureImpl(address, width);
                cpu->eip += prefix + 5;
                return 1;
            }
        }
    }
#endif
    uintptr_t image_base = HostOsImageBase();
    uintptr_t instruction = (uintptr_t)code;
    HostInputTraceRecord(input_elapsed(), InputTraceFault,
                         (unsigned int)fault->code, (unsigned int)(instruction - image_base), 0, 0);
    fprintf(stderr, "Guest fault %08lX at %p image-relative offset %08lX\n", fault->code,
            (const void *)code, (unsigned long)(instruction - image_base));
    if (fault->kind == HostFaultAccess) {
        int operation = fault->operation;
        fprintf(stderr, "Guest memory operation %s at %p\n",
                operation == HostAccessRead ? "read" : operation == HostAccessWrite ? "write" :
                operation == HostAccessExecute ? "execute" : "unknown",
                (void *)fault->address);
    }
    if (trace_position) {
        unsigned int first = trace_position > COUNT(trace_pc) ? trace_position - (unsigned int)COUNT(trace_pc) : 0;
        fprintf(stderr, "Trace after %u instructions:", trace_position);
        for (unsigned int i = first; i < trace_position; ++i)
            fprintf(stderr, " %08lX", (unsigned long)trace_pc[i % COUNT(trace_pc)]);
        fputc('\n', stderr);
    }
    fprintf(stderr, "Guest registers EAX=%08lX EBX=%08lX ECX=%08lX EDX=%08lX ESP=%08lX ESI=%08lX EDI=%08lX EBP=%08lX\n",
            (unsigned long)cpu->eax, (unsigned long)cpu->ebx, (unsigned long)cpu->ecx, (unsigned long)cpu->edx,
            (unsigned long)cpu->esp, (unsigned long)cpu->esi, (unsigned long)cpu->edi, (unsigned long)cpu->ebp);
    if (fault->kind != HostFaultAccess || fault->operation != HostAccessExecute)
        fprintf(stderr, "Guest bytes at fault: %02X %02X %02X %02X\n", code[0], code[1], code[2], code[3]);
    if (cpu->esp > (uintptr_t)&stack_start - 0x10000 && cpu->esp < (uintptr_t)&stack_start - 32) {
        const uint32_t *stack = (const uint32_t *)(uintptr_t)cpu->esp;
        fprintf(stderr, "Guest stack:");
        for (unsigned int i = 0; i < 8; ++i) fprintf(stderr, " %08X", stack[i]);
        fputc('\n', stderr);
    }
    if (HostDisplayExists()) HostDisplayRelease();
    HostOsExit(100);
}

static int run_game(void);

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int commits_since_baseline = MAX(0, JA_BUILD_NUMBER - JA_COMMIT_BASELINE);
    snprintf(window_title, sizeof window_title, "Jagged Alliance Plus v" JA_RELEASE_VERSION ".%d",
             JA_BUILD_BASELINE + commits_since_baseline);
    int launched = HostLaunchStart();
    if (launched >= 0) return launched;
    return HostOsRunGame(run_game);
}

static int run_game(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    fprintf(stderr, "Windows host build %s %s, image base %p\n", __DATE__, __TIME__, (void *)HostOsImageBase());
    fprintf(stderr, "Host display backend: %s\n", HostDisplayName());
    const char *virtual_clock = getenv("JA_VIRTUAL_CLOCK");
    if (virtual_clock && strtoul(virtual_clock, NULL, 10)) {
        host_virtual_step_ns = (uint32_t)strtoul(virtual_clock, NULL, 10);
        fprintf(stderr, "Virtual clock: %u ns per timer checkpoint\n", host_virtual_step_ns);
    }
    clock_frequency = HostOsCounterFrequency();
    clock_start = HostOsCounter();
    const char *delay = getenv("JA_CAPTURE_MS");
    if (delay) capture_delay = strtoul(delay, NULL, 10);
    probe_event_path = getenv("JA_PROBE_EVENTS");
    read_probe_events();
    video = HostOsMapFixed(0xa0000, 0x20000);
    if (!video) {
        fprintf(stderr, "Could not map VGA memory: %lu\n", HostOsLastError());
        return HostLaunchVgaFailed();
    }
    HostOsProfileStart();   /* JA_PROFILE; after the fixed mapping, which its thread must not take */
    if (!HostOsPrepareCode()) {
        fprintf(stderr, "Could not make the translated code writable: %lu\n", HostOsLastError());
        return 103;
    }
    /* The item map icons (SINV.DAT, 0x2000 bytes at loc_A6C48) are drawing programs too and lie
       directly before the tile programs; without this they ran only when they shared a page. */
    if (!HostOsMakeExecutable(guest_tile_code - 0x2000, 0x42000)) {
        fprintf(stderr, "Could not make the original tile renderer buffer executable: %lu\n", HostOsLastError());
        return 103;
    }
    input_probe = getenv("JA_INPUT_PROBE") != NULL;
    unsigned char *psp = NULL;
    for (uintptr_t base = 0x20000; base <= 0x80000 && !psp; base += 0x10000)
        psp = HostOsMapFixed(base, 0x10000);
    if (!psp) {
        fprintf(stderr, "Could not map DOS startup memory: %lu\n", HostOsLastError());
        return 101;
    }
    conventional = psp;
    unsigned char *env = psp + 0x1000;
    uint16_t env_segment = (uint16_t)((uintptr_t)env >> 4);
    uint32_t psp_address = (uint32_t)(uintptr_t)psp;
    uint32_t stack_address = (uint32_t)(uintptr_t)&stack_start;
    const char environment[] = "PATH=C:\\\0\0\1\0C:\\JA.EXE";
    memcpy(env, environment, sizeof(environment));
    memcpy(psp + 0x2c, &env_segment, sizeof(env_segment));
    psp[0x81] = '\r';
    memcpy(low, psp, 256);
    memcpy(startup + 0x10, &psp_address, sizeof(psp_address));
    memcpy(startup + 0x1c, &stack_address, sizeof(stack_address));
    char replay_root[HOST_PATH] = { 0 };
    if (!HostInputTraceOpen(getenv("JA_RECORD_INPUT"), getenv("JA_REPLAY_INPUT"), getenv("JA_WRITE_ROOT"), replay_root))
        return 104;
    if (*replay_root) {
        char library[HOST_PATH];
        if (!HostPathJoin(library, sizeof library, replay_root, "saves")) return 104;
        HostOsSetEnv("JA_SAVE_LIBRARY", library);
        const char *selected = getenv("JA_SAVE_LIBRARY");
        if (!selected || strcmp(selected, library) != 0) return 104;
        HostOsSetEnv("JA_WRITE_ROOT", replay_root);
        selected = getenv("JA_WRITE_ROOT");
        if (!selected || strcmp(selected, replay_root) != 0) return 104;
        HostOsSetEnv("JA_SETTINGS_DIR", replay_root);
        selected = HostSettingsDir();
        if (!selected || strcmp(selected, replay_root) != 0) return 104;
        replay_session = 1;
    }
    write_root = getenv("JA_WRITE_ROOT");
    if (write_root && (replay_session || !getenv("JA_ASSET_CACHE")))
        HostOsSetEnv("JA_ASSET_CACHE", write_root);
    if (getenv("JA_ASSET_CACHE")) HostPathMakeDirs(getenv("JA_ASSET_CACHE"));
    HostMenuLoad(getenv("JA_MENU_ART_DIR"));
    HostModsApply(); /* Generate assets before the guest opens them. */
    HostMapsLoad();
    HostCampaignScriptsLoad();
    HostStashLoad();
    started = HostOsTicks();
    HostTimerInitialize();
    HostOsInstallFaultHandler(report_fault);
    fprintf(stderr, "Windows host calling guest entry %p with guest stack %p\n", (void *)&guest_entry, (void *)&stack_start);
    RunGuest();
    leave_display();
    HostAudioShutdown();
    fprintf(stderr, "Guest entry returned to Windows at BIOS tick %u\n", last_tick);
    return 0;
}
