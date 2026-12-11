/* Window-system backend with SDL3 (host-platform.h): window, presentation, keyboard and mouse,
 * sound output, message boxes, folder dialog, disc progress window, indexed PNG. Built by CMake
 * (CMakeLists.txt) for Windows and Linux. Needs SDL 3.4 or later (SDL_LoadPNG).
 *
 * The picture: the 320 x 200 frame goes into a streaming texture that the renderer scales to the
 * picture rectangle (nearest pixel); when the core composes the picture itself (zoomed-out map,
 * bullet tracer) that image goes into a second texture of the picture's size and is shown 1:1.
 * Window captures (JA_PROBE_EVENTS "capture n 1") come from HostCompose in host.c, the same
 * image in both backends; "capture n 2" reads back what the renderer drew. */
#define _CRT_SECURE_NO_WARNINGS
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-keybindings.h"
#include "host-menu.h"
#include "host-input-trace.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif


static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *frame_texture, *picture_texture;
static int picture_texture_w, picture_texture_h;
static int display_shown, cursor_hidden, focused, confined;
static HostRect confined_picture;
static uint32_t frame_pixels[320 * 200];

const char *HostDisplayName(void)
{
    static char name[96];
    if (!name[0]) {
        int version = SDL_GetVersion();
        snprintf(name, sizeof name, "SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(version),
                 SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version));
    }
    return name;
}

static int sdl_ready(SDL_InitFlags flags)
{
    if ((SDL_WasInit(flags) & flags) == flags) return 1;
    if (SDL_InitSubSystem(flags)) return 1;
    fprintf(stderr, "SDL could not start (flags %x): %s\n", (unsigned)flags, SDL_GetError());
    return 0;
}

/* ---- synthetic input (scripted events) --------------------------------------------------------- */

enum { PostKey = 1, PostMouse, PostClose };
static struct Posted { int kind; unsigned int a; int b, c; } posted[64];
static unsigned int posted_count;

static void post(int kind, unsigned int a, int b, int c)
{
    if (posted_count < 64) posted[posted_count++] = (struct Posted){ kind, a, b, c };
}

/* ---- keyboard -------------------------------------------------------------------------------- */

/* SDL scancode (USB usage) -> PC scan code set 1 (what Windows reports in a key message). */
static unsigned char pc_scan(SDL_Scancode code)
{
    static const unsigned char letters[26] = { 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                               0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C };
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) return letters[code - SDL_SCANCODE_A];
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0) return (unsigned char)(0x02 + (code - SDL_SCANCODE_1));
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F10) return (unsigned char)(0x3B + (code - SDL_SCANCODE_F1));
    switch (code) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 0x1C;
    case SDL_SCANCODE_ESCAPE: return 0x01;
    case SDL_SCANCODE_BACKSPACE: return 0x0E;
    case SDL_SCANCODE_TAB: return 0x0F;
    case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_MINUS: return 0x0C;
    case SDL_SCANCODE_EQUALS: return 0x0D;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1A;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1B;
    case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSHASH: return 0x2B;
    case SDL_SCANCODE_SEMICOLON: return 0x27;
    case SDL_SCANCODE_APOSTROPHE: return 0x28;
    case SDL_SCANCODE_GRAVE: return 0x29;
    case SDL_SCANCODE_COMMA: return 0x33;
    case SDL_SCANCODE_PERIOD: return 0x34;
    case SDL_SCANCODE_SLASH: case SDL_SCANCODE_KP_DIVIDE: return 0x35;
    case SDL_SCANCODE_CAPSLOCK: return 0x3A;
    case SDL_SCANCODE_F11: return 0x57;
    case SDL_SCANCODE_F12: return 0x58;
    case SDL_SCANCODE_PRINTSCREEN: case SDL_SCANCODE_KP_MULTIPLY: return 0x37;
    case SDL_SCANCODE_SCROLLLOCK: return 0x46;
    case SDL_SCANCODE_PAUSE: case SDL_SCANCODE_NUMLOCKCLEAR: return 0x45;
    case SDL_SCANCODE_INSERT: case SDL_SCANCODE_KP_0: return 0x52;
    case SDL_SCANCODE_HOME: case SDL_SCANCODE_KP_7: return 0x47;
    case SDL_SCANCODE_PAGEUP: return 0x49;
    case SDL_SCANCODE_KP_9: return KeyNum9;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_KP_PERIOD: return 0x53;
    case SDL_SCANCODE_END: case SDL_SCANCODE_KP_1: return 0x4F;
    case SDL_SCANCODE_PAGEDOWN: return 0x51;
    case SDL_SCANCODE_KP_3: return KeyNum3;
    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: return 0x4D;
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: return 0x4B;
    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: return 0x50;
    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: return 0x48;
    case SDL_SCANCODE_KP_5: return 0x4C;
    case SDL_SCANCODE_KP_MINUS: return 0x4A;
    case SDL_SCANCODE_KP_PLUS: return 0x4E;
    case SDL_SCANCODE_NONUSBACKSLASH: return 0x56;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return 0x1D;
    case SDL_SCANCODE_LSHIFT: return 0x2A;
    case SDL_SCANCODE_RSHIFT: return 0x36;
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return 0x38;
    default: return 0;
    }
}

