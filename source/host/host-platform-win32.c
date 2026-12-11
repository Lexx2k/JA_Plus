/* Window-system backend for Windows with Win32, GDI and winmm (host-platform.h): the
 * reference backend, the host as it was before the SDL backend. Built by source\build\build-host.cmd. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <shobjidl.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-keybindings.h"
#include "host-menu.h"
#include "host-input-trace.h"

#pragma comment(lib, "ole32.lib")

static HWND display;
static BOOL display_shown;
static BOOL screenshot_hotkey;
enum { ScreenshotHotkey = 1 };
static BOOL cursor_confined, window_sizing, window_menu;
static RECT cursor_bounds, confined_picture;
static struct {
    BITMAPINFOHEADER header;
    RGBQUAD colors[256];
} vga_bitmap = { { sizeof(BITMAPINFOHEADER), 320, -200, 1, 8, BI_RGB, 0, 0, 0, 256, 0 } };

const char *HostDisplayName(void) { return "Windows (Win32/GDI)"; }

static void picture_rect(HWND window, RECT *client, RECT *picture)
{
    GetClientRect(window, client);
    HostRect c = { client->left, client->top, client->right, client->bottom }, p;
    HostWindowPicture(&c, &p);
    SetRect(picture, p.left, p.top, p.right, p.bottom);
}

static void release_cursor(void)
{
    if (!cursor_confined) return;
    RECT current;
    if (!GetClipCursor(&current) || EqualRect(&current, &cursor_bounds)) ClipCursor(NULL);
    cursor_confined = FALSE;
}

static void confine_cursor(HWND window)
{
    if (!HostDisplayActive() || !IsWindowVisible(window) || IsIconic(window) ||
        GetForegroundWindow() != window || window_sizing || window_menu) {
        release_cursor();
        return;
    }

    RECT client, picture;
    picture_rect(window, &client, &picture); /* keep the pointer on the picture, not on the black bars */
    if (IsRectEmpty(&client)) {
        release_cursor();
        return;
    }
    POINT top_left = { picture.left, picture.top };
    POINT bottom_right = { picture.right, picture.bottom };
    if (!ClientToScreen(window, &top_left) || !ClientToScreen(window, &bottom_right)) {
        release_cursor();
        return;
    }

    RECT bounds = { top_left.x, top_left.y, bottom_right.x, bottom_right.y };
    if (ClipCursor(&bounds)) {
        if (!GetClipCursor(&cursor_bounds)) cursor_bounds = bounds;
        confined_picture = picture;
        cursor_confined = TRUE;
    } else {
        release_cursor();
    }
}

static UINT restore_window_placement(void)
{
    HostRect normal;
    int maximized;
    if (!HostOnRestorePlacement(&normal, &maximized)) return SW_SHOW;
    // WINDOWPLACEMENT uses workspace coordinates and Windows brings off-screen windows back.
    WINDOWPLACEMENT placement = { sizeof placement };
    placement.showCmd = SW_HIDE;
    SetRect(&placement.rcNormalPosition, normal.left, normal.top, normal.right, normal.bottom);
    if (!SetWindowPlacement(display, &placement)) {
        fprintf(stderr, "Could not restore window placement: %lu\n", GetLastError());
        return SW_SHOW;
    }
    return maximized ? SW_SHOWMAXIMIZED : SW_SHOW;
}

void HostDisplaySavePlacement(void)
{
    if (!display || !display_shown || !IsWindowVisible(display) || IsIconic(display) || HostWindowFullscreen()) return;
    WINDOWPLACEMENT placement = { sizeof placement };
    if (!GetWindowPlacement(display, &placement)) return;
    RECT normal = placement.rcNormalPosition;
    HostRect rect = { normal.left, normal.top, normal.right, normal.bottom };
    HostOnSavePlacement(&rect, IsZoomed(display) != 0);
}

/* ---- display scaling (japlus.manifest: per monitor, so every size here is in real pixels) ------- */

typedef UINT (WINAPI *DpiForWindow)(HWND);
typedef BOOL (WINAPI *AdjustForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);
typedef HANDLE (WINAPI *SetThreadDpi)(HANDLE);

/* Windows 10 1607 and later; NULL before that */
static void *user32(const char *name)
{
    return (void *)GetProcAddress(GetModuleHandleA("user32.dll"), name);
}

static UINT window_dpi(HWND window)
{
    DpiForWindow get = (DpiForWindow)user32("GetDpiForWindow");
    UINT dpi = get ? get(window) : 0;
    return dpi ? dpi : 96;
}

/* The window rectangle around a client area, with the frame of a display scaled to dpi. */
static void frame_rect(RECT *rect, DWORD style, UINT dpi)
{
    AdjustForDpi adjust = (AdjustForDpi)user32("AdjustWindowRectExForDpi");
    if (!adjust || !adjust(rect, style, FALSE, 0, dpi)) AdjustWindowRect(rect, style, FALSE);
}

