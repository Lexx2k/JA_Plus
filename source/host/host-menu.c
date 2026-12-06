#include "host-text.h"
/* The main menu's loose art: the sky and both label states, read from indexed PNG files and given
 * to the original menu when it starts (patch-loose-menu-art.ps1, patch-menu-lifecycle.ps1). While
 * the menu is up the window shows the frame as it is (host.c, the backends). */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <string.h>
#include "host-platform.h"
#include "host-menu.h"
#include "host-hook-util.h"

enum { VgaWidth = 320, VgaHeight = 200, SpriteWidth = 190, SpriteHeight = 132, SpriteStride = 0x17c };

extern unsigned char guest_menu_sprites[];
int HostSkipIntros(void); /* host-mods-window.c */
static unsigned char menu_sky[VgaWidth * VgaHeight];
static unsigned char menu_labels[SpriteWidth * SpriteHeight];
static int art_ready, menu_active;

#include "host-png.h"

/* an 8-bit indexed PNG of exactly this size */
static int load_indexed(const char *path, unsigned int width, unsigned int height, unsigned char *pixels)
{
    HostPngInfo info;
    return HostInterfacePngInfo(path, &info) && host_png_is_indexed8(&info) &&
           info.width == width && info.height == height &&
           HostInterfacePngDecode(path, HOST_PNG_INDEX8, pixels, (size_t)width * height, &info);
}

static int read_indexed_png(const char *folder, const char *name, unsigned int width, unsigned int height,
                            unsigned char *pixels)
{
    char path[HOST_PATH];
    int loaded = snprintf(path, sizeof path, "%s" HOST_SLASH_TEXT "%s", folder, name) < (int)sizeof path &&
                 load_indexed(path, width, height, pixels);
    if (loaded) fprintf(stderr, "Loaded indexed menu PNG %s (%u x %u)\n", path, width, height);
    else fprintf(stderr, "Could not read indexed menu PNG %s (%u x %u required)\n", path, width, height);
    return loaded;
}

void HostMenuLoad(const char *folder)
{
    if (!folder || !*folder) return;
    int sky = read_indexed_png(folder, "sky.png", VgaWidth, VgaHeight, menu_sky);
    int labels = read_indexed_png(folder, "labels.png", SpriteWidth, SpriteHeight, menu_labels);
    art_ready = sky && labels;
}

void HostMenuBegin(unsigned char *background)
{
    menu_active = 1;
    if (!art_ready) return;

    memcpy(background, menu_sky, sizeof menu_sky);
    // Feed the complete sheet to the original menu, which chooses the appropriate state.
    for (int y = 0; y < SpriteHeight; ++y)
        memcpy(guest_menu_sprites + y * SpriteStride, menu_labels + y * SpriteWidth, SpriteWidth);
    fprintf(stderr, "Applied loose menu sky and both label states\n");
}

void HostMenuHide(void)
{
    menu_active = 0;
}

int HostMenuVisible(void)
{
    return menu_active;
}

/* ---- hooks of patch-menu-lifecycle.ps1 and patch-loose-menu-art.ps1 (one HOST_HOOK line each) ---- */
GUEST_LABEL(loc_52908);   /* clears a rectangle of the frame (menu background) */
GUEST_LABEL(loc_EDA08);
GUEST_LABEL(loc_95678);   /* pointer to the frame */

/* The intro player checks this only in startup mode, after preparing the main archive. */
void HookMenuSkipIntros(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !HostSkipIntros());
}

/* Before the call of loc_5D0C8 in the menu's exit path: the rectangle at loc_EDA08 is cleared with the
 * game's own routine, then the loose art is let go. */
void HookMenuClear(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    uint32_t args[1] = { 0 };
    g.ecx = 0x100;
    g.ebx = 0x18;
    g.eax = GL(loc_EDA08);
    g.edx = 0;
    host_guest_call(&g, GL(loc_52908), 1, args);
    HostMenuHide();
}

/* After the other two calls of loc_52908 in the menu: the loose art is let go. */
void HookMenuHide(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostMenuHide();
}

/* Where the menu has stored its first background value (loc_229D18, before loc_4FEA5): the loose sky and
 * the label sheets go in (the frame is the pointer at loc_95678). */
void HookMenuArt(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostMenuBegin(guest_ptr(G32(GL(loc_95678))));
}