int HostLayoutChord(unsigned ascii)
{
    SDL_Keymod mods = SDL_KMOD_NONE;
    SDL_Scancode code = SDL_GetScancodeFromKey((SDL_Keycode)ascii,&mods);
    unsigned scan = pc_scan(code);
    return scan ? (int)scan | (mods & SDL_KMOD_SHIFT ? 256 : 0) |
           (mods & SDL_KMOD_CTRL ? 512 : 0) | (mods & SDL_KMOD_ALT ? 1024 : 0) : 0;
}

void HostLayoutKeyName(unsigned scan, char *out, size_t size)
{
    out[0] = 0;
    for (int i = 1; i < SDL_SCANCODE_COUNT; ++i) {
        if (pc_scan((SDL_Scancode)i) != scan) continue;
        snprintf(out,size,"%s",SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)i,SDL_KMOD_NONE,false)));
        break;
    }
}

/* Windows virtual-key code (scripted events use them) -> SDL scancode. */
static SDL_Scancode from_vk(unsigned int vk)
{
    if (vk >= 'A' && vk <= 'Z') return (SDL_Scancode)(SDL_SCANCODE_A + (vk - 'A'));
    if (vk >= '1' && vk <= '9') return (SDL_Scancode)(SDL_SCANCODE_1 + (vk - '1'));
    if (vk == '0') return SDL_SCANCODE_0;
    if (vk >= 0x70 && vk <= 0x7B) return vk <= 0x79 ? (SDL_Scancode)(SDL_SCANCODE_F1 + (vk - 0x70)) : (SDL_Scancode)(SDL_SCANCODE_F11 + (vk - 0x7A));
    if (vk >= 0x61 && vk <= 0x69) return (SDL_Scancode)(SDL_SCANCODE_KP_1 + (vk - 0x61));
    switch (vk) {
    case 0x08: return SDL_SCANCODE_BACKSPACE;
    case 0x09: return SDL_SCANCODE_TAB;
    case 0x0D: return SDL_SCANCODE_RETURN;
    case 0x10: return SDL_SCANCODE_LSHIFT;
    case 0x11: return SDL_SCANCODE_LCTRL;
    case 0x12: return SDL_SCANCODE_LALT;
    case 0x14: return SDL_SCANCODE_CAPSLOCK;
    case 0x1B: return SDL_SCANCODE_ESCAPE;
    case 0x20: return SDL_SCANCODE_SPACE;
    case 0x21: return SDL_SCANCODE_PAGEUP;
    case 0x22: return SDL_SCANCODE_PAGEDOWN;
    case 0x23: return SDL_SCANCODE_END;
    case 0x24: return SDL_SCANCODE_HOME;
    case 0x25: return SDL_SCANCODE_LEFT;
    case 0x26: return SDL_SCANCODE_UP;
    case 0x27: return SDL_SCANCODE_RIGHT;
    case 0x28: return SDL_SCANCODE_DOWN;
    case 0x2D: return SDL_SCANCODE_INSERT;
    case 0x2E: return SDL_SCANCODE_DELETE;
    case 0x60: return SDL_SCANCODE_KP_0;
    case 0x6A: return SDL_SCANCODE_KP_MULTIPLY;
    case 0x6B: return SDL_SCANCODE_KP_PLUS;
    case 0x6D: return SDL_SCANCODE_KP_MINUS;
    case 0x6E: return SDL_SCANCODE_KP_PERIOD;
    case 0x6F: return SDL_SCANCODE_KP_DIVIDE;
    case 0x90: return SDL_SCANCODE_NUMLOCKCLEAR;
    case 0x91: return SDL_SCANCODE_SCROLLLOCK;
    case 0xA0: return SDL_SCANCODE_LSHIFT;
    case 0xA1: return SDL_SCANCODE_RSHIFT;
    case 0xA2: return SDL_SCANCODE_LCTRL;
    case 0xA3: return SDL_SCANCODE_RCTRL;
    case 0xBA: return SDL_SCANCODE_SEMICOLON;
    case 0xBB: return SDL_SCANCODE_EQUALS;
    case 0xBC: return SDL_SCANCODE_COMMA;
    case 0xBD: return SDL_SCANCODE_MINUS;
    case 0xBE: return SDL_SCANCODE_PERIOD;
    case 0xBF: return SDL_SCANCODE_SLASH;
    case 0xC0: return SDL_SCANCODE_GRAVE;
    case 0xDB: return SDL_SCANCODE_LEFTBRACKET;
    case 0xDC: return SDL_SCANCODE_BACKSLASH;
    case 0xDD: return SDL_SCANCODE_RIGHTBRACKET;
    case 0xDE: return SDL_SCANCODE_APOSTROPHE;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}

/* The modifiers only while the window has the keyboard focus, so that a scripted run with a hidden
 * window does not take Caps Lock, Num Lock or held keys of the desktop (as the Win32 backend). */
static SDL_Keymod mod_state(void)
{
    return window && SDL_GetKeyboardFocus() == window ? SDL_GetModState() : SDL_KMOD_NONE;
}

unsigned int HostKeyModifiers(void)
{
    SDL_Keymod mod = mod_state();
    unsigned int modifiers = 0;
    if (mod & SDL_KMOD_RSHIFT) modifiers |= 1;
    if (mod & SDL_KMOD_LSHIFT) modifiers |= 2;
    if (mod & SDL_KMOD_CTRL) modifiers |= 4;
    if (mod & SDL_KMOD_ALT) modifiers |= 8;
    if (mod & SDL_KMOD_SCROLL) modifiers |= 16;
    if (mod & SDL_KMOD_NUM) modifiers |= 32;
    if (mod & SDL_KMOD_CAPS) modifiers |= 64;
    return modifiers;
}

int HostKeyLeftCtrl(void)
{
    return (mod_state() & SDL_KMOD_LCTRL) != 0;
}

/* The character a key types, as Windows' ToAscii gives it (0 for none). */
static unsigned int key_character(SDL_Scancode code, SDL_Keymod mod)
{
    switch (code) {
    case SDL_SCANCODE_ESCAPE: return 27;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 13;
    case SDL_SCANCODE_BACKSPACE: return 8;
    case SDL_SCANCODE_TAB: return 9;
    case SDL_SCANCODE_KP_DIVIDE: return '/';
    case SDL_SCANCODE_KP_MULTIPLY: return '*';
    case SDL_SCANCODE_KP_MINUS: return '-';
    case SDL_SCANCODE_KP_PLUS: return '+';
    default: break;
    }
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_PERIOD) {
        if (!(mod & SDL_KMOD_NUM)) return 0;
        if (code == SDL_SCANCODE_KP_PERIOD) return '.';
        if (code == SDL_SCANCODE_KP_0) return '0';
        return '1' + (code - SDL_SCANCODE_KP_1);
    }
    SDL_Keycode key = SDL_GetKeyFromScancode(code, mod & (SDL_KMOD_SHIFT | SDL_KMOD_CAPS | SDL_KMOD_MODE), false);
    if (key >= 'a' && key <= 'z' && (mod & SDL_KMOD_CTRL)) return key - 'a' + 1;
    if (mod & SDL_KMOD_CTRL) return 0;
    if (key >= 32 && key < 256) return (unsigned int)key;
    return 0;
}