/* The borderless window over the whole monitor it is on. */
static void cover_monitor(HWND window, const RECT *monitor)
{
    SetWindowPos(window, HWND_TOP, monitor->left, monitor->top, monitor->right - monitor->left,
                 monitor->bottom - monitor->top, SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

static void cover_current_monitor(HWND window)
{
    MONITORINFO info = { sizeof info };
    if (GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &info)) cover_monitor(window, &info.rcMonitor);
}

/* The window came to a display with another scale: its picture keeps its size in pixels, only the
 * frame around it changes. */
static void dpi_changed(HWND window, UINT dpi)
{
    if (HostWindowFullscreen()) { cover_current_monitor(window); return; }
    if (IsZoomed(window) || IsIconic(window)) return;
    RECT now, wanted;
    GetWindowRect(window, &now);
    GetClientRect(window, &wanted);
    frame_rect(&wanted, (DWORD)GetWindowLongPtrA(window, GWL_STYLE), dpi);
    SetWindowPos(window, NULL, now.left, now.top, wanted.right - wanted.left, wanted.bottom - wanted.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

/* Size and mode from settings.json (host-mods-window.c); returns the show command to use. */
static UINT window_apply(HWND window, UINT show)
{
    int fullscreen;
    long width, height;
    if (!HostWindowReadSettings(&fullscreen, &width, &height)) return show;
    if (fullscreen) {
        /* Borderless window over the whole monitor the (restored) window sits on. */
        MONITORINFO info = { sizeof info };
        HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoA(monitor, &info)) return show;
        HostWindowNoteFullscreen(1);
        SetWindowLongPtrA(window, GWL_STYLE, WS_POPUP);
        cover_monitor(window, &info.rcMonitor);
        fprintf(stderr, "Window: full screen (borderless) %ld x %ld\n",
                info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top);
        return SW_SHOW;
    }
    if (width && height) {
        /* Keep where the window was; give its inside the asked size. A window larger than the
         * monitor's work area is moved so that its title bar stays reachable. */
        RECT now, wanted = { 0, 0, width, height };
        GetWindowRect(window, &now);
        frame_rect(&wanted, (DWORD)GetWindowLongPtrA(window, GWL_STYLE), window_dpi(window));
        int outer_w = wanted.right - wanted.left, outer_h = wanted.bottom - wanted.top;
        MONITORINFO info = { sizeof info };
        int x = now.left, y = now.top;
        if (GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &info)) {
            if (x + outer_w > info.rcWork.right) x = info.rcWork.right - outer_w;
            if (y + outer_h > info.rcWork.bottom) y = info.rcWork.bottom - outer_h;
            if (x < info.rcWork.left) x = info.rcWork.left;
            if (y < info.rcWork.top) y = info.rcWork.top;
        }
        if (show == SW_SHOWMAXIMIZED) show = SW_SHOW; /* an asked size wins over "was maximized" */
        SetWindowPos(window, NULL, x, y, outer_w, outer_h, SWP_NOZORDER | SWP_NOACTIVATE);
        fprintf(stderr, "Window: %ld x %ld from settings.json\n", width, height);
    }
    return show;
}

/* ---- painting -------------------------------------------------------------------------------- */

static HDC menu_frame_dc;
static HBITMAP menu_frame_bitmap;
static SIZE menu_frame_size;

static BOOL resize_menu_frame(HDC target, int width, int height)
{
    if (menu_frame_bitmap && menu_frame_size.cx == width && menu_frame_size.cy == height) return TRUE;
    if (!menu_frame_dc) {
        menu_frame_dc = CreateCompatibleDC(target);
        if (!menu_frame_dc) return FALSE;
    }
    HBITMAP bitmap = CreateCompatibleBitmap(target, width, height);
    if (!bitmap) return FALSE;
    if (!SelectObject(menu_frame_dc, bitmap)) {
        DeleteObject(bitmap);
        return FALSE;
    }
    if (menu_frame_bitmap) DeleteObject(menu_frame_bitmap);
    menu_frame_bitmap = bitmap;
    menu_frame_size = (SIZE){ width, height };
    return TRUE;
}

static BOOL menu_paint(HDC target, int x, int y, int width, int height)
{
    static BOOL presented;
    if (width <= 0 || height <= 0 || !resize_menu_frame(target, width, height)) return FALSE;
    SetStretchBltMode(menu_frame_dc, COLORONCOLOR);
    if (StretchDIBits(menu_frame_dc, 0, 0, width, height, 0, 0, 320, 200,
                      HostFrame(), (const BITMAPINFO *)&vga_bitmap, DIB_RGB_COLORS, SRCCOPY) == GDI_ERROR) return FALSE;
    if (!BitBlt(target, x, y, width, height, menu_frame_dc, 0, 0, SRCCOPY)) return FALSE;
    if (!presented) {
        presented = TRUE;
        fprintf(stderr, "Original menu artwork presented at %d x %d using the back buffer\n", width, height);
    }
    return TRUE;
}

static BOOL paint_window(HWND window, HDC dc)
{
    RECT client, picture;
    picture_rect(window, &client, &picture);
    if (HostTacticalFramePending()) return FALSE;
    if (cursor_confined && !EqualRect(&picture, &confined_picture)) confine_cursor(window);
    /* The picture keeps its proportions; what is left of the window is black. */
    int picture_w = picture.right - picture.left, picture_h = picture.bottom - picture.top;
    if (picture.left > 0) PatBlt(dc, 0, 0, picture.left, client.bottom, BLACKNESS);
    if (picture.right < client.right) PatBlt(dc, picture.right, 0, client.right - picture.right, client.bottom, BLACKNESS);
    if (picture.top > 0) PatBlt(dc, 0, 0, client.right, picture.top, BLACKNESS);
    if (picture.bottom < client.bottom) PatBlt(dc, 0, picture.bottom, client.right, client.bottom - picture.bottom, BLACKNESS);
    memcpy(vga_bitmap.colors, HostPalette(), sizeof vga_bitmap.colors);
    if (HostMenuVisible()) return menu_paint(dc, picture.left, picture.top, picture_w, picture_h);
    const uint32_t *composed = HostComposePicture(picture_w, picture_h);
    if (composed) {
        BITMAPINFO image = { 0 };
        image.bmiHeader.biSize = sizeof image.bmiHeader;
        image.bmiHeader.biWidth = picture_w;
        image.bmiHeader.biHeight = -picture_h;
        image.bmiHeader.biPlanes = 1;
        image.bmiHeader.biBitCount = 32;
        return SetDIBitsToDevice(dc, picture.left, picture.top, picture_w, picture_h, 0, 0, 0, picture_h,
                                 composed, &image, DIB_RGB_COLORS) != 0;
    }
    return StretchDIBits(dc, picture.left, picture.top, picture_w, picture_h, 0, 0, 320, 200,
                         HostFrame(), (const BITMAPINFO *)&vga_bitmap, DIB_RGB_COLORS, SRCCOPY) != GDI_ERROR;
}

/* ---- keyboard ------------------------------------------------------------------------------------ */

/* The keyboard as the game window sees it: the real state only while the window has the focus.
 * A hidden test window never has it, so a scripted run does not depend on the keys (Ctrl, Shift,
 * Caps Lock, Num Lock) of whoever uses the desktop meanwhile. */
static void keyboard_state(BYTE state[256])
{
    memset(state, 0, 256);
    if (display && GetForegroundWindow() == display) GetKeyboardState(state);
}

unsigned int HostKeyModifiers(void)
{
    BYTE state[256];
    keyboard_state(state);
    unsigned int modifiers = 0;
    if (state[VK_RSHIFT] & 128) modifiers |= 1;
    if (state[VK_LSHIFT] & 128) modifiers |= 2;
    if (state[VK_CONTROL] & 128) modifiers |= 4;
    if (state[VK_MENU] & 128) modifiers |= 8;
    if (state[VK_SCROLL] & 1) modifiers |= 16;
    if (state[VK_NUMLOCK] & 1) modifiers |= 32;
    if (state[VK_CAPITAL] & 1) modifiers |= 64;
    return modifiers;
}

int HostKeyLeftCtrl(void)
{
    if (!display || GetForegroundWindow() != display) return 0;   /* as keyboard_state */
    return (GetKeyState(VK_LCONTROL) < 0) || (GetAsyncKeyState(VK_LCONTROL) < 0);
}

/* Translate a printable default using the player's current keyboard layout. */
int HostLayoutChord(unsigned ascii)
{
    SHORT vk = VkKeyScanA((char)ascii);
    if (vk == -1) return 0;
    unsigned mods = (unsigned short)vk >> 8;
    unsigned scan = MapVirtualKeyA(vk & 255, MAPVK_VK_TO_VSC);
    return scan ? (int)scan | (mods & 1 ? 256 : 0) | (mods & 2 ? 512 : 0) | (mods & 4 ? 1024 : 0) : 0;
}

void HostLayoutKeyName(unsigned scan, char *out, size_t size)
{
    unsigned vk = MapVirtualKeyA(scan,MAPVK_VSC_TO_VK_EX);
    unsigned glyph = MapVirtualKeyW(vk,MAPVK_VK_TO_CHAR) & 0x7fffffffu;
    if (glyph > 32 && glyph < 127) { snprintf(out,size,"%c",(int)glyph); return; }
    if (!GetKeyNameTextA((LONG)(scan << 16),out,(int)size)) out[0] = 0;
}

static void key_message(UINT vk, UINT scan, UINT physical_scan, int kind, int repeat)
{
    if (!scan) return;
    BYTE state[256];
    WORD translated = 0;
    keyboard_state(state);
    unsigned int modifiers = HostKeyModifiers();
    if (ToAscii(vk, scan, state, &translated, 0) != 1) translated = 0;
    if (vk == VK_ESCAPE) translated = 27;
    if (vk == VK_RETURN) translated = 13;
    HostOnKey(physical_scan, translated, modifiers, kind, repeat);
}

/* ---- the window ------------------------------------------------------------------------------------ */

static LRESULT CALLBACK window_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE) release_cursor();
        else confine_cursor(window);
        break;
    case WM_SETFOCUS:
        /* Windows can route Print Screen to Snipping Tool before sending key events. */
        if (!screenshot_hotkey)
            screenshot_hotkey = RegisterHotKey(window, ScreenshotHotkey, MOD_NOREPEAT, VK_SNAPSHOT);
        confine_cursor(window);
        HostDisplayReportPointer();
        break;
    case WM_KILLFOCUS:
        if (screenshot_hotkey) UnregisterHotKey(window, ScreenshotHotkey);
        screenshot_hotkey = FALSE;
        release_cursor();
        HostOnFocusLost();
        break;
    case WM_DPICHANGED:
        dpi_changed(window, HIWORD(wparam));
        return 0;
    case WM_DISPLAYCHANGE:
        if (display_shown && HostWindowFullscreen()) cover_current_monitor(window);
        break;
    case WM_MOVE:
    case WM_SIZE:
        confine_cursor(window);
        if (!window_sizing) HostOnPlacementChanged();
        break;
    case WM_DESTROY:
        if (screenshot_hotkey) UnregisterHotKey(window, ScreenshotHotkey);
        screenshot_hotkey = FALSE;
        release_cursor();
        break;
    case WM_HOTKEY:
        if (wparam == ScreenshotHotkey && GetForegroundWindow() == window) HostOnKey(0xb7,0,0,0,0);
        return 0;
    case WM_KEYUP:
        if (wparam != VK_SNAPSHOT) break;
        if (!screenshot_hotkey && !(HostKeyModifiers() & 15u)) HostOnKey(0xb7,0,0,0,0);
        return 0;
    case WM_SHOWWINDOW:
        if (!wparam) release_cursor();
        break;
    case WM_ENTERSIZEMOVE:
        window_sizing = TRUE;
        release_cursor();
        break;
    case WM_EXITSIZEMOVE:
        window_sizing = FALSE;
        confine_cursor(window);
        HostOnPlacementChanged();
        break;
    case WM_ENTERMENULOOP:
        window_menu = TRUE;
        release_cursor();
        break;
    case WM_EXITMENULOOP:
        window_menu = FALSE;
        confine_cursor(window);
        break;
    }
    if (message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT && HostDisplayActive()) {
        SetCursor(NULL);
        return TRUE;
    }
    if (message == WM_ERASEBKGND && HostDisplayActive()) return TRUE;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        if (HostDisplayActive() && paint_window(window, dc)) HostNotePaint();
        EndPaint(window, &paint);
        return 0;
    }
    unsigned int event = 0;
    if (HostInputTraceReplaying() && message >= WM_MOUSEMOVE && message <= WM_MBUTTONUP)
        return 0;
    switch (message) {
    case WM_MOUSEMOVE: event = 1; break;
    case WM_LBUTTONDOWN: event = 2; break;
    case WM_LBUTTONUP: event = 4; break;
    case WM_RBUTTONDOWN: event = 8; break;
    case WM_RBUTTONUP: event = 16; break;
    case WM_MBUTTONDOWN: event = 32; break;
    case WM_MBUTTONUP: event = 64; break;
    }
    if (event == 2 && (wparam & MK_SHIFT)) event |= HostMouseShift;
    if (event) HostOnMouse(event, (short)LOWORD(lparam), (short)HIWORD(lparam));
    /* Alt + letter (Alt-X exit, Alt-S save, Alt-R restore) and F10 arrive as system keys. */
    UINT scan = ((unsigned long)lparam >> 16) & 255;
    UINT physical_scan = scan;
    if (!(lparam & (1L << 24))) {
        if (scan == 0x49) physical_scan = KeyNum9;
        if (scan == 0x51) physical_scan = KeyNum3;
    }
    BOOL alt_x = message == WM_SYSKEYDOWN && (lparam & (1L << 29)) && wparam >= 'A' && wparam <= 'Z';
    BOOL f10 = message == WM_SYSKEYDOWN && wparam == VK_F10;
    if (message == WM_SYSKEYDOWN && (lparam & (1L << 29)) && !alt_x && !f10)
        alt_x = KeyUsesSystemChord(physical_scan,HostKeyModifiers() | 8);
    if (message == WM_MOUSEWHEEL) {
        HostOnWheel(GET_WHEEL_DELTA_WPARAM(wparam));
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_SNAPSHOT) return 0;
    if (message == WM_KEYDOWN || alt_x || f10) {
        if (!HostInputTraceReplaying())
            key_message((UINT)wparam, scan, physical_scan, alt_x ? 1 : f10 ? 2 : 0, (lparam & (1L << 30)) != 0);
        return 0;
    }
    /* TranslateMessage turns Alt + letter into WM_SYSCHAR as well; DefWindowProc would look for a
     * menu with that letter, find none (the window has no menu) and beep. Alt + Space still opens
     * the system menu. */
    if (message == WM_SYSCHAR && wparam != ' ') return 0;
    /* With that letter swallowed, DefWindowProc takes the release of Alt for a lone Alt and enters
     * menu mode, which eats the next click. The window has no menu: only Alt + Space (lparam ' ')
     * may open the system menu from the keyboard. */
    if (message == WM_SYSCOMMAND && (wparam & 0xfff0) == SC_KEYMENU && lparam != ' ') return 0;
    if (message == WM_CLOSE) HostOnClose();
    return DefWindowProcA(window, message, wparam, lparam);
}

int HostDisplayCreate(void)
{
    const char class_name[] = "JAWindowsVGA";
    HINSTANCE instance = GetModuleHandleA(NULL);
    WNDCLASSA window_class = { 0 };
    window_class.lpfnWndProc = window_message;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorA(NULL, IDC_ARROW);
    window_class.hIcon = LoadIconA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(1)); /* japlus.rc */
    window_class.lpszClassName = class_name;
    if (!RegisterClassA(&window_class)) {
        fprintf(stderr, "VGA window class failed: %lu\n", GetLastError());
        return 0;
    }
    display = CreateWindowA(class_name, HostWindowTitle(), WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, NULL, NULL, instance, NULL);
    if (!display) {
        fprintf(stderr, "VGA window creation failed: %lu\n", GetLastError());
        return 0;
    }
    /* The size without any setting grows with the display's scale. */
    UINT dpi = window_dpi(display);
    RECT size = { 0, 0, MulDiv(1280, dpi, 96), MulDiv(800, dpi, 96) };
    frame_rect(&size, WS_OVERLAPPEDWINDOW, dpi);
    RECT now;
    GetWindowRect(display, &now);
    int w = size.right - size.left, h = size.bottom - size.top, x = now.left, y = now.top;
    MONITORINFO info = { sizeof info };
    if (GetMonitorInfoA(MonitorFromWindow(display, MONITOR_DEFAULTTOPRIMARY), &info)) {
        w = min(w, info.rcWork.right - info.rcWork.left);
        h = min(h, info.rcWork.bottom - info.rcWork.top);
        x = max(info.rcWork.left, min(x, info.rcWork.right - w));
        y = max(info.rcWork.top, min(y, info.rcWork.bottom - h));
    }
    SetWindowPos(display, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    return 1;
}