/* One key press: a plain key, Alt + letter (kind 1), F10 (kind 2); Alt with anything else is a
 * system key Windows keeps for itself. */
static void key_down(SDL_Scancode code, SDL_Keymod mod, int alt, int repeat)
{
    if (code == SDL_SCANCODE_PRINTSCREEN) return;
    unsigned int scan = pc_scan(code);
    if (!scan) return;
    int letter = code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z;
    int system = (alt && !(mod & SDL_KMOD_CTRL)) || code == SDL_SCANCODE_F10;
    int kind = 0;
    if (system) {
        if (alt && (letter || KeyUsesSystemChord(scan,HostKeyModifiers() | 8))) kind = 1;
        else if (code == SDL_SCANCODE_F10) kind = 2;
        else return;
    }
    HostOnKey(scan, kind == 1 ? 0 : key_character(code, mod), HostKeyModifiers(), kind, repeat);
}

/* ---- window ---------------------------------------------------------------------------------- */

static void client_size(int *width, int *height)
{
    *width = *height = 0;
    if (window) SDL_GetWindowSizeInPixels(window, width, height);
}

static void picture_rect(HostRect *picture)
{
    int width, height;
    client_size(&width, &height);
    HostRect client = { 0, 0, width, height };
    HostWindowPicture(&client, picture);
}

static float pixel_scale(void)
{
    float density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return density > 0 ? density : 1.0f;
}