int HostDisplayExists(void) { return display != NULL; }

void HostDisplayShow(void)
{
    UINT show = display_shown ? SW_SHOW : window_apply(display, restore_window_placement());
    ShowWindow(display, show);
    if (!IsWindowVisible(display)) ShowWindow(display, show);
    display_shown = IsWindowVisible(display);
    confine_cursor(display);
    UpdateWindow(display);
}

/* The settings screen changed windowMode, windowWidth / windowHeight or keepAspect: apply them to
 * the window as it is now (host-options-screen.c). */
void HostDisplayApplySettings(void)
{
    int fullscreen;
    long width, height;
    if (!HostWindowReadSettings(&fullscreen, &width, &height) || !display || !display_shown) return;
    LONG_PTR visible = IsWindowVisible(display) ? WS_VISIBLE : 0;
    MONITORINFO info = { sizeof info };
    if (!GetMonitorInfoA(MonitorFromWindow(display, MONITOR_DEFAULTTOPRIMARY), &info)) return;
    if (fullscreen) {
        if (!HostWindowFullscreen()) {
            HostDisplaySavePlacement();
            if (IsZoomed(display)) ShowWindow(display, SW_RESTORE);
            HostWindowNoteFullscreen(1);
            SetWindowLongPtrA(display, GWL_STYLE, WS_POPUP | visible);
            cover_monitor(display, &info.rcMonitor);
            fprintf(stderr, "Window: full screen (borderless) from the settings screen\n");
        }
    } else {
        int was_fullscreen = HostWindowFullscreen();
        if (!width || !height) {
            if (!was_fullscreen) goto done;
            width = 1280;
            height = 800;
        }
        if (was_fullscreen) {
            HostWindowNoteFullscreen(0);
            SetWindowLongPtrA(display, GWL_STYLE, WS_OVERLAPPEDWINDOW | visible);
        } else if (IsZoomed(display)) ShowWindow(display, SW_RESTORE);
        RECT wanted = { 0, 0, width, height };
        frame_rect(&wanted, WS_OVERLAPPEDWINDOW, window_dpi(display));
        int outer_w = wanted.right - wanted.left, outer_h = wanted.bottom - wanted.top;
        RECT now;
        GetWindowRect(display, &now);
        int x = was_fullscreen ? info.rcWork.left + (info.rcWork.right - info.rcWork.left - outer_w) / 2 : now.left;
        int y = was_fullscreen ? info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - outer_h) / 2 : now.top;
        if (x + outer_w > info.rcWork.right) x = info.rcWork.right - outer_w;
        if (y + outer_h > info.rcWork.bottom) y = info.rcWork.bottom - outer_h;
        if (x < info.rcWork.left) x = info.rcWork.left;
        if (y < info.rcWork.top) y = info.rcWork.top;
        SetWindowPos(display, NULL, x, y, outer_w, outer_h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        fprintf(stderr, "Window: %ld x %ld from the settings screen\n", width, height);
    }
done:
    if (visible) confine_cursor(display);
    InvalidateRect(display, NULL, TRUE);
}

void HostDisplayHide(void) { ShowWindow(display, SW_HIDE); }
int HostDisplayVisible(void) { return display && IsWindowVisible(display); }

void HostDisplayClient(int *width, int *height)
{
    RECT client = { 0 };
    if (display) GetClientRect(display, &client);
    *width = client.right;
    *height = client.bottom;
}

void HostDisplayPresent(void)
{
    InvalidateRect(display, NULL, FALSE);
    UpdateWindow(display);
}

void HostDisplayPump(void)
{
    MSG message;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }

    /* Windows can release a clip without delivering a move or activation. */
    static DWORD last_clip_check;
    DWORD now = GetTickCount();
    if (now - last_clip_check >= 100) {
        last_clip_check = now;
        if (display && GetForegroundWindow() == display && GetFocus() == display &&
            !window_sizing && !window_menu) {
            RECT clip;
            if (!cursor_confined || !GetClipCursor(&clip) || !EqualRect(&clip, &cursor_bounds)) {
                confine_cursor(display);
                if (cursor_confined) HostDisplayReportPointer();
            }
        }
    }
}

void HostDisplayRelease(void) { release_cursor(); }

int HostDisplayReadBack(uint32_t *pixels, int width, int height)
{
    BITMAPINFO bitmap = { 0 };
    BITMAPINFOHEADER *info = &bitmap.bmiHeader;
    info->biSize = sizeof *info;
    info->biWidth = width;
    info->biHeight = -height;
    info->biPlanes = 1;
    info->biBitCount = 32;
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;
    void *bits = NULL;
    BOOL captured = FALSE;
    HBITMAP image = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &bits, NULL, 0);
    if (image) {
        HGDIOBJ previous = SelectObject(dc, image);
        HDC screen = GetDC(display);
        captured = screen && BitBlt(dc, 0, 0, width, height, screen, 0, 0, SRCCOPY);
        if (screen) ReleaseDC(display, screen);
        GdiFlush();
        if (captured) memcpy(pixels, bits, (size_t)width * height * 4);
        SelectObject(dc, previous);
        DeleteObject(image);
    }
    DeleteDC(dc);
    return captured;
}