static void update_pointer_rules(void)
{
    int active = HostDisplayActive();
    int visible = window && display_shown && !(SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED));
    int confine = active && visible && focused;
    if (confine) {
        HostRect p;
        picture_rect(&p);
        float scale = pixel_scale();
        SDL_Rect area = { (int)(p.left / scale), (int)(p.top / scale), (int)((p.right - p.left) / scale), (int)((p.bottom - p.top) / scale) };
        confined = SDL_SetWindowMouseRect(window, &area);
        if (confined) confined_picture = p;
    } else if (confined && window) {
        SDL_SetWindowMouseRect(window, NULL);
        confined = 0;
    }
    if (active && !cursor_hidden) { SDL_HideCursor(); cursor_hidden = 1; }
    if (!active && cursor_hidden) { SDL_ShowCursor(); cursor_hidden = 0; }
}

int HostDisplayCreate(void)
{
    if (!sdl_ready(SDL_INIT_VIDEO)) return 0;
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1"); /* japlus.rc */
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
#endif
    window = SDL_CreateWindow(HostWindowTitle(), 1280, 800, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    if (!window) {
        fprintf(stderr, "VGA window creation failed: %s\n", SDL_GetError());
        return 0;
    }
    renderer = SDL_CreateRenderer(window, NULL);
    if (!renderer) {
        fprintf(stderr, "VGA renderer creation failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        window = NULL;
        return 0;
    }
    SDL_SetRenderVSync(renderer, 0);
    frame_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 320, 200);
    if (frame_texture) SDL_SetTextureScaleMode(frame_texture, SDL_SCALEMODE_NEAREST);
    fprintf(stderr, "SDL window ready: video driver %s, renderer %s\n", SDL_GetCurrentVideoDriver(), SDL_GetRendererName(renderer));
    return frame_texture != NULL;
}

int HostDisplayExists(void) { return window != NULL; }

/* ---- placement: settings.json holds the normal (not maximized) outer rectangle ---------- */

#ifdef _WIN32
static HWND native_window(void)
{
    return (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
}
#endif
static HostRect normal_rect;   /* elsewhere: the client rectangle in screen coordinates */
static int normal_known;

static int restore_placement(void)
{
    HostRect normal;
    int maximized;
    if (!HostOnRestorePlacement(&normal, &maximized)) return 0;
#ifdef _WIN32
    /* the same file as the Windows backend: the outer rectangle in workspace coordinates */
    WINDOWPLACEMENT placement = { sizeof placement };
    HWND hwnd = native_window();
    placement.showCmd = SW_HIDE;
    SetRect(&placement.rcNormalPosition, normal.left, normal.top, normal.right, normal.bottom);
    if (!hwnd || !SetWindowPlacement(hwnd, &placement)) {
        fprintf(stderr, "Could not restore window placement: %lu\n", GetLastError());
        return 0;
    }
#else
    SDL_SetWindowPosition(window, (int)normal.left, (int)normal.top);
    SDL_SetWindowSize(window, (int)(normal.right - normal.left), (int)(normal.bottom - normal.top));
    normal_rect = normal;
    normal_known = 1;
#endif
    return maximized;
}

void HostDisplaySavePlacement(void)
{
    if (!window || !display_shown || HostWindowFullscreen()) return;
    SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    if (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN)) return;
#ifdef _WIN32
    WINDOWPLACEMENT placement = { sizeof placement };
    HWND hwnd = native_window();
    if (!hwnd || !GetWindowPlacement(hwnd, &placement)) return;
    RECT r = placement.rcNormalPosition;
    HostRect rect = { r.left, r.top, r.right, r.bottom };
    HostOnSavePlacement(&rect, IsZoomed(hwnd) != 0);
#else
    int maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    if (!maximized) {
        int x, y, w, h;
        SDL_GetWindowPosition(window, &x, &y);
        SDL_GetWindowSize(window, &w, &h);
        normal_rect = (HostRect){ x, y, x + w, y + h };
        normal_known = 1;
    }
    if (normal_known) HostOnSavePlacement(&normal_rect, maximized);
#endif
}

/* Size and mode from settings.json (host-mods-window.c). 0 = leave the window as it is. */
static int apply_settings(int maximized)
{
    int fullscreen;
    long width, height;
    if (!HostWindowReadSettings(&fullscreen, &width, &height)) return maximized;
    if (fullscreen) {
        /* Borderless full screen on the monitor the (restored) window sits on. */
        SDL_DisplayID screen = SDL_GetDisplayForWindow(window);
        SDL_Rect bounds = { 0 };
        if (!screen || !SDL_GetDisplayBounds(screen, &bounds)) return maximized;
        HostWindowNoteFullscreen(1);
        SDL_SetWindowFullscreenMode(window, NULL);
        SDL_SetWindowFullscreen(window, true);
        fprintf(stderr, "Window: full screen (borderless) %d x %d\n", bounds.w, bounds.h);
        return 0;
    }
    if (width && height) {
        /* Keep where the window was; give its inside the asked size. A window larger than the
         * monitor's work area is moved so that its title bar stays reachable. */
        int x, y, top = 0, left = 0, bottom = 0, right = 0;
        SDL_GetWindowPosition(window, &x, &y);
        SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
        SDL_Rect work;
        SDL_DisplayID screen = SDL_GetDisplayForWindow(window);
        if (screen && SDL_GetDisplayUsableBounds(screen, &work)) {
            int outer_w = (int)width + left + right, outer_h = (int)height + top + bottom;
            int ox = x - left, oy = y - top;
            if (ox + outer_w > work.x + work.w) ox = work.x + work.w - outer_w;
            if (oy + outer_h > work.y + work.h) oy = work.y + work.h - outer_h;
            if (ox < work.x) ox = work.x;
            if (oy < work.y) oy = work.y;
            x = ox + left;
            y = oy + top;
        }
        SDL_SetWindowSize(window, (int)width, (int)height);
        SDL_SetWindowPosition(window, x, y);
        fprintf(stderr, "Window: %ld x %ld from settings.json\n", width, height);
        return 0; /* an asked size wins over "was maximized" */
    }
    return maximized;
}

/* The settings screen changed windowMode, windowWidth / windowHeight or keepAspect: apply them to
 * the window as it is now (host-options-screen.c). */
void HostDisplayApplySettings(void)
{
    int fullscreen;
    long width, height;
    if (!HostWindowReadSettings(&fullscreen, &width, &height) || !window || !display_shown) return;
    if (!fullscreen && HostWindowFullscreen()) {
        SDL_SetWindowFullscreen(window, false);
        HostWindowNoteFullscreen(0);
        SDL_SyncWindow(window);
        if (!width || !height) { width = 1280; height = 800; SDL_SetWindowSize(window, 1280, 800); }
    }
    if (!fullscreen && width && height && (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)) SDL_RestoreWindow(window);
    if (fullscreen != HostWindowFullscreen() || (!fullscreen && width && height)) apply_settings(0);
    SDL_SyncWindow(window);
    update_pointer_rules();
    HostDisplayPresent();
}

void HostDisplayShow(void)
{
    if (!display_shown) {
        int maximized = apply_settings(restore_placement());
        SDL_ShowWindow(window);
        if (maximized) SDL_MaximizeWindow(window);
    } else {
        SDL_ShowWindow(window);
    }
    SDL_SyncWindow(window);
    display_shown = !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
    focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    update_pointer_rules();
    HostDisplayPresent();
}

void HostDisplayHide(void)
{
    if (!window) return;
    SDL_HideWindow(window);
    update_pointer_rules();
}

int HostDisplayVisible(void)
{
    return window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
}

void HostDisplayClient(int *width, int *height) { client_size(width, height); }

void HostDisplayRelease(void)
{
    if (confined && window) SDL_SetWindowMouseRect(window, NULL);
    confined = 0;
}

/* ---- presentation ------------------------------------------------------------------------------- */

static int draw(void)
{
    HostRect p;
    picture_rect(&p);
    if (HostTacticalFramePending()) return -1;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (!HostDisplayActive()) return 0;
    if (confined && (p.left != confined_picture.left || p.right != confined_picture.right ||
                     p.top != confined_picture.top || p.bottom != confined_picture.bottom))
        update_pointer_rules();
    int picture_w = p.right - p.left, picture_h = p.bottom - p.top;
    if (picture_w <= 0 || picture_h <= 0) return 0;
    SDL_FRect target = { (float)p.left, (float)p.top, (float)picture_w, (float)picture_h };
    const uint32_t *composed = HostComposePicture(picture_w, picture_h);
    if (composed) {
        if (!picture_texture || picture_texture_w != picture_w || picture_texture_h != picture_h) {
            if (picture_texture) SDL_DestroyTexture(picture_texture);
            picture_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, picture_w, picture_h);
            picture_texture_w = picture_texture ? picture_w : 0;
            picture_texture_h = picture_texture ? picture_h : 0;
            if (!picture_texture) return 0;
            SDL_SetTextureScaleMode(picture_texture, SDL_SCALEMODE_NEAREST);
        }
        if (!SDL_UpdateTexture(picture_texture, NULL, composed, picture_w * 4)) return 0;
        return SDL_RenderTexture(renderer, picture_texture, NULL, &target);
    }
    const unsigned char *frame = HostFrame();
    const uint32_t *palette = HostPalette();
    for (int i = 0; i < 320 * 200; ++i) frame_pixels[i] = palette[frame[i]];
    if (!SDL_UpdateTexture(frame_texture, NULL, frame_pixels, 320 * 4)) return 0;
    if (HostMenuVisible()) {
        static int presented;
        if (!presented) {
            presented = 1;
            fprintf(stderr, "Original menu artwork presented at %d x %d using the back buffer\n", picture_w, picture_h);
        }
    }
    return SDL_RenderTexture(renderer, frame_texture, NULL, &target);
}