void HostDisplayReportPointer(void)
{
    POINT pointer;
    RECT client;
    if (display && GetCursorPos(&pointer) && ScreenToClient(display, &pointer) && GetClientRect(display, &client) &&
        PtInRect(&client, pointer))
        PostMessageA(display, WM_MOUSEMOVE, 0, MAKELPARAM(pointer.x, pointer.y));
}

void HostDisplayPostKey(unsigned int vk, int alt)
{
    unsigned int scan = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    if (vk == VK_SNAPSHOT && !alt) {
        PostMessageA(display, WM_KEYUP, vk, 1 | ((LPARAM)scan << 16) | (LPARAM)0xc0000000u);
        return;
    }
    UINT message = alt ? WM_SYSKEYDOWN : WM_KEYDOWN;
    LPARAM key = 1 | ((LPARAM)scan << 16) | (alt ? (1L << 29) : 0);
    if (vk == VK_PRIOR || vk == VK_NEXT) key |= 1L << 24;
    PostMessageA(display, message, vk, key);
}

void HostDisplayPostMouse(unsigned int event, int x, int y)
{
    LPARAM point = MAKELPARAM(x, y);
    if (event == 1) PostMessageA(display, WM_MOUSEMOVE, 0, point);
    if ((event & ~HostMouseShift) == 2)
        PostMessageA(display, WM_LBUTTONDOWN, MK_LBUTTON | ((event & HostMouseShift) ? MK_SHIFT : 0), point);
    if (event == 4) PostMessageA(display, WM_LBUTTONUP, 0, point);
    if (event == 8) PostMessageA(display, WM_RBUTTONDOWN, MK_RBUTTON, point);
    if (event == 16) PostMessageA(display, WM_RBUTTONUP, 0, point);
}

void HostDisplayPostClose(void) { PostMessageA(display, WM_CLOSE, 0, 0); }

/* ---- message boxes, folder dialog, progress window ------------------------------------------ */

int HostAsk(const char *utf8_text, int buttons, int icon, int default_no)
{
    wchar_t w[2048];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8_text, -1, w, 2048)) w[0] = 0;
    UINT type = buttons == HostAskYesNo ? MB_YESNO : buttons == HostAskOkCancel ? MB_OKCANCEL : MB_OK;
    type |= icon == HostIconError ? MB_ICONERROR : icon == HostIconWarning ? MB_ICONWARNING : MB_ICONINFORMATION;
    type |= default_no ? MB_DEFBUTTON2 : MB_DEFBUTTON1;
    return MessageBoxW(NULL, w, L"Jagged Alliance", type | MB_SETFOREGROUND);
}

int HostPickFolder(const char *title, char *utf8, size_t size)
{
    utf8[0] = 0;
    wchar_t wtitle[512];
    if (!MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 512)) wtitle[0] = 0;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *dialog = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&dialog))) {
        DWORD options = 0;
        IFileOpenDialog_GetOptions(dialog, &options);
        IFileOpenDialog_SetOptions(dialog, options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        IFileOpenDialog_SetTitle(dialog, wtitle);
        IShellItem *item = NULL;
        if (SUCCEEDED(IFileOpenDialog_Show(dialog, NULL)) && SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item))) {
            wchar_t *name = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &name))) {
                if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, (int)size, NULL, NULL)) utf8[0] = 0;
                CoTaskMemFree(name);
            }
            IShellItem_Release(item);
        }
        IFileOpenDialog_Release(dialog);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return utf8[0] != 0;
}

static HWND progress_window;
static char progress_text[256];

static LRESULT CALLBACK progress_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT r;
        GetClientRect(w, &r);
        FillRect(dc, &r, (HBRUSH)(COLOR_WINDOW + 1));
        InflateRect(&r, -16, -14);
        SetBkMode(dc, TRANSPARENT);
        SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        DrawTextA(dc, progress_text, -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK);
        EndPaint(w, &ps);
        return 0;
    }
    if (m == WM_CLOSE) {
        if (MessageBoxW(w, L"Stop preparing the game files? The game will not start; the next start continues where this one stopped.",
                        L"Jagged Alliance", MB_YESNO | MB_ICONQUESTION) == IDYES) ExitProcess(1);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

void HostProgressText(const char *text)
{
    strncpy_s(progress_text, sizeof progress_text, text, _TRUNCATE);
    if (!progress_window) return;
    InvalidateRect(progress_window, NULL, TRUE);
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
}

void HostProgressOpen(void)
{
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = progress_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_WAIT);
    wc.lpszClassName = "JaggedAlliancePrepare";
    RegisterClassA(&wc);
    /* Windows enlarges this plain window on scaled displays; the game's own is drawn in real pixels. */
    SetThreadDpi set_dpi = (SetThreadDpi)user32("SetThreadDpiAwarenessContext");
    HANDLE before = set_dpi ? set_dpi((HANDLE)(intptr_t)-1) : NULL;   /* DPI_AWARENESS_CONTEXT_UNAWARE */
    RECT r = { 0, 0, 460, 96 };
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    int w = r.right - r.left, h = r.bottom - r.top;
    progress_window = CreateWindowA(wc.lpszClassName, "Jagged Alliance", WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                    (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h,
                                    NULL, NULL, wc.hInstance, NULL);
    if (before) set_dpi(before);
}

void HostProgressClose(void)
{
    if (progress_window) DestroyWindow(progress_window);
    progress_window = NULL;
}

/* ---- sound output: winmm, four blocks in flight, filled by a worker thread -------------------- */

enum { BLOCK_COUNT = 4, MAX_BLOCK = 4096 };

static HANDLE signal_event, audio_thread;
static HWAVEOUT device;
static WAVEHDR headers[BLOCK_COUNT];
static short blocks[BLOCK_COUNT][MAX_BLOCK * 2];
static unsigned int block_frames;
static void (*render_block)(short *out, unsigned int frames);
static unsigned int output_rate;
static volatile LONG stopping;
enum { RetryMs = 1000, StallMs = 2000, MaxCatchUp = 20 };

static void device_close(void)
{
    if (!device) return;
    waveOutReset(device);
    for (unsigned int i = 0; i < BLOCK_COUNT; ++i)
        if (headers[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(device, &headers[i], sizeof(headers[i]));
    waveOutClose(device);
    device = NULL;
    ZeroMemory(headers, sizeof(headers));
}

static MMRESULT device_open(void)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, output_rate, output_rate * 4, 4, 16, 0 };
    MMRESULT result = waveOutOpen(&device, WAVE_MAPPER, &format, (DWORD_PTR)signal_event, 0, CALLBACK_EVENT);
    if (result != MMSYSERR_NOERROR) {
        device = NULL;
        return result;
    }
    for (unsigned int i = 0; i < BLOCK_COUNT; ++i) {
        headers[i].lpData = (char *)blocks[i];
        headers[i].dwBufferLength = block_frames * 4;
        result = waveOutPrepareHeader(device, &headers[i], sizeof(headers[i]));
        if (result != MMSYSERR_NOERROR) {
            device_close();
            return result;
        }
    }
    return MMSYSERR_NOERROR;
}

/* Feeds the device. Without one (none at the start, or it was unplugged) the blocks are mixed and
 * dropped at the same pace, so that speech and effects still end, and the default device is tried
 * again every second. */
static DWORD WINAPI audio_worker(void *context)
{
    (void)context;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    unsigned int starvations = 0;
    int started = 0;
    ULONGLONG moved = GetTickCount64(), retry = moved + RetryMs, silent_since = moved, silent_blocks = 0;
    while (!InterlockedCompareExchange(&stopping, 0, 0)) {
        ULONGLONG now = GetTickCount64();
        if (!device) {
            if (now >= retry) {
                if (waveOutGetNumDevs() && device_open() == MMSYSERR_NOERROR) {
                    fprintf(stderr, "Native audio output opened again\n");
                    started = 0;
                    moved = now;
                    continue;
                }
                retry = now + RetryMs;
            }
            ULONGLONG due = (now - silent_since) * output_rate / 1000 / block_frames;
            if (due > silent_blocks + MaxCatchUp) silent_blocks = due - MaxCatchUp;   /* the computer slept */
            for (; silent_blocks < due; ++silent_blocks) render_block(blocks[0], block_frames);
            WaitForSingleObject(signal_event, 12);
            continue;
        }
        MMRESULT failure = MMSYSERR_NOERROR;
        unsigned int queued = 0;
        for (unsigned int i = 0; i < BLOCK_COUNT; ++i)
            if (headers[i].dwFlags & WHDR_INQUEUE) ++queued;
        if (started && !queued && ++starvations <= 10)
            fprintf(stderr, "Native audio output queue ran empty (%u)\n", starvations);
        for (unsigned int i = 0; i < BLOCK_COUNT; ++i) {
            WAVEHDR *header = &headers[i];
            if (header->dwFlags & WHDR_INQUEUE) continue;
            render_block(blocks[i], block_frames);
            MMRESULT result = waveOutWrite(device, header, sizeof(*header));
            if (result != MMSYSERR_NOERROR) {
                failure = result;
                break;
            }
            moved = now;
        }
        if (failure != MMSYSERR_NOERROR || now - moved > StallMs) {
            fprintf(stderr, "Native audio output lost (%u), looking for a device\n", failure);
            device_close();
            retry = silent_since = now;
            silent_blocks = 0;
            continue;
        }
        started = 1;
        WaitForSingleObject(signal_event, 12);
    }
    return 0;
}

int HostAudioOpen(unsigned int rate, unsigned int frames, void (*render)(short *out, unsigned int frames))
{
    if (frames > MAX_BLOCK) return 0;
    block_frames = frames;
    output_rate = rate;
    render_block = render;
    InterlockedExchange(&stopping, 0);
    signal_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!signal_event) return 0;
    MMRESULT result = device_open();
    audio_thread = CreateThread(NULL, 0, audio_worker, NULL, 0, NULL);
    if (!audio_thread) { HostAudioClose(); return 0; }
    if (result == MMSYSERR_NOERROR) fprintf(stderr, "Native Windows audio output opened at %u Hz\n", rate);
    else fprintf(stderr, "Native audio device unavailable (%u), waiting for one\n", result);
    return 1;
}