/* The game runs on this thread, so a present must not wait. With vsync off a renderer still
 * blocks when its queue of finished frames is full: Direct3D 11's flip swap chain holds a few,
 * and the core presents at 60 Hz, the rate the compositor takes them. Once the queue had filled,
 * every present waited for the next refresh (10-16 ms of every 16.7 ms), the game got about 1 %
 * of the time it gets with a hidden window, and the intro ran seconds behind (an Escape was
 * acted on only when the logo had finished by itself). A present that took longer than
 * present_wait_ns waited for the queue: the next one is left out, so the compositor takes a
 * frame without a new one arriving and the queue has room again. */
static unsigned int present_skip;
static const uint64_t present_wait_ns = 4000000;

void HostDisplayPresent(void)
{
    /* A hidden window shows nothing (Windows sends no WM_PAINT to it either): no drawing then. */
    if (!window || (SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) return;
    if (present_skip) {
        --present_skip;
        return;
    }
    int painted = draw();
    if (painted < 0) return;
    uint64_t start = SDL_GetTicksNS();
    SDL_RenderPresent(renderer);
    if (SDL_GetTicksNS() - start > present_wait_ns) present_skip = 1;
    if (painted) HostNotePaint();
}

int HostDisplayReadBack(uint32_t *pixels, int width, int height)
{
    if (!window) return 0;
    if (draw() < 0) return 0;
    SDL_Surface *shot = SDL_RenderReadPixels(renderer, NULL);
    SDL_RenderPresent(renderer);
    if (!shot) return 0;
    SDL_Surface *converted = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_XRGB8888);
    SDL_DestroySurface(shot);
    if (!converted) return 0;
    int ok = converted->w >= width && converted->h >= height;
    if (ok)
        for (int y = 0; y < height; ++y)
            memcpy(pixels + (size_t)y * width, (const unsigned char *)converted->pixels + (size_t)y * converted->pitch, (size_t)width * 4);
    SDL_DestroySurface(converted);
    return ok;
}