void HostAudioClose(void)
{
    if (audio_thread) {
        InterlockedExchange(&stopping, 1);
        SetEvent(signal_event);
        WaitForSingleObject(audio_thread, INFINITE);
        CloseHandle(audio_thread);
        audio_thread = NULL;
    }
    device_close();
    if (signal_event) CloseHandle(signal_event);
    signal_event = NULL;
}

struct HostThread {
    HANDLE handle;
    int (*work)(void *);
    void *context;
};

static unsigned __stdcall run_host_thread(void *arg)
{
    HostThread *thread = arg;
    return (unsigned)thread->work(thread->context);
}

HostThread *HostThreadStart(int (*work)(void *), void *context)
{
    HostThread *thread = malloc(sizeof *thread);
    if (!thread) return NULL;
    thread->work = work;
    thread->context = context;
    thread->handle = (HANDLE)_beginthreadex(NULL, 0, run_host_thread, thread, 0, NULL);
    if (!thread->handle) { free(thread); return NULL; }
    return thread;
}

void HostThreadJoin(HostThread *thread)
{
    if (!thread) return;
    WaitForSingleObject(thread->handle, INFINITE);
    CloseHandle(thread->handle);
    free(thread);
}

struct HostMutex { CRITICAL_SECTION section; };

HostMutex *HostMutexCreate(void)
{
    HostMutex *mutex = calloc(1, sizeof *mutex);
    if (mutex) InitializeCriticalSection(&mutex->section);
    return mutex;
}

void HostMutexLock(HostMutex *mutex) { if (mutex) EnterCriticalSection(&mutex->section); }
void HostMutexUnlock(HostMutex *mutex) { if (mutex) LeaveCriticalSection(&mutex->section); }

void HostMutexDestroy(HostMutex *mutex)
{
    if (!mutex) return;
    DeleteCriticalSection(&mutex->section);
    free(mutex);
}


/* The game moved the pointer (int 33h function 4): move the Windows pointer there too, so the next
   mouse event does not bring back the old place. Only while the window has the focus and the
   pointer is over its client area. */
void HostDisplayWarpPointer(int client_x, int client_y)
{
    if (!display || GetForegroundWindow() != display || !IsWindowVisible(display)) return;
    RECT client;
    POINT now, target = { client_x, client_y };
    if (!GetClientRect(display, &client) || !GetCursorPos(&now) || !ScreenToClient(display, &now)) return;
    if (!PtInRect(&client, now) || !PtInRect(&client, target)) return;
    if (ClientToScreen(display, &target)) SetCursorPos(target.x, target.y);
}