/* ---- events ---------------------------------------------------------------------------------- */

void HostDisplayPump(void)
{
    /* scripted input first: Windows delivered posted messages before newer input */
    unsigned int count = posted_count;
    posted_count = 0;
    for (unsigned int i = 0; i < count; ++i) {
        const struct Posted *p = &posted[i];
        if (p->kind == PostClose) HostOnClose();
        if (p->kind == PostMouse) HostOnMouse(p->a, p->b, p->c);
        if (p->kind == PostKey && !HostInputTraceReplaying()) {
            if (p->a == 0x2c && !p->b) {
                HostOnKey(0xb7,0,0,0,0);
                continue;
            }
            SDL_Scancode code = from_vk(p->a);
            if (code != SDL_SCANCODE_UNKNOWN) key_down(code, mod_state(), p->b != 0, 0);
        }
    }
    SDL_Event event;
    float scale = pixel_scale();
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            HostOnClose();
            break;
        case SDL_EVENT_MOUSE_MOTION:
            HostOnMouse(1, (int)(event.motion.x * scale), (int)(event.motion.y * scale));
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            int down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            unsigned int bits = event.button.button == SDL_BUTTON_LEFT ? 2 : event.button.button == SDL_BUTTON_RIGHT ? 8 :
                                event.button.button == SDL_BUTTON_MIDDLE ? 32 : 0;
            unsigned action = down ? bits : bits * 2;
            if (action == 2 && (HostKeyModifiers() & 3)) action |= HostMouseShift;
            if (bits) HostOnMouse(action, (int)(event.button.x * scale), (int)(event.button.y * scale));
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            float y = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            HostOnWheel((int)(y * 120.0f + (y < 0 ? -0.5f : 0.5f)));
            break;
        }
        case SDL_EVENT_KEY_UP:
            if (event.key.scancode == SDL_SCANCODE_PRINTSCREEN &&
                !(event.key.mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)))
                HostOnKey(0xb7,0,0,0,0);
            break;
        case SDL_EVENT_KEY_DOWN:
            if (!HostInputTraceReplaying())
                key_down(event.key.scancode, event.key.mod, (event.key.mod & SDL_KMOD_ALT) != 0, event.key.repeat);
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            focused = 1;
            update_pointer_rules();
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            focused = 0;
            HostOnFocusLost();
            update_pointer_rules();
            break;
        case SDL_EVENT_WINDOW_MOVED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            update_pointer_rules();
            HostOnPlacementChanged();
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_HIDDEN:
        case SDL_EVENT_WINDOW_SHOWN:
            update_pointer_rules();
            break;
        default:
            break;
        }
    }
}

void HostDisplayReportPointer(void)
{
    if (!window || SDL_GetMouseFocus() != window) return;
    float x, y, scale = pixel_scale();
    SDL_GetMouseState(&x, &y);
    int width, height;
    client_size(&width, &height);
    int px = (int)(x * scale), py = (int)(y * scale);
    if (px >= 0 && py >= 0 && px < width && py < height) post(PostMouse, 1, px, py);
}

void HostDisplayPostKey(unsigned int vk, int alt) { post(PostKey, vk, alt, 0); }
void HostDisplayPostMouse(unsigned int event, int x, int y) { post(PostMouse, event, x, y); }
void HostDisplayPostClose(void) { post(PostClose, 0, 0, 0); }

/* ---- message boxes, folder dialog, progress window ------------------------------------------ */

int HostAsk(const char *utf8_text, int buttons, int icon, int default_no)
{
    SDL_MessageBoxButtonData choices[2];
    int count = 0;
    if (buttons == HostAskYesNo) {
        choices[count++] = (SDL_MessageBoxButtonData){ default_no ? 0 : SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, HostAnswerYes, "Yes" };
        choices[count++] = (SDL_MessageBoxButtonData){ (default_no ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0) | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, HostAnswerNo, "No" };
    } else if (buttons == HostAskOkCancel) {
        choices[count++] = (SDL_MessageBoxButtonData){ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, HostAnswerOk, "OK" };
        choices[count++] = (SDL_MessageBoxButtonData){ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, HostAnswerCancel, "Cancel" };
    } else {
        choices[count++] = (SDL_MessageBoxButtonData){ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, HostAnswerOk, "OK" };
    }
    SDL_MessageBoxData box = { 0 };
    box.flags = (icon == HostIconError ? SDL_MESSAGEBOX_ERROR : icon == HostIconWarning ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION) |
                SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.title = "Jagged Alliance";
    box.message = utf8_text;
    box.numbuttons = count;
    box.buttons = choices;
    int answer = -1;
    if (!SDL_ShowMessageBox(&box, &answer)) {
        fprintf(stderr, "Message box failed: %s\n", SDL_GetError());
        return buttons == HostAskOk ? HostAnswerOk : HostAnswerCancel;
    }
    if (answer < 0) return buttons == HostAskYesNo ? HostAnswerNo : buttons == HostAskOkCancel ? HostAnswerCancel : HostAnswerOk;
    return answer;
}

static struct { int done; char path[HOST_PATH * 3]; } folder_answer;

static void SDLCALL folder_chosen(void *context, const char *const *list, int filter)
{
    (void)context;
    (void)filter;
    if (list && list[0] && strlen(list[0]) < sizeof folder_answer.path) strcpy(folder_answer.path, list[0]);
    folder_answer.done = 1;
}

int HostPickFolder(const char *title, char *utf8, size_t size)
{
    utf8[0] = 0;
    if (!sdl_ready(SDL_INIT_VIDEO)) return 0;
    folder_answer.done = 0;
    folder_answer.path[0] = 0;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title);
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, folder_chosen, NULL, props);
    while (!folder_answer.done) {
        SDL_PumpEvents();
        SDL_Delay(20);
    }
    SDL_DestroyProperties(props);
    if (strlen(folder_answer.path) >= size) return 0;
    strcpy(utf8, folder_answer.path);
    return utf8[0] != 0;
}

static SDL_Window *progress_window;
static SDL_Renderer *progress_renderer;
static char progress_text[256];

static void progress_draw(void)
{
    if (!progress_renderer) return;
    SDL_SetRenderDrawColor(progress_renderer, 240, 240, 240, 255);
    SDL_RenderClear(progress_renderer);
    SDL_SetRenderDrawColor(progress_renderer, 0, 0, 0, 255);
    /* the debug font is 8 x 8 pixels; break the text into lines of at most 54 characters */
    char line[64];
    float y = 14;
    const char *p = progress_text;
    while (*p) {
        size_t n = strcspn(p, "\n");
        size_t take = n > 54 ? 54 : n;
        if (n > 54) { size_t space = take; while (space > 0 && p[space] != ' ') --space; if (space) take = space; }
        memcpy(line, p, take);
        line[take] = 0;
        SDL_RenderDebugText(progress_renderer, 16, y, line);
        y += 12;
        p += take;
        if (*p == ' ' || *p == '\n') ++p;
    }
    SDL_RenderPresent(progress_renderer);
}

void HostProgressOpen(void)
{
    if (!sdl_ready(SDL_INIT_VIDEO)) return;
    if (!SDL_CreateWindowAndRenderer("Jagged Alliance", 460, 96, 0, &progress_window, &progress_renderer)) {
        progress_window = NULL;
        progress_renderer = NULL;
        return;
    }
    progress_draw();
}

void HostProgressText(const char *text)
{
    snprintf(progress_text, sizeof progress_text, "%s", text);
    if (!progress_window) return;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || event.type == SDL_EVENT_QUIT) {
            if (HostAsk("Stop preparing the game files? The game will not start; the next start continues where this one stopped.",
                        HostAskYesNo, HostIconInfo, 0) == HostAnswerYes) HostOsExit(1);
        }
    }
    progress_draw();
}

void HostProgressClose(void)
{
    if (progress_renderer) SDL_DestroyRenderer(progress_renderer);
    if (progress_window) SDL_DestroyWindow(progress_window);
    progress_renderer = NULL;
    progress_window = NULL;
}

/* ---- sound output: an SDL audio stream that asks for blocks from its own thread --------------- */

static SDL_AudioStream *stream;
static unsigned int block_frames;
static void (*render_block)(short *out, unsigned int frames);
static short block[4096 * 2];

static void SDLCALL audio_needed(void *context, SDL_AudioStream *output, int additional, int total)
{
    (void)context;
    (void)total;
    int bytes = (int)block_frames * 4;
    while (additional > 0) {
        render_block(block, block_frames);
        SDL_PutAudioStreamData(output, block, bytes);
        additional -= bytes;
    }
}

int HostAudioOpen(unsigned int rate, unsigned int frames, void (*render)(short *out, unsigned int frames))
{
    if (frames > 4096) return 0;
    if (!sdl_ready(SDL_INIT_AUDIO)) {
        fprintf(stderr, "Native audio device unavailable (SDL audio: %s)\n", SDL_GetError());
        return 0;
    }
    block_frames = frames;
    render_block = render;
    SDL_AudioSpec spec = { SDL_AUDIO_S16LE, 2, (int)rate };
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_needed, NULL);
    if (!stream) {
        fprintf(stderr, "Native audio device unavailable (SDL: %s)\n", SDL_GetError());
        return 0;
    }
    if (!SDL_ResumeAudioStreamDevice(stream)) {
        fprintf(stderr, "Native audio device could not start (SDL: %s)\n", SDL_GetError());
        SDL_DestroyAudioStream(stream);
        stream = NULL;
        return 0;
    }
    fprintf(stderr, "Native SDL audio output opened at %u Hz (driver %s)\n", rate, SDL_GetCurrentAudioDriver());
    return 1;
}

void HostAudioClose(void)
{
    if (stream) SDL_DestroyAudioStream(stream);   /* stops the device and waits for the callback */
    stream = NULL;
}

struct HostThread { SDL_Thread *thread; };

HostThread *HostThreadStart(int (*work)(void *), void *context)
{
    HostThread *thread = malloc(sizeof *thread);
    if (!thread) return NULL;
    thread->thread = SDL_CreateThread(work, "HD music", context);
    if (!thread->thread) { free(thread); return NULL; }
    return thread;
}

void HostThreadJoin(HostThread *thread)
{
    if (!thread) return;
    SDL_WaitThread(thread->thread, NULL);
    free(thread);
}

struct HostMutex { SDL_Mutex *mutex; };

HostMutex *HostMutexCreate(void)
{
    HostMutex *m = calloc(1, sizeof *m);
    if (m && !(m->mutex = SDL_CreateMutex())) { free(m); m = NULL; }
    return m;
}

void HostMutexLock(HostMutex *m) { if (m) SDL_LockMutex(m->mutex); }
void HostMutexUnlock(HostMutex *m) { if (m) SDL_UnlockMutex(m->mutex); }

void HostMutexDestroy(HostMutex *m)
{
    if (!m) return;
    SDL_DestroyMutex(m->mutex);
    free(m);
}


/* The game moved the pointer (int 33h function 4): move the real pointer there too (see the Win32
   host). Only while the window has the keyboard focus and is shown. */
void HostDisplayWarpPointer(int client_x, int client_y)
{
    if (!window || !HostDisplayVisible() || SDL_GetKeyboardFocus() != window) return;
    SDL_WarpMouseInWindow(window, (float)client_x, (float)client_y);
}
