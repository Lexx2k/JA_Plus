/* Enemy AI taken from Deadly Games (patch-ai.ps1, once also patch-ai2.ps1, see
 * docs\deadly-games-enemy-ai.md): the switch, the hooks with the rules and the transplanted
 * routines, their work data and the decision log.  Every hook tests guest_ai_enhanced and lets
 * the original instructions run when it is 0; it is always 1 now (2026-11-30: the Deadly Games
 * AI is the only enemy AI, the former "enhancedAi" setting is ignored).  Also the game settings
 * file and the bullets
 * (patch-bullets.ps1: speed, drawing for the zoomed-out map and the tracer, test log).
 *
 * Settings: settings.json in the data folder (HostModsDataDir(): %JA_DATA_DIR% or
 * <exe folder>\data), then ja-settings.json in JA_WRITE_ROOT if it exists, whose keys override:
 *     { "aiLog": true }         one line per decision on stderr (also: environment JA_AI_LOG=1;
 *                               JA_AI_LOG=2 is a test aid that also makes every decision with
 *                               an enemy in sight compare attack and cover, which Deadly Games
 *                               does only after an attack that did damage)
 *     { "aiMortarItem": 153 }   override the standard mortar item 141 for tests
 *     { "bulletSpeedPercent": 150 }  speed of gun shots in percent of the original
 *                               (100 = original, 25..400; default 150)
 *
 * HostModsApply() calls HostModsLoadSettings().
 */
#include "host-bullets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-hook-util.h"
#include "host-sys.h"
#include <time.h>
#include <math.h>

const char *HostModsDataDir(void); /* host-mods-data.c */
const char *HostSettingsDir(void); /* host-mods-window.c: the folder of settings.json, next to the exe */

unsigned char guest_ai_enhanced = 1;   /* always 1, see the top comment */

/* Item number of the mortar; 0 or 255 = the game has none.  While it has none, an enemy with
 * an opponent in sight may radio for help whenever the other conditions hold; with a mortar,
 * only while a team mate holding it has no opponent in sight (Deadly Games: "a mortar man
 * waits for a spotter"). */
unsigned char guest_ai_mortar_item = 141;

/* Bullet speed (patch-bullets.ps1): steps of a gun-shot batch = original steps * percent / 100,
 * the remainder carried per soldier.  Work data per soldier number ([soldier+0x17a]). */
int guest_bullet_speed_pct = 150;
unsigned char guest_bul_gun[256];  /* the projectile in flight is a gun's bullet */
int guest_bul_acc[256];            /* carried remainder, percent steps */
int guest_bul_limit[256];          /* steps of the current batch */
unsigned char guest_bul_trace;     /* test aid: environment JA_BULLET_TRACE=1 */

/* Work data of the cover evaluation (patch-ai2.ps1). */
int guest_ai2_opp[40 * 6];        /* per counted opponent: soldier, believed tile, threat,
                                     full action points, knowledge weight, range */
unsigned char guest_ai2_hit[64];  /* per soldier slot: his last attack did damage */
unsigned char guest_ai2_turned;   /* the last executed AI action was a turn */
int guest_ai2_percent;            /* "% better" of the tile ai2_cover returned */
int guest_ai2_dbg[4];
unsigned char guest_ai2_trace;    /* 1 = log decisions, 2 = log and always compare (test) */

/* Called from the guest code (cdecl, all registers saved by the caller). */
void guest_ai2_log(int slot, int morale, int ap, int attack, int chance, int searched,
                   int cover, int percent, int offense, int defense, int choice)
{
    const char *what = choice == 0 ? "neither" : choice == 5 ? "COVER" : "ATTACK";
    fprintf(stderr, "AI2 black: man %d morale %d ap %d | attack %d chance %d | cover searched %d tile %d better %d%% | offense %d defense %d | choice %d %s\n",
            slot, morale, ap, attack, chance, searched, cover == 0xc41 ? -1 : cover, percent,
            offense, defense, choice, what);
}

void guest_ai2_log_cover(int slot, int alert, int morale, int radius, int opponents, int current,
                         int best, int best_tile, int result, int percent)
{
    fprintf(stderr, "AI2 cover: man %d alert %d morale %d radius %d opponents %d | value here %d best %d at %d | better %d%% | result %d\n",
            slot, alert, morale, radius, opponents, current, best,
            best_tile == 0xc41 ? -1 : best_tile, percent, result == 0xc41 ? -1 : result);
}

/* Bullets drawn by the map redraws (patch-bullets2/3/4.ps1).  The game draws a gun's bullet at the
 * map's scale; in addition the guest draws the bullet's picture twice at (32,32) into these two
 * 64x64 buffers, the first cleared to 0x00, the second to 0xff (a pixel the picture drew is equal
 * in both), and HostBulletRecord notes those pixels with their place in the logical view (the
 * picture position (px,py) minus the view's place in the picture, 32,28), together with the
 * redraw's scroll position and the frame's map area.  One list per map redraw, two lists so that
 * the one of the last complete redraw stays intact while the next redraw fills the other.
 * host-zoom.c uses them for the one-pixel minimum zoomed out (HostBulletPixels) and for the
 * tracer (HostBulletTracer).  The guest calls this only for a bullet it shows, so a redraw without
 * a call means the bullet was hidden (first steps, trees, structures) or has landed. */
unsigned char guest_bul_scratch[2][64 * 64];

int host_bul_dump; /* "bulletLog": 2 = also save the window picture of the first presents after each shot */
int host_bul_presents, host_bul_ticks; /* window presents and host ticks since the last shot */
int host_bul_counts[4];            /* since the last shot: redraws that showed a bullet, window paints with the dot, with the tracer zoomed out, with the tracer at 1x */
int guest_bul_tracer = 0;          /* settings.json "bulletTracer": 1 = tracer behind gun bullets */
int guest_bul_tracer_length = 12;  /* "bulletTracerLength": map pixels, 2..64 */

enum { BulletPixelsMax = 256, BulletHistory = 48 };
static struct BulletList {
    unsigned int redraw;
    int count;
    HostBulletView view;
    HostBulletPixel pixel[BulletPixelsMax];
} bullet_lists[2];

/* Per soldier: the places (map pixels, the picture's anchor) the bullet was drawn at during the
 * current unbroken run of redraws that showed it, with the redraw each place was first seen. */
static struct BulletPath {
    unsigned int last_seen;
    int count;
    int x[BulletHistory], y[BulletHistory];
    unsigned int seen[BulletHistory];
} bullet_paths[256];

void HostBulletRecord(int px, int py, unsigned int redraw, int soldier, int scroll_x, int scroll_y,
                      int left, int top, int columns, int rows)
{
    ++host_bul_counts[0];
    struct BulletList *list = &bullet_lists[redraw & 1];
    if (list->redraw != redraw || list->count < 0) {
        list->redraw = redraw;
        list->count = 0;
    }
    list->view.scroll_x = scroll_x;
    list->view.scroll_y = scroll_y;
    list->view.left = left;
    list->view.top = top;
    list->view.width = columns * 16;
    list->view.height = rows * 14;
    soldier &= 255;
    const unsigned char *a = guest_bul_scratch[0], *b = guest_bul_scratch[1];
    for (int i = 0; i < 64 * 64 && list->count < BulletPixelsMax; ++i) {
        if (a[i] != b[i]) continue;
        HostBulletPixel *p = &list->pixel[list->count++];
        p->x = px - 32 + (i % 64 - 32);
        p->y = py - 28 + (i / 64 - 32);
        p->colour = a[i];
        p->soldier = (unsigned char)soldier;
    }

    /* The path: a redraw without this bullet in between (hidden, or a new flight) starts it again. */
    struct BulletPath *path = &bullet_paths[soldier];
    int x = px - 32 + scroll_x, y = py - 28 + scroll_y;
    if (path->count && (redraw < path->last_seen || redraw - path->last_seen > 1)) path->count = 0;
    if (!path->count || path->x[path->count - 1] != x || path->y[path->count - 1] != y) {
        if (path->count == BulletHistory) {
            memmove(path->x, path->x + 1, sizeof path->x[0] * (BulletHistory - 1));
            memmove(path->y, path->y + 1, sizeof path->y[0] * (BulletHistory - 1));
            memmove(path->seen, path->seen + 1, sizeof path->seen[0] * (BulletHistory - 1));
            --path->count;
        }
        path->x[path->count] = x;
        path->y[path->count] = y;
        path->seen[path->count] = redraw;
        ++path->count;
    }
    path->last_seen = redraw;
}

/* Bullet pixels drawn by the map redraw whose number is `redraw` (guest_zoom_info[0] while that
 * redraw ran, i.e. one less than after its snapshot); 0 when it drew none. */
int HostBulletPixels(unsigned int redraw, const HostBulletPixel **pixels, HostBulletView *view)
{
    const struct BulletList *list = &bullet_lists[redraw & 1];
    if (list->redraw != redraw || list->count <= 0) return 0;
    *pixels = list->pixel;
    if (view) *view = list->view;
    return list->count;
}

/* Tracer of `soldier`'s bullet as redraw `redraw` showed it: the offset (map pixels) from the
 * bullet's place back to the end of the tracer, along the path it was shown on in that redraw and
 * the ones just before; at most guest_bul_tracer_length long, never back past a redraw that did not
 * show it. 0 when the tracer is off or there is nothing behind the bullet yet. */
int HostBulletTracer(unsigned int redraw, int soldier, double *dx, double *dy)
{
    if (!guest_bul_tracer) return 0;
    const struct BulletPath *path = &bullet_paths[soldier & 255];
    int k = path->count - 1;
    while (k >= 0 && path->seen[k] > redraw) --k; /* places the next redraw added already */
    if (k <= 0) return 0;
    double hx = path->x[k], hy = path->y[k], left = guest_bul_tracer_length;
    double tx = hx, ty = hy;
    for (int i = k - 1; i >= 0 && left > 0; --i) {
        double ex = path->x[i] - tx, ey = path->y[i] - ty, d = sqrt(ex * ex + ey * ey);
        if (d <= left) {
            tx = path->x[i];
            ty = path->y[i];
            left -= d;
        } else {
            tx += ex * left / d;
            ty += ey * left / d;
            left = 0;
        }
    }
    *dx = tx - hx;
    *dy = ty - hy;
    return *dx != 0 || *dy != 0;
}

/* Test aid (patch-bullets.ps1, JA_BULLET_TRACE=1): kind 0 shot starts, 1 batch, 2 hit,
 * 3 stopped by a wall; ms = the game's millisecond counter (loc_92EFC). */
void HostBulletTrace(int kind, int soldier, int ms, int x, int y, int steps)
{
    static const char *names[] = { "shot", "batch", "hit", "wall" };
    fprintf(stderr, "Bullet: %s soldier %d ms %d at %d,%d steps %d real %ld%s\n",
            kind >= 0 && kind < 4 ? names[kind] : "?", soldier, ms, x, y, steps, (long)clock(),
            kind == 0 ? (guest_bul_gun[soldier & 255] ? " (bullet)" : " (not scaled)") : "");
    if (kind != 1) {
        fprintf(stderr, "Bullet: so far shown by %d map redraws; window paints with dot %d, tracer zoomed %d, tracer 1x %d\n",
                host_bul_counts[0], host_bul_counts[1], host_bul_counts[2], host_bul_counts[3]);
        fprintf(stderr, "Bullet: host ticks %d, window presents %d since the shot\n", host_bul_ticks, host_bul_presents);
        if (kind == 0) { memset(host_bul_counts, 0, sizeof host_bul_counts); host_bul_presents = host_bul_ticks = 0; }
    }
}

/* ---- the bullet hooks (patch-bullets.ps1) ----------------------------------------------------
 *
 * Each site is one HOST_HOOK line in the listing; HookBulletBatch gives its decision back in ZF to
 * the "jz loc_580C2" after it. The step loop of loc_57BB8 compares with guest_bul_limit[soldier]
 * directly (an operand of the listing). */

GUEST_LABEL(loc_92EFC);    /* the game's millisecond counter */
GUEST_LABEL(loc_1698C);    /* draws a picture (eax) at map position edx, ebx into the map picture */
GUEST_LABEL(loc_A92BC);    /* the pictures' drawing routines (dword per picture) */
GUEST_LABEL(loc_229CB8);   /* the frame's map area: left, top, columns, rows */
GUEST_LABEL(loc_229CC4);
GUEST_LABEL(loc_229CC8);
GUEST_LABEL(loc_229CD0);
GUEST_LABEL(loc_229CBC);   /* the view's columns and rows in map pixels */
GUEST_LABEL(loc_229CC0);
GUEST_LABEL(loc_229CF8);   /* the scroll position */
GUEST_LABEL(loc_229CFC);

extern unsigned char guest_items[];
extern unsigned char guest_wx[];      /* host-mods-weapons.c: 16 bytes per item, +5 "fires" */
extern uint32_t guest_zoom_info[];    /* host-zoom.c: [0] counts the map redraws */

/* Test aid (JA_BULLET_TRACE, "bulletLog"): kind 0 shot, 1 batch, 2 hit, 3 wall; soldier in esi. */
static void bul_trace(const HookRegs *r, int kind)
{
    if (!guest_bul_trace) return;
    unsigned int soldier = G8(r->esi + 0x17a);
    HostBulletTrace(kind, (int)soldier, (int)G32(GL(loc_92EFC)), G16(r->esi + 0xe4), G16(r->esi + 0xe6),
                    guest_bul_limit[soldier]);
}

/* The shot starts (loc_58DE4, esi = the soldier); gun: the gun branch (a bullet unless the weapon is
 * the grenade launcher or the mortar), else the throw branch. Keeps every register. */
static void bul_shot(HookRegs *r, int gun)
{
    unsigned int soldier = G8(r->esi + 0x17a);
    guest_bul_acc[soldier] = 0;
    guest_bul_gun[soldier] = gun ? guest_wx[16u * G8(r->esi + 0x1f5) + 5] == 0 : 0;
    guest_bul_limit[soldier] = G8(r->esi + 0x1cb);
    bul_trace(r, 0);
}

/* Gun branch, after the steps per batch were set from the weapon record. */
void HookBulletShot(HookRegs *r)
{
    HOOK_COUNT();
    bul_shot(r, 1);
}

/* Throw branch, after the steps per batch were set (2, the mortar 4). */
void HookBulletThrow(HookRegs *r)
{
    HOOK_COUNT();
    bul_shot(r, 0);
}

/* The step routine (loc_57BB8): a batch is due; guest_bul_limit[soldier] = the steps of this batch.
 * ZF = 1 when a bullet's batch makes no step (percent below 100): jz loc_580C2 returns at once. */
void HookBulletBatch(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int soldier = G8(r->esi + 0x17a);
    uint32_t steps = G8(r->esi + 0x1cb);
    int none = 0;
    if (!guest_bul_gun[soldier]) {
        guest_bul_limit[soldier] = (int)steps;
    } else {
        if (!steps) steps = 1;
        uint32_t value = steps * (uint32_t)guest_bullet_speed_pct + (uint32_t)guest_bul_acc[soldier];
        guest_bul_acc[soldier] = (int)(value % 100);
        value /= 100;
        if (value > 255) value = 255;
        guest_bul_limit[soldier] = (int)value;
        none = value == 0;
    }
    bul_trace(r, 1);
    hook_set_flag(r, HOOK_ZF, none);
}

/* Test aid: the flight ends with a hit (before loc_5713C) or at a wall (before loc_57B34). */
void HookBulletHit(HookRegs *r)
{
    HOOK_COUNT();
    bul_trace(r, 2);
}

void HookBulletWall(HookRegs *r)
{
    HOOK_COUNT();
    bul_trace(r, 3);
}

/* The two projectile loops of the map redraw (loc_17548) draw a projectile: eax = picture,
 * edx = map x, ebx = map y, esi = soldier, in place of "call loc_1698C". The game draws it as
 * always; for a gun's bullet the picture is then drawn once more into the two scratch buffers and
 * handed to HostBulletRecord, when its place lies in the view. */
void HookBulletDraw(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    if (!guest_bul_gun[G8(r->esi + 0x17a)]) {
        /* as the tail jump to loc_1698C: the caller gets the registers it returns with */
        host_guest_call(&g, GL(loc_1698C), 0, NULL);
        hook_take_regs(r, &g);
        return;
    }
    /* pushad, call loc_1698C ... popad: the caller keeps its registers */
    host_guest_call(&g, GL(loc_1698C), 0, NULL);
    int32_t x = (int32_t)(r->edx - G32(GL(loc_229CF8)) + 0x20);
    int32_t y = (int32_t)(r->ebx - G32(GL(loc_229CFC)) + 0x1c);
    if (x <= 0x10 || y <= 0xe || x >= (int32_t)(G32(GL(loc_229CBC)) + 0x20) || y >= (int32_t)(G32(GL(loc_229CC0)) + 0x1c))
        return;
    uint32_t draw = G32(GL(loc_A92BC) + r->eax * 4);
    memset(guest_bul_scratch[0], 0, sizeof guest_bul_scratch[0]);
    memset(guest_bul_scratch[1], 0xff, sizeof guest_bul_scratch[1]);
    /* the registers the drawing routine got from the former assembly */
    g.eax = 0xffffffffu;
    g.ecx = 0;
    g.edx = (uint32_t)x;
    g.esi = draw;
    g.edi = guest_addr(guest_bul_scratch[0] + 32 * 64 + 32);
    g.ebx = 64;
    host_guest_call(&g, draw, 0, NULL);
    g.esi = draw;
    g.edi = guest_addr(guest_bul_scratch[1] + 32 * 64 + 32);
    g.ebx = 64;
    host_guest_call(&g, draw, 0, NULL);
    HostBulletRecord(x, y, guest_zoom_info[0], G8(r->esi + 0x17a), (int)G32(GL(loc_229CF8)), (int)G32(GL(loc_229CFC)),
                     (int)G32(GL(loc_229CB8)), (int)G32(GL(loc_229CC4)), (int)G32(GL(loc_229CC8)),
                     (int)G32(GL(loc_229CD0)));
}

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

/* Value text of "key" in a flat JSON object, or NULL. */
static const char *setting(const char *text, const char *key)
{
    const char *p = strstr(text, key);
    if (!p) return NULL;
    p = skip_space(p + strlen(key));
    if (*p != ':') return NULL;
    return skip_space(p + 1);
}

/* Reads one settings file; keys it has override what is set.  Returns 1 if the file was read. */
static char settings_read[1100];

static int read_settings(const char *folder, const char *name)
{
    char path[512];
    if (!folder || !*folder || host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", folder, name) < 0)
        return 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    static char text[4096];
    size_t length = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[length] = '\0';
    const char *p = setting(text, "\"aiLog\"");
    if (p && strncmp(p, "true", 4) == 0 && !guest_ai2_trace) guest_ai2_trace = 1;
    p = setting(text, "\"aiMortarItem\"");
    if (p && *p >= '0' && *p <= '9') {
        int item = atoi(p);
        if (item >= 0 && item <= 255) guest_ai_mortar_item = (unsigned char)item;
    }
    p = setting(text, "\"bulletTracer\"");
    if (p && *p >= '0' && *p <= '9') guest_bul_tracer = atoi(p) != 0;
    else if (p && strncmp(p, "true", 4) == 0) guest_bul_tracer = 1;
    else if (p && strncmp(p, "false", 5) == 0) guest_bul_tracer = 0;
    p = setting(text, "\"bulletLog\"");
    if (p && (*p == '1' || *p == '2')) guest_bul_trace = 1;
    if (p && *p == '2') host_bul_dump = 1;
    p = setting(text, "\"bulletTracerLength\"");
    if (p && *p >= '0' && *p <= '9') {
        int tracer_length = atoi(p);
        guest_bul_tracer_length = tracer_length < 2 ? 2 : tracer_length > 64 ? 64 : tracer_length;
    }
    p = setting(text, "\"bulletSpeedPercent\"");
    if (p && *p >= '0' && *p <= '9') {
        int percent = atoi(p);
        guest_bullet_speed_pct = percent < 25 ? 25 : percent > 400 ? 400 : percent;
    }
    if (settings_read[0]) host_strcat(settings_read, sizeof settings_read, " + ");
    host_strcat(settings_read, sizeof settings_read, path);
    return 1;
}

void HostModsLoadSettings(void)
{
    const char *log = getenv("JA_AI_LOG");
    const char *trace = getenv("JA_BULLET_TRACE");
    if (log && *log && *log != '0') guest_ai2_trace = (unsigned char)(*log == '2' ? 2 : 1);
    if (trace && *trace && *trace != '0') guest_bul_trace = 1;
    settings_read[0] = '\0';
    read_settings(HostSettingsDir(), "settings.json");
    read_settings(getenv("JA_WRITE_ROOT"), "ja-settings.json");
    fprintf(stderr, "Settings read: %s\n", settings_read[0] ? settings_read : "none (no settings.json next to the exe), defaults used");
    fprintf(stderr, "Enhanced enemy AI: %s; bullet speed %d %%; bullet tracer %s (%d map pixels)\n",
            guest_ai_enhanced ? "on" : "off", guest_bullet_speed_pct, guest_bul_tracer ? "on" : "off",
            guest_bul_tracer_length);
}

/* ---- the AI hooks (patch-ai.ps1) ------------------------------------------------------------
 *
 * Each site in the listing is one HOST_HOOK line. A decision goes back in the flags: ZF = 1 takes
 * the first jump after the hook line, CF = 1 the second (named at each hook); with neither the
 * listing goes on with the original instructions after them. The routines the patch transplanted
 * from Deadly Games (ai2_* below, once assembly) are translated line by line: a HookRegs block
 * stands for the registers of the former assembly, so that every game routine they call gets the
 * registers it got, and the registers a hook hands back are the ones the assembly left (also those
 * it did not mean to change, such as edx after ai2_cover). Where the assembly had a timer
 * checkpoint (ACTION_ lines: the virtual clock and the game's timer advance there), the C code
 * passes one too (ai_checkpoint). */

GUEST_LABEL(loc_100958);   /* soldier pointers, dword per slot */
GUEST_LABEL(loc_10D860);   /* public knowledge, byte per opponent slot */
GUEST_LABEL(loc_92DC0);    /* the enemy team's noise knowledge */
GUEST_LABEL(loc_95C60);    /* cover search radius by difficulty (every second byte) */
GUEST_LABEL(loc_22A0CC);   /* the difficulty */
GUEST_LABEL(loc_95DE7);    /* knowledge table: + personal + 8 * public */
GUEST_LABEL(loc_10E190);   /* last-seen tiles of the mercs and guards, 16 bytes per slot */
GUEST_LABEL(loc_10DA90);   /* last-seen tiles of the enemies, 0x50 bytes per enemy */
GUEST_LABEL(loc_100A18);   /* the map tiles, 8 bytes each: terrain, object, +3, +5 gas bit 0x80 */
GUEST_LABEL(loc_100A19);
GUEST_LABEL(loc_100A1B);
GUEST_LABEL(loc_100A1D);
GUEST_LABEL(loc_108158);   /* kind of each object */
GUEST_LABEL(loc_53538);    /* routines */
GUEST_LABEL(loc_713D0);
GUEST_LABEL(loc_70FD0);
GUEST_LABEL(loc_6F314);
GUEST_LABEL(loc_6F8DC);
GUEST_LABEL(loc_56210);
GUEST_LABEL(loc_1FD28);
GUEST_LABEL(loc_15A24);
GUEST_LABEL(loc_15E50);
GUEST_LABEL(loc_15E6C);
GUEST_LABEL(loc_47010);
GUEST_LABEL(loc_46FF4);
GUEST_LABEL(loc_23A10);
GUEST_LABEL(loc_72578);
GUEST_LABEL(loc_1D32C);
GUEST_LABEL(loc_580CC);

/* D12 knowledge weights for knowledge -3..4 (the listing reads them in place of loc_6D1A0). */
unsigned char guest_ai_weights[8] = { 40, 60, 80, 25, 100, 90, 75, 60 };
/* D14 attitude 0..5: change of the cover search radius. */
static const signed char ai_attitude_radius[6] = { 1, -2, -2, 2, 2, -1 };
/* orders 0..4: how far from the home tile the cover may be (DG loc_97F98). */
static const unsigned char ai_orders_radius[5] = { 1, 5, 15, 99, 99 };

#define AI_SOLDIER(slot) G32(GL(loc_100958) + 4u * (uint32_t)(slot))
#define AI_SP(r) HOOK_ESP(r)                       /* the game's esp at the hook line */
GUEST_LABEL(loc_17F90);    /* request a soldier animation */
GUEST_LABEL(loc_23A34);    /* soldier is in water */
GUEST_LABEL(loc_56310);    /* action-point cost of the attack */
GUEST_LABEL(loc_56630);    /* gun hit chance */

extern unsigned char guest_crouch_fire;
enum { AiCrouch = 15, AiCrouchCost = 2, AiCrouchAnimation = 6 };

/* Only a nonpositive radius before the AP cap cancels the search. At Red or Black
 * alert, the AP cap can leave a zero radius and the caller still enters the search. */
static int ai_cover_radius(uint32_t soldier, int base, int ap, uint32_t *radius)
{
    unsigned attitude = G8(soldier + 0x1d3);
    int limit = base;
    if (attitude < 6) limit += ai_attitude_radius[attitude];
    int wisdom_limit = GS8(soldier + 0x18d) / 10;
    if (wisdom_limit < limit) limit = wisdom_limit;
    *radius = (uint32_t)limit;
    if (limit <= 0) return 0;
    if (GS8(soldier + 0xbb) >= 2 && ap / 2 < limit) *radius = (uint32_t)(ap / 2);
    return 1;
}

static unsigned int ai_stance(uint32_t soldier)
{
    return G16(soldier + 0x1e8 + G8(soldier + 0x1f3) * 2);
}

static int ai_can_crouch(const HookRegs *r, uint32_t soldier)
{
    if (!guest_ai_enhanced || G8(soldier + 0x17a) < 40 || GS8(soldier + 0x1a5) < AiCrouchCost ||
        ai_stance(soldier) != 4 || G8(soldier + 0x188)) return 0;
    unsigned int tile = G16(soldier + 0x114);
    if (tile >= 3136 || (G8(GL(loc_100A1D) + tile * 8) & 0x80)) return 0;
    HookRegs g = *r;
    g.eax = soldier;
    host_guest_call(&g, GL(loc_23A34), 0, NULL);
    return !(g.eax & 0xff);
}

static unsigned int ai_attack_stance(const HookRegs *r, unsigned int shot)
{
    if (shot != 11 || !guest_crouch_fire || !ai_can_crouch(r, r->ebp)) return shot;
    HookRegs g = *r;
    g.eax = r->ebp;
    g.edx = G16(r->ebp + 0x132);
    g.ebx = 1;
    host_guest_call(&g, GL(loc_56310), 0, NULL);
    unsigned int cost = g.eax & 0xff;
    unsigned int aim = G8(r->ebp + 0x1fd);
    if (!cost || cost + aim + AiCrouchCost > (unsigned int)GS8(r->ebp + 0x1a5)) return shot;
    G16(r->ebp + 0x132) = 0xc41;
    return AiCrouch;
}

void HookAiCrouchIdle(HookRegs *r)
{
    HOOK_COUNT();
    if (ai_can_crouch(r, r->esi)) r->eax = AiCrouch;
}

void HookAiCrouchTired(HookRegs *r)
{
    HOOK_COUNT();
    int crouch = G8(r->esi + 0x18a) < 50 && ai_can_crouch(r, r->esi);
    if (crouch) {
        G16(r->esi + 0x132) = 0xc41;
        r->eax = AiCrouch;
    }
    hook_set_flag(r, HOOK_CF, crouch);
}

/* DG loc_961C0 keeps action 15 active when the two-AP crouch starts successfully. */
void HookAiCrouchExecute(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t soldier = r->ecx;
    int crouch = G8(soldier + 0x1d1) == AiCrouch;
    hook_set_flag(r, HOOK_CF, crouch);
    if (!crouch) return;
    r->eax = 0;
    if (ai_can_crouch(r, soldier)) {
        HookRegs g = *r;
        g.eax = soldier;
        g.edx = AiCrouchAnimation;
        g.ebx = 1;
        g.ecx = 0;
        host_guest_call(&g, GL(loc_17F90), 0, NULL);
        if (ai_stance(soldier) == AiCrouchAnimation) {
            guest_ai2_turned = 1;
            r->eax = 1;
            return;
        }
    }
    G8(soldier + 0x1d1) = 0;
}

/* The scheduler has already checked animation readiness. Release the crouch
 * on this pass so the AI can choose its next action. */
void HookAiCrouchComplete(HookRegs *r)
{
    uint32_t soldier = r->ebx;
    int crouch = G8(soldier + 0x1d1) == AiCrouch;
    hook_set_flag(r, HOOK_CF, crouch);
    if (!crouch) return;

    G8(soldier + 0x1d1) = 0;
    G8(soldier + 0x1d6) = 0;
    guest_ai2_turned = 0;
}
#define SI(v) ((int32_t)(v))

static uint32_t sar32(uint32_t v, unsigned n)
{
    return (v & 0x80000000u) ? ~(~v >> n) : v >> n;
}

static uint32_t sx8(uint32_t v) { return (uint32_t)(int32_t)(int8_t)(uint8_t)v; }
static uint32_t sx16(uint32_t v) { return (uint32_t)(int32_t)(int16_t)(uint16_t)v; }

/* cdq (or sar edx, 0x1f), idiv d: eax = quotient, edx = remainder. */
static void ai_idiv(HookRegs *g, uint32_t d)
{
    int32_t a = (int32_t)g->eax, b = (int32_t)d;
    g->eax = (uint32_t)(a / b);
    g->edx = (uint32_t)(a % b);
}

static void ai_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

static void ai_checkpoint(HookRegs *g)
{
    host_guest_checkpoint(g);
}


/* The decision: 0 the original instructions, 1 the first jump (ZF), 2 the second (CF). */
static void ai_way(HookRegs *r, int way)
{
    hook_set_flag(r, HOOK_ZF, way == 1);
    hook_set_flag(r, HOOK_CF, way == 2);
}

/* in use, in the sector and alive */
static int ai_present(uint32_t man)
{
    return G8(man + 0x182) && G8(man + 0x138) && G8(man + 0x183);
}

/* ---- DG loc_99570 (ai2_badtile): eax = soldier, edx = tile. eax = 1 when he cannot fight from
 * that tile: deep water, or gas without a mask for a computer-run man (slot 8 and up). Keeps ebx,
 * ecx. */
static void ai2_badtile(HookRegs *g)
{
    uint32_t sv_ebx = g->ebx, sv_ecx = g->ecx;
    g->ecx = g->eax;
    g->ebx = g->edx;
    g->edx = (g->edx & ~0xffu) | G8(GL(loc_100A19) + g->ebx * 8);
    g->eax = G8(GL(loc_100A18) + g->ebx * 8);
    ai_call(g, GL(loc_23A10));
    int yes;
    if (g->eax & 0xff) yes = 1;
    else if (G8(g->ecx + 0x17a) < 8) yes = 0;
    else if (!(G8(GL(loc_100A1D) + g->ebx * 8) & 0x80)) yes = 0;
    else yes = G8(g->ecx + 0x24) != 0x28;
    g->eax = (uint32_t)yes;
    g->ecx = sv_ecx;
    g->ebx = sv_ebx;
}

/* ---- DG loc_2EBD8 with mode 0 (ai2_passable): loc_23538 without the "somebody stands there"
 * test. eax = tile; eax = 1 walkable, 0 not, -1 / -2 special objects. Keeps the other
 * registers. */
static void ai2_passable(HookRegs *g)
{
    uint32_t tile = g->eax;
    uint32_t al = G8(GL(loc_100A19) + tile * 8);
    uint32_t kind = G8(GL(loc_108158) + al);
    enum { One, M1, M2, Ed } to;
    if (SI(kind) <= 5) to = One;
    else if (al < 0x45) {
        if (al < 0x3d) to = al == 0x3b ? One : Ed;
        else if (al <= 0x3e) to = M2;
        else if (al < 0x41) to = Ed;
        else if (al == 0x41) to = One;
        else to = al == 0x43 ? M1 : Ed;
    } else if (al == 0x45) to = M1;
    else if (al < 0x60) {
        if (al < 0x5a) to = Ed;
        else if (al == 0x5a) to = One;
        else if (al < 0x5c) to = Ed;
        else to = al <= 0x5d ? M2 : Ed;
    } else if (al == 0x60) to = One;
    else if (al < 0x62) to = Ed;
    else if (al == 0x62) to = M1;
    else to = al == 0x64 ? M1 : Ed;
    if (to == Ed && G8(GL(loc_100A1B) + tile * 8) == 0x73) to = One;
    g->eax = to == One ? 1u : to == M1 ? 0xffffffffu : to == M2 ? 0xfffffffeu : 0u;
}

/* ---- eax = range between two tiles (eax, edx), as loc_1FD28 measures it. Keeps ebx, ecx, esi,
 * edi. */
static void ai2_range(HookRegs *g)
{
    uint32_t sv_ebx = g->ebx, sv_ecx = g->ecx, sv_esi = g->esi, sv_edi = g->edi;
    g->esi = g->eax;
    g->edi = g->edx;
    /* loc_15E50 / loc_15E6C are pure leaf routines with no timer checkpoints.
     * Keep the original range routine for its scaling, square root and rounding. */
    int32_t from = (int32_t)g->esi, to = (int32_t)g->edi;
    g->eax = (uint32_t)((from % 56) * 16 + 5);
    g->edx = (uint32_t)((from / 56) * 14 + 5);
    g->ebx = (uint32_t)((to % 56) * 16 + 5);
    g->ecx = (uint32_t)((to / 56) * 14 + 5);
    ai_call(g, GL(loc_1FD28));
    g->eax = sx16(g->eax);
    g->edi = sv_edi;
    g->esi = sv_esi;
    g->ecx = sv_ecx;
    g->ebx = sv_ebx;
}

/* ---- DG loc_995E4 (ai2_percent): eax = value now, edx = best value, ebx / ecx = their sums of
 * maxima; eax = "% better" or 0xc41. */
static void ai2_percent(HookRegs *g)
{
    g->edx -= g->eax;
    if (SI(g->edx) <= 0) { g->eax = 0xc41; return; }
    g->ecx += g->ebx;
    if (SI(g->ecx) <= 0) { g->eax = 0xc41; return; }
    g->eax = g->edx * 0x64;
    ai_idiv(g, g->ecx);
}

/* ---- DG loc_99638 (ai2_sidestep): eax = opponent, edx = tile he would fire at. eax = his best
 * line of fire (0..100) from the walkable tiles next to him. Leaves his position changed: the
 * caller (ai2_coverval) has saved it and puts it back. Keeps ebx, ecx, esi, edi, ebp. */
static void ai2_sidestep(HookRegs *g)
{
    HOOK_COUNT();   /* coverage only (not a hook) */
    uint32_t sv_ebx = g->ebx, sv_ecx = g->ecx, sv_esi = g->esi, sv_edi = g->edi;
    uint32_t target, tile, terr, pass, north, south, best, dir;
    g->esi = g->eax;
    target = g->edx;
    g->eax = sx16(G16(g->esi + 0x114));
    tile = g->eax;
    g->ecx = G8(GL(loc_100A19) + g->eax * 8);
    terr = g->ecx;
    ai2_passable(g);
    pass = g->eax;
    best = 0;
    g->eax = 1;
    ai_call(g, GL(loc_47010));
    g->edx = g->eax;
    g->eax = tile;
    ai_call(g, GL(loc_46FF4));
    north = g->eax;
    g->eax = 5;
    ai_call(g, GL(loc_47010));
    g->edx = g->eax;
    g->eax = tile;
    ai_call(g, GL(loc_46FF4));
    south = g->eax;
    dir = 1;
    for (;;) {
        g->eax = dir;
        ai_call(g, GL(loc_47010));
        g->edx = g->eax;
        g->eax = tile;
        ai_call(g, GL(loc_46FF4));
        g->edi = g->eax;
        if (g->edi == tile) goto next;
        g->eax = g->edi;
        ai2_passable(g);
        if (SI(g->eax) <= 0) goto next;
        g->eax = g->esi;
        g->edx = g->edi;
        ai2_badtile(g);
        if (g->eax) goto next;
        /* straight steps are tested themselves, diagonal ones by the tile north or south (DG
         * loc_99618) */
        g->eax = dir;
        g->edx = g->edi;
        if (!(g->eax & 1)) {
            g->edx = north;
            if (g->eax != 2 && g->eax != 8) g->edx = south;
        }
        /* DG loc_4E690 with ebx = 0: refused when he stands in an object of kind 0x37..0x82 that
         * can be walked and the step leads to a tile not after his own */
        if (SI(pass) >= 0 && SI(terr) >= 0x37 && SI(terr) < 0x83 && SI(g->edx) <= SI(tile)) goto next;
        G16(g->esi + 0x114) = (uint16_t)g->edi;
        g->eax = g->edi;
        ai_call(g, GL(loc_15E50));
        G16(g->esi + 0x116) = (uint16_t)g->eax;
        g->eax = g->edi;
        ai_call(g, GL(loc_15E6C));
        G16(g->esi + 0x118) = (uint16_t)g->eax;
        g->eax = g->esi;
        g->edx = target;
        g->ebx = 1;
        ai_call(g, GL(loc_580CC));
        g->eax &= 0xff;
        if (SI(g->eax) <= SI(best)) goto next;
        best = g->eax;
        if (SI(g->eax) >= 0x64) break;
    next:
        ++dir;
        ai_checkpoint(g);
        if (SI(dir) > 8) break;
    }
    g->eax = best;
    g->edi = sv_edi;
    g->esi = sv_esi;
    g->ecx = sv_ecx;
    g->ebx = sv_ebx;
}

/* ---- DG loc_997A4 (ai2_coverval): value of one tile against one opponent. eax = the man,
 * edx = the tile he would stand on, ebx = his threat value, ecx = action points he would have
 * left there; idx = the opponent's index in guest_ai2_opp, range = from that tile to the
 * opponent, morale, pmax = the running sum of maxima. Returns mine - theirs (scaled); adds
 * max(mine, theirs) to the sum. Keeps ebx, esi, edi, ebp. */
static void ai2_coverval(HookRegs *g, uint32_t idx, uint32_t range, uint32_t morale, int32_t *pmax)
{
    HOOK_COUNT();   /* coverage only (not a hook) */
    uint32_t sv_ebx = g->ebx, sv_esi = g->esi, sv_edi = g->edi;
    uint32_t mytile, mythreat, myap, rec, opptile, smt, smx = 0, smy = 0, sot, sox = 0, soy = 0, their;
    g->edi = g->eax;
    mytile = g->edx;
    mythreat = g->ebx;
    myap = g->ecx;
    g->eax = idx * 0x18 + guest_addr(guest_ai2_opp);
    rec = g->eax;
    g->esi = G32(g->eax);
    g->eax = G32(g->eax + 4);
    opptile = g->eax;
    smt = 0xc41;
    sot = 0xc41;
    /* put the man on the tile */
    g->eax = sx16(G16(g->edi + 0x114));
    if (g->eax != mytile) {
        smt = g->eax;
        g->eax = sx16(G16(g->edi + 0x116));
        smx = g->eax;
        g->eax = sx16(G16(g->edi + 0x118));
        smy = g->eax;
        g->eax = mytile;
        G16(g->edi + 0x114) = (uint16_t)g->eax;
        ai_call(g, GL(loc_15E50));
        G16(g->edi + 0x116) = (uint16_t)g->eax;
        g->eax = mytile;
        ai_call(g, GL(loc_15E6C));
        G16(g->edi + 0x118) = (uint16_t)g->eax;
    }
    /* put the opponent where he is believed to be */
    g->eax = sx16(G16(g->esi + 0x114));
    if (g->eax != opptile) {
        sot = g->eax;
        g->eax = sx16(G16(g->esi + 0x116));
        sox = g->eax;
        g->eax = sx16(G16(g->esi + 0x118));
        soy = g->eax;
        g->eax = opptile;
        G16(g->esi + 0x114) = (uint16_t)g->eax;
        ai_call(g, GL(loc_15E50));
        G16(g->esi + 0x116) = (uint16_t)g->eax;
        g->eax = opptile;
        ai_call(g, GL(loc_15E6C));
        G16(g->esi + 0x118) = (uint16_t)g->eax;
    }
    /* his line of fire at me */
    g->eax = g->esi;
    g->edx = opptile;
    ai2_badtile(g);
    g->ebx = 0;
    if (!g->eax) {
        g->eax = g->esi;
        g->edx = mytile;
        g->ebx = 1;
        ai_call(g, GL(loc_580CC));
        g->ebx = g->eax & 0xff;
    }
    their = g->ebx;
    if (SI(g->ebx) < 0x64) {
        if (sot == 0xc41) {
            g->eax = sx16(G16(g->esi + 0x114));
            sot = g->eax;
            g->eax = sx16(G16(g->esi + 0x116));
            sox = g->eax;
            g->eax = sx16(G16(g->esi + 0x118));
            soy = g->eax;
        }
        /* and after one step aside: counted two thirds when better */
        g->eax = g->esi;
        g->edx = mytile;
        ai2_sidestep(g);
        if (SI(g->eax) > SI(g->ebx)) {
            g->eax = g->eax + g->eax + g->ebx;
            g->ecx = 3;
            ai_idiv(g, g->ecx);
            their = g->eax;
        }
    }
    /* my line of fire at him; under 5 counts as none */
    g->eax = g->edi;
    g->edx = mytile;
    ai2_badtile(g);
    g->ecx = 0;
    if (!g->eax) {
        g->eax = g->edi;
        g->edx = opptile;
        g->ebx = 1;
        ai_call(g, GL(loc_580CC));
        g->ecx = g->eax & 0xff;
        if (SI(g->ecx) < 5) g->ecx = 0;
    }
    /* both back where they stand */
    if (smt != 0xc41) {
        g->eax = smt;
        G16(g->edi + 0x114) = (uint16_t)g->eax;
        g->eax = smx;
        G16(g->edi + 0x116) = (uint16_t)g->eax;
        g->eax = smy;
        G16(g->edi + 0x118) = (uint16_t)g->eax;
    }
    if (sot != 0xc41) {
        g->eax = sot;
        G16(g->esi + 0x114) = (uint16_t)g->eax;
        g->eax = sox;
        G16(g->esi + 0x116) = (uint16_t)g->eax;
        g->eax = soy;
        G16(g->esi + 0x118) = (uint16_t)g->eax;
    }
    /* ebx = mine = my line of fire x my threat x action points left
     * ecx = theirs = his line of fire x his threat x his full action points */
    g->ebx = g->ecx;
    g->ebx *= mythreat;
    g->ebx *= myap;
    g->eax = rec;
    g->ecx = their;
    g->ecx *= G32(g->eax + 8);
    g->ecx *= G32(g->eax + 0xc);
    /* each side divided by the number of opponents it has in sight */
    g->esi = sx8(G8(g->esi + 0x1d5));
    if (SI(g->esi) > 1) {
        g->eax = g->ecx;
        ai_idiv(g, g->esi);
        g->ecx = g->eax;
    }
    g->esi = sx8(G8(g->edi + 0x1d5));
    if (SI(g->esi) > 1) {
        g->eax = g->ebx;
        ai_idiv(g, g->esi);
        g->ebx = g->eax;
    }
    /* with fewer than 2 action points left there mine loses (range / 15 + 20) percent */
    if (SI(g->ebx) > 0 && SI(myap) < 2) {
        g->eax = range;
        g->esi = 0xf;
        ai_idiv(g, g->esi);
        g->eax += 0x14;
        g->eax *= g->ebx;
        g->esi = 0x64;
        ai_idiv(g, g->esi);
        g->ebx -= g->eax;
    }
    /* range preference: (morale - 1) x (range now - range there) / 2 percent; above 0 favours
     * mine, below 0 favours theirs */
    g->edi = 0x64;
    g->edx = morale - 1;
    if (g->edx) {
        g->eax = rec;
        g->eax = G32(g->eax + 0x14);
        g->eax -= range;
        if (g->eax) {
            g->edx *= g->eax;
            g->eax = g->edx;
            g->edx = sar32(g->edx, 0x1f);
            g->eax -= g->edx;
            g->eax = sar32(g->eax, 1);
            if (g->eax) {
                if (SI(g->eax) > 0) {
                    g->esi = g->eax + 0x64;
                    g->eax = g->ebx;
                    g->eax *= g->esi;
                    ai_idiv(g, g->edi);
                    g->ebx = g->eax;
                    g->eax = g->ecx;
                    g->eax *= g->edi;
                    ai_idiv(g, g->esi);
                    g->ecx = g->eax;
                } else {
                    g->esi = 0x64;
                    g->esi -= g->eax;
                    g->eax = g->ebx;
                    g->eax *= g->edi;
                    ai_idiv(g, g->esi);
                    g->ebx = g->eax;
                    g->eax = g->ecx;
                    g->eax *= g->esi;
                    ai_idiv(g, g->edi);
                    g->ecx = g->eax;
                }
            }
        }
    }
    /* weight: knowledge of the opponent, fading with range up to 300 */
    g->eax = 0x12c;
    g->eax -= range;
    g->edx = rec;
    g->eax *= G32(g->edx + 0x10);
    g->esi = 0x12c;
    ai_idiv(g, g->esi);
    g->esi = g->eax;
    g->eax = SI(g->ebx) > SI(g->ecx) ? g->ebx : g->ecx;
    ai_idiv(g, g->edi);
    g->eax *= g->esi;
    ai_idiv(g, g->edi);
    *pmax += (int32_t)g->eax;
    g->eax = g->ebx;
    g->eax -= g->ecx;
    ai_idiv(g, g->edi);
    g->eax *= g->esi;
    ai_idiv(g, g->edi);
    g->edi = sv_edi;
    g->esi = sv_esi;
    g->ebx = sv_ebx;
}

/* ---- DG loc_99B7C (ai2_cover): eax = the man, edx = morale (0..4). eax = the tile that is at
 * least 5 % better than where he stands, or 0xc41; the percentage is left in guest_ai2_percent.
 * Keeps ebx, ecx, esi, edi, ebp. */
static void ai2_cover(HookRegs *g)
{
    HOOK_COUNT();   /* coverage only (not a hook) */
    static const uint32_t no_args[3] = { 0, 0, 0 };
    uint32_t sv_ebx = g->ebx, sv_ecx = g->ecx, sv_esi = g->esi, sv_edi = g->edi;
    uint32_t morale, best, first, last, tbl, radius, maxr, threat, count, cur, bestval, bestmax = 0;
    uint32_t left, right, up, down, allowed, anchor = 0, adist, x, y, tile, cost, val, mytile, ap;
    uint32_t weight, opptile, range;
    int32_t curmax, valmax;
    g->edi = g->eax;
    g->edx &= 0xff;
    morale = g->edx;
    best = 0xc41;
    count = 0;
    radius = 0;
    cur = 0;
    bestval = 0;
    guest_ai2_percent = 0;
    g->eax = sx16(G16(g->edi + 0x114));
    mytile = g->eax;
    g->eax = sx8(G8(g->edi + 0x1a5));
    ap = g->eax;
    /* opponents and what this man knows of them, by slot as loc_70850 does */
    g->eax = G8(g->edi + 0x17a);
    if (SI(g->eax) >= 0x28) {
        first = 0;
        last = 0x10;
        g->eax -= 0x28;
        g->eax *= 0x50;
        g->eax += GL(loc_10DA90);
    } else {
        first = 0x28;
        last = 0x30;
        g->eax <<= 4;
        g->eax += GL(loc_10E190);
    }
    tbl = g->eax;
    int base_radius = G8(GL(loc_95C60) + G8(GL(loc_22A0CC)) * 2);
    if (!ai_cover_radius(g->edi, base_radius, SI(ap), &radius)) {
        /* The guest division leaves its signed remainder in edx on this early return. */
        g->edx = (uint32_t)(GS8(g->edi + 0x18d) % 10);
        goto fail;
    }
    g->ecx = 10; /* original divisor, still in ecx at the threat call below */
    g->eax = radius * 0xf + 0x12c;
    maxr = g->eax;
    g->eax = g->edi;
    g->edx = 0xc41;
    g->ebx = 0;
    ai_call(g, GL(loc_6F8DC));
    threat = g->eax;
    /* collect the opponents worth counting */
    g->ebx = first;
    do {
        g->esi = AI_SOLDIER(g->ebx);
        if (!G8(g->esi + 0x182) || !G8(g->esi + 0x138) || GS8(g->esi + 0x183) < 0xf) continue;
        /* Personal knowledge starts at the first opposing slot. Public
         * knowledge is indexed by the opponent's absolute slot. */
        uint32_t personal_index = g->ebx - first;
        g->ecx = sx8(G8(g->edi + 0x13a + personal_index));
        g->edx = sx8(G8(g->ebx + GL(loc_10D860)));
        if (!g->ecx && !g->edx) continue;
        if (G8(g->ecx + g->edx * 8 + GL(loc_95DE7)) != 0 || g->ecx == g->edx) {
            g->eax = personal_index;     /* he knows it himself */
            g->eax += g->eax;
            g->eax += tbl;
            g->eax = sx16(G16(g->eax));
            g->ecx = G8(g->ecx + guest_addr(guest_ai_weights) + 3);
        } else {
            g->eax = sx16(G16(g->esi + 0x108));   /* the publicly known position */
            g->ecx = G8(g->edx + guest_addr(guest_ai_weights) + 3);
        }
        opptile = g->eax;
        weight = g->ecx;
        /* a believed position outside the map cannot be evaluated */
        if (SI(g->eax) < 0 || SI(g->eax) >= 0xc40) continue;
        g->edx = g->eax;
        g->eax = mytile;
        ai2_range(g);
        range = g->eax;
        if (SI(g->eax) > SI(maxr)) continue;
        uint32_t pushed_ebx = g->ebx;
        g->eax = g->esi;
        g->edx = mytile;
        g->ebx = 0;
        ai_call(g, GL(loc_6F8DC));
        g->ebx = pushed_ebx;
        if (g->eax == 0xfffffc19u) continue;
        g->ecx = count * 0x18 + guest_addr(guest_ai2_opp);
        G32(g->ecx) = g->esi;
        G32(g->ecx + 8) = g->eax;
        g->eax = opptile;
        G32(g->ecx + 4) = g->eax;
        g->eax = weight;
        G32(g->ecx + 0x10) = g->eax;
        g->eax = range;
        G32(g->ecx + 0x14) = g->eax;
        g->eax = g->esi;
        ai_call(g, GL(loc_56210));
        g->eax &= 0xff;
        G32(g->ecx + 0xc) = g->eax;
        ++count;
    } while (SI(++g->ebx) < SI(last));
    if (!count) goto fail;
    /* value of the tile he stands on */
    curmax = 0;
    g->esi = 0;
    do {
        g->eax = g->esi * 0x18;
        g->eax = G32(g->eax + guest_addr(guest_ai2_opp) + 0x14);
        if (SI(g->eax) > 0x12c) continue;
        uint32_t opp_range = g->eax;
        g->eax = g->edi;
        g->edx = mytile;
        g->ebx = threat;
        g->ecx = ap;
        ai2_coverval(g, g->esi, opp_range, morale, &curmax);
        cur += g->eax;
    } while (SI(++g->esi) < SI(count));
    /* the square to search, cut at the map edges (56 x 56 tiles) */
    g->eax = mytile;
    g->ecx = 0x38;
    ai_idiv(g, g->ecx);
    g->ebx = radius;
    g->ecx = g->edx;
    if (SI(g->ecx) > SI(g->ebx)) g->ecx = g->ebx;
    left = g->ecx;
    g->ecx = 0x37;
    g->ecx -= g->edx;
    if (SI(g->ecx) > SI(g->ebx)) g->ecx = g->ebx;
    right = g->ecx;
    g->ecx = g->eax;
    if (SI(g->ecx) > SI(g->ebx)) g->ecx = g->ebx;
    up = g->ecx;
    g->ecx = 0x37;
    g->ecx -= g->eax;
    if (SI(g->ecx) > SI(g->ebx)) g->ecx = g->ebx;
    down = g->ecx;
    /* orders: how far from the home tile he may be (DG loc_97F98) */
    g->eax = G8(g->edi + 0x1d4);
    g->ecx = 0;
    if (g->eax <= 4) g->ecx = ai_orders_radius[g->eax];
    allowed = g->ecx;
    adist = 0xffffffffu;
    if (G8(g->edi + 0xbb) != 3 && SI(g->ecx) < 0x63) {
        g->eax = sx16(G16(g->edi + 0x12e));
        if (g->eax != 0xc41) {
            anchor = g->eax;
            g->edx = mytile;
            ai_call(g, GL(loc_15A24));
            adist = g->eax;
        }
    }
    g->eax = cur;
    bestval = g->eax;
    g->eax = 0u - up;
    y = g->eax;
    for (;;) {
        g->eax = y;
        if (SI(g->eax) > SI(down)) break;
        g->eax = 0u - left;
        x = g->eax;
        for (;;) {
            g->eax = x;
            if (SI(g->eax) > SI(right)) break;
            g->eax = y * 0x38;
            g->eax += x;
            g->eax += mytile;
            tile = g->eax;
            if (adist != 0xffffffffu) {
                g->eax = anchor;
                g->edx = tile;
                ai_call(g, GL(loc_15A24));
                if (SI(g->eax) > SI(allowed) && SI(g->eax) >= SI(adist)) goto xnext;
            }
            g->eax = g->edi;
            g->edx = tile;
            ai_call(g, GL(loc_72578));
            if (!(g->eax & 0xff)) goto xnext;
            g->eax = g->edi;
            g->edx = tile;
            g->ecx = 0;
            g->ebx = 0;
            host_guest_call(g, GL(loc_1D32C), 3, no_args);
            g->eax = sx16(g->eax);
            if (!g->eax) goto xnext;
            cost = g->eax;
            if (GS8(g->edi + 0xbb) >= 2 && SI(g->eax) > SI(ap)) goto xnext;
            val = 0;
            valmax = 0;
            g->esi = 0;
            do {
                g->ebx = g->esi * 0x18;
                g->eax = G32(g->ebx + guest_addr(guest_ai2_opp) + 4);
                g->edx = tile;
                ai2_range(g);
                if (SI(g->eax) > 0x12c) continue;
                uint32_t opp_range = g->eax;
                g->eax = g->edi;
                g->edx = tile;
                g->ebx = threat;
                g->ecx = ap;
                g->ecx -= cost;
                ai2_coverval(g, g->esi, opp_range, morale, &valmax);
                val += g->eax;
            } while (SI(++g->esi) < SI(count));
            g->eax = val;
            if (SI(g->eax) <= SI(bestval)) goto xnext;
            bestval = g->eax;
            g->eax = tile;
            best = g->eax;
            g->eax = (uint32_t)valmax;
            bestmax = g->eax;
        xnext:
            ++x;
            ai_checkpoint(g);
        }
        ++y;
        ai_checkpoint(g);
    }
    if (best == 0xc41) goto fail;
    g->eax = cur;
    g->edx = bestval;
    g->ebx = (uint32_t)curmax;
    g->ecx = bestmax;
    ai2_percent(g);
    guest_ai2_percent = (int)g->eax;
    if (SI(g->eax) < 5) goto fail;
    g->esi = best;
    goto out;
fail:
    g->esi = 0xc41;
out:
    if (guest_ai2_trace)
        guest_ai2_log_cover(G8(g->edi + 0x17a), (int8_t)G8(g->edi + 0xbb), (int)morale, (int)radius, (int)count,
                            (int)cur, (int)bestval, (int)best, (int)g->esi, guest_ai2_percent);
    g->eax = g->esi;
    g->edi = sv_edi;
    g->esi = sv_esi;
    g->ecx = sv_ecx;
    g->ebx = sv_ebx;
}

/* ---- Black decision (DG loc_97B93..loc_97D4B, ai2_decide). eax = the man, edx = frame of
 * loc_6EB54. Returns the action in eax (attack 0xb/0xc/0xe with target set, 5 = take cover with
 * tile set, 0 = neither). Keeps ebx, ecx, esi, edi, ebp. */
static void ai2_decide(HookRegs *g)
{
    HOOK_COUNT();   /* coverage only (not a hook) */
    uint32_t sv_ebx = g->ebx, sv_ecx = g->ecx, sv_esi = g->esi, sv_edi = g->edi, sv_ebp = g->ebp;
    g->ebp = g->eax;
    g->edi = g->edx;
    /* DG loc_9785B: able to act but no attack possible: morale above 1 becomes 1 */
    if (GS8(g->ebp + 0x1a5) >= 2 && !G8(g->edi + 0x48) && !G8(g->edi + 0x30) && G8(g->edi + 0x3c) != 1 &&
        G8(g->edi + 0x40) > 1)
        G8(g->edi + 0x40) = 1;
    g->eax = G8(g->edi + 0x44);
    guest_ai2_dbg[0] = (int)g->eax;
    guest_ai2_dbg[1] = 0;
    g->esi = 0xc41;
    guest_ai2_percent = 0;
    /* DG loc_97B93: look for cover when able to move, not right after a turn, and either no
     * attack is possible or the last attack did damage (test aid: with guest_ai2_trace = 2 the
     * damage condition is skipped, so that every decision with an attack available runs the
     * comparison) */
    if (G8(g->edi + 0x4c) && !guest_ai2_turned) {
        int search = 1;
        if (G8(g->edi + 0x44) && guest_ai2_trace != 2) {
            g->eax = G8(g->ebp + 0x17a);
            search = G8(g->eax + guest_addr(guest_ai2_hit)) != 0;
        }
        if (search) {
            guest_ai2_dbg[1] = 1;
            g->edx = G8(g->edi + 0x40);
            g->eax = g->ebp;
            ai2_cover(g);
            g->esi = sx16(g->eax);
        }
    }
    g->ebx = 0;
    g->ecx = 0;
    /* DG loc_97BC9: with both an attack and a cover tile, offense against defense */
    if (G8(g->edi + 0x44) && g->esi != 0xc41) {
        g->ecx = (uint32_t)guest_ai2_percent;
        g->ebx = G8(g->edi + 0x1b);
        g->eax = G8(g->edi + 0x40);
        switch (g->eax) {   /* morale */
        case 4:
            g->eax = g->ebx;
            g->edx = sar32(g->eax, 0x1f);
            g->eax -= g->edx;
            g->eax = sar32(g->eax, 1);
            g->ebx += g->eax;
            break;
        case 3:
            g->eax = g->ebx;
            g->edx = sar32(g->eax, 0x1f);
            g->edx &= 3;
            g->eax += g->edx;
            g->eax = sar32(g->eax, 2);
            g->ebx += g->eax;
            break;
        case 1:
            g->eax = g->ecx;
            g->edx = sar32(g->eax, 0x1f);
            g->edx &= 3;
            g->eax += g->edx;
            g->eax = sar32(g->eax, 2);
            g->ecx += g->eax;
            break;
        case 0:
            g->eax = g->ecx;
            g->edx = sar32(g->eax, 0x1f);
            g->eax -= g->edx;
            g->eax = sar32(g->eax, 1);
            g->ecx += g->eax;
            break;
        default:
            break;
        }
        g->eax = sx8(G8(g->ebp + 0x18d));   /* wisdom */
        if (SI(g->eax) >= 0x50) g->ecx += 0xa;
        else if (SI(g->eax) < 0x32) g->ecx -= 0xa;
        g->eax = G8(g->ebp + 0x1d4);        /* orders */
        if (g->eax == 4) g->ebx += 0xa;
        else if (!g->eax) g->ecx += 0xa;
        g->eax = G8(g->ebp + 0x1d3);        /* attitude */
        if (g->eax <= 5) {
            if (g->eax == 0) g->ecx += 0x14;
            else if (g->eax <= 2) g->ecx -= 0xa;
            else if (g->eax <= 4) g->ecx += 0xa;
            else g->ebx += 0x14;
        }
        if (SI(g->ecx) > SI(g->ebx)) G8(g->edi + 0x44) = 0;
    }
    g->eax = G8(g->edi + 0x44);
    if (g->eax) {
        g->edx = G32(g->edi + 0x20);
        G16(g->ebp + 0x132) = (uint16_t)g->edx;
        g->edx = (g->edx & ~0xffu) | G8(g->edi + 0x1a);
        G8(g->ebp + 0x1fd) = (uint8_t)g->edx;
        g->edx = (g->edx & ~0xffu) | G8(g->edi + 0x19);
        G8(g->ebp + 0x1d8) = (uint8_t)g->edx;
    } else if (g->esi != 0xc41) {
        G16(g->ebp + 0x132) = (uint16_t)g->esi;
        G8(g->ebp + 0x1a8) = 0;
        g->eax = 5;
    }
    if (guest_ai2_trace)
        guest_ai2_log(G8(g->ebp + 0x17a), G8(g->edi + 0x40), (int8_t)G8(g->ebp + 0x1a5), guest_ai2_dbg[0],
                      G8(g->edi + 0x1b), guest_ai2_dbg[1], (int)g->esi, guest_ai2_percent, (int)g->ebx, (int)g->ecx,
                      (int)g->eax);
    g->ebp = sv_ebp;
    g->edi = sv_edi;
    g->esi = sv_esi;
    g->ecx = sv_ecx;
    g->ebx = sv_ebx;
}

/* The man in ebp runs (loc_70FD0); 1 when he found somewhere to go: eax = 8 (the action). */
static int ai_run(HookRegs *g)
{
    g->eax = g->ebp;
    ai_call(g, GL(loc_70FD0));
    G16(g->ebp + 0x132) = (uint16_t)g->eax;
    g->eax = sar32(G32(g->ebp + 0x130), 0x10);
    if (g->eax == 0xc41) return 0;
    g->eax = 8;
    G8(g->ebp + 0x1a8) = 0;
    return 1;
}

/* D10, loc_71590 best shot (DG loc_9AB4E..loc_9AB90): cl = this target's hit chance, ch = best so
 * far, ebx = attack value, ebp = target, edx = cl. A target with a lower hit chance may replace
 * the current best when its attack value is positive and not lower; not if its chance is under
 * half the best while that target has 15 life or more. ZF: jz loc_7179D (the new best); CF:
 * jc loc_717C7 (not). */
void HookAiShotTarget(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) { ai_way(r, 0); return; }
    uint32_t cl = r->ecx & 0xff, ch = (r->ecx >> 8) & 0xff;
    if (SI(r->ebx) <= 0 && cl <= ch) { ai_way(r, 2); return; }
    if (!ch) { ai_way(r, 1); return; }
    r->edx *= 0x64;
    r->esi = ch;
    r->eax = r->edx;
    r->edx = sar32(r->edx, 0x1f);
    ai_idiv(r, r->esi);
    r->eax -= 0x64;
    if (SI(r->eax) < -50 && GS8(r->ebp + 0x183) >= 0xf) { ai_way(r, 2); return; }
    if (SI(r->eax) >= 0x32) { ai_way(r, 1); return; }
    r->eax = HOOK_STACK(r, 2);
    ai_way(r, SI(r->ebx) < SI(G32(r->eax + 4)) ? 2 : 1);
}

static int ai_grenade_launcher(uint32_t soldier)
{
    unsigned slot = G8(soldier + 0x17a);
    return slot >= 40 && slot < 48 && guest_wx[16u * G8(soldier) + 5] == 1;
}

void HookEnemyLauncherCheck(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, ai_grenade_launcher(r->ebp));
}

/* The launcher's range is the gun's range, independent of the grenade type. */
void HookEnemyLauncherRange(HookRegs *r)
{
    int rejected = 0;
    if (ai_grenade_launcher(r->esi)) {
        unsigned item = G8(r->esi);
        HookRegs g = *r;
        rejected = r->edx >= 56u * 56u;
        if (!rejected) {
            g.eax = G16(r->esi + 0x114);
            ai2_range(&g);
            rejected = g.eax < guest_wx[item * 16u + 6] ||
                       g.eax > guest_items[item * 12u + 9] * 15u;
        }
    }
    hook_set_flag(r, HOOK_CF, rejected);
}

/* The target-specific AP cost was already computed by loc_56310. */
void HookEnemyLauncherAimCost(HookRegs *r)
{
    int launcher = ai_grenade_launcher(r->esi);
    if (launcher) {
        unsigned cost = G8(AI_SP(r) + 0x1a0);
        r->eax = cost ? cost : 1;
    }
    hook_set_flag(r, HOOK_ZF, launcher);
}

void HookEnemyLauncherAimChance(HookRegs *r)
{
    int launcher = ai_grenade_launcher(r->esi);
    if (launcher) {
        HookRegs g = *r;
        ai_call(&g, GL(loc_56630));
        r->eax = g.eax;
    }
    hook_set_flag(r, HOOK_ZF, launcher);
}

/* The blast loop reaches this hook only for a known opponent within the damage radius.
 * Deadly Games counts opponents with at least 15 health for its mortar-only check. */
void HookAiMortarBlastTarget(HookRegs *r)
{
    if (G8(r->edx + 0x183) >= 15) ++G8(AI_SP(r) + 0x165);
}

/* CF rejects this impact tile. ZF also marks mortar shots for unboosted aim later in the loop. */
void HookAiMortarBlastCheck(HookRegs *r)
{
    uint32_t soldier = r->esi;
    int mortar = guest_wx[16u * G8(soldier) + 5] == 2;
    hook_set_flag(r, HOOK_CF, mortar && G8(AI_SP(r) + 0x165) < 2 &&
                  G8(soldier + 0x183) > G8(soldier + 0x184) / 2);
    hook_set_flag(r, HOOK_ZF, mortar);
}

/* D11, loc_717F8 best throw (DG loc_9AE8B..loc_9AEC9): with fewer than 2 opponents in sight
 * ([esp+0x17c]) nothing is thrown unless own life is at most half of full life; esi = thrower,
 * the result record is already cleared. ZF: jz ai_d11_exit (no throw). */
void HookAiThrowCount(HookRegs *r)
{
    HOOK_COUNT();
    int exit = 0;
    if ((guest_ai_enhanced || ai_grenade_launcher(r->esi)) && G8(AI_SP(r) + 0x17c) < 2) {
        r->eax = sx8(G8(r->esi + 0x184));
        r->edx = sar32(r->eax, 0x1f);
        r->eax -= r->edx;
        r->eax = sar32(r->eax, 1);
        r->edx = sx8(G8(r->esi + 0x183));
        exit = SI(r->edx) > SI(r->eax);
    }
    hook_set_flag(r, HOOK_ZF, exit);
}

/* D3, loc_6EC40 in Black (DG loc_977E9): leaving water ([esp+0x48]) or gas ([esp+0x30]) comes
 * before the attack evaluation, when he can move ([esp+0x4c]); ebp = the man. ZF: jz loc_6F28F
 * with the action in eax (2 leave, 8 run); when he is stuck, morale [esp+0x40] becomes 0. */
void HookAiEscape(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t sp = AI_SP(r);
    if (!guest_ai_enhanced || (!G8(sp + 0x48) && !G8(sp + 0x30)) || !G8(sp + 0x4c)) {
        hook_set_flag(r, HOOK_ZF, 0);
        return;
    }
    HookRegs g = *r;
    g.eax = g.ebp;
    ai_call(&g, GL(loc_713D0));
    G16(g.ebp + 0x132) = (uint16_t)g.eax;
    g.eax = sar32(G32(g.ebp + 0x130), 0x10);
    int done = 1;
    if (g.eax != 0xc41) {
        g.eax = 2;
        G8(g.ebp + 0x1a8) = 0;
    } else if (!ai_run(&g)) {
        G8(sp + 0x40) = 0;
        done = 0;
    }
    hook_take_regs(r, &g);
    hook_set_flag(r, HOOK_ZF, done);
}

/* D3, loc_6F134 (DG loc_97D73): at morale 0 cover was tried first; he runs when none was found.
 * ZF: jz loc_6F28F with action 8 in eax. */
void HookAiNoCover(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t sp = AI_SP(r);
    if (!guest_ai_enhanced || !G8(sp + 0x4c) || G8(sp + 0x40)) {
        hook_set_flag(r, HOOK_ZF, 0);
        return;
    }
    HookRegs g = *r;
    int done = ai_run(&g);
    hook_take_regs(r, &g);
    hook_set_flag(r, HOOK_ZF, done);
}

/* D4 in Black: a gun in hand below condition 10 ([ebp+2]) is not considered for a shot. ZF:
 * jz loc_6ED62. */
void HookAiWornGun(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, guest_ai_enhanced && GS8(r->ebp + 2) < 0xa);
}

/* D6: the number of men of the enemy team (slots 0x28..0x2F) that are present (ai_d6_team). */
static uint32_t ai_d6_team(void)
{
    uint32_t count = 0;
    for (uint32_t slot = 0x28; slot < 0x30; ++slot)
        if (ai_present(AI_SOLDIER(slot))) ++count;
    return count;
}

/* D6: the count mode of loc_705F4 as in DG loc_99220 for the man (ai_d6_count): noise knowledge
 * above the team's, plus one per opponent he sees that the team does not. */
static uint32_t ai_d6_count(uint32_t man)
{
    uint8_t cl = 0, dl = G8(man + 0x1c0), dh = G8(GL(loc_92DC0));
    if (dl > dh) cl = (uint8_t)(dl - dh);
    for (uint32_t slot = 0; slot < 0x28; ++slot) {
        if (!ai_present(AI_SOLDIER(slot))) continue;
        if (G8(man + slot + 0x13a) != 1 || G8(slot + GL(loc_10D860)) == 1) continue;
        ++cl;
    }
    return cl;
}

/* D6: 1 when the radio call is allowed (ai2_mortar_gate). No mortar in the game
 * (guest_ai_mortar_item 0 or 255): always. Otherwise only while a team mate who holds the mortar
 * (hand or second hand) has no opponent in sight; this stands for DG's "mortar man waits for a
 * spotter" (loc_2D3F08). */
static uint32_t ai_mortar_gate(uint32_t man)
{
    uint32_t item = guest_ai_mortar_item;
    if (!item || item == 0xff) return 1;
    for (uint32_t slot = 0x28; slot < 0x30; ++slot) {
        uint32_t mate = AI_SOLDIER(slot);
        if (mate == man || !G8(mate + 0x182) || !G8(mate + 0x138) || GS8(mate + 0x183) <= 0 ||
            GS8(mate + 0x1d5) > 0)
            continue;
        if (G8(mate) == item || G8(mate + 0xc) == item) return 1;
    }
    return 0;
}

/* D6, loc_6F1F7 in Black (DG loc_97DB5): before turning to face, an enemy (ebp) with at least
 * 5 action points, more than one opponent in sight and a working radio ([ebp+0x1b2] below 0x9a)
 * radios with chance 25 x (opponents he sees that the team does not), while more than one of his
 * team are here and the mortar condition holds. ZF: jz loc_6F28F with action 7 in eax. */
void HookAiRadio(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t man = r->ebp;
    int radio = 0;
    if (!guest_ai_enhanced) goto done;
    r->eax = ai_mortar_gate(man);
    if (!r->eax) goto done;
    if (G8(man + 0x17a) < 0x28 || GS8(man + 0x1a5) < 5 || GS8(man + 0x1d5) <= 1 || G8(man + 0x1b2) >= 0x9a)
        goto done;
    r->eax = ai_d6_team();
    if (SI(r->eax) <= 1) goto done;
    r->eax = ai_d6_count(man);
    r->edx = r->eax * 0x19;
    if (!(r->edx & 0xffff)) goto done;
    {
        HookRegs g = *r;
        g.eax = 0x64;
        g.edx = sx16(g.edx);
        ai_call(&g, GL(loc_53538));
        hook_take_regs(r, &g);
    }
    if (SI(r->eax) >= SI(r->edx)) goto done;
    r->eax = 7;
    radio = 1;
done:
    hook_set_flag(r, HOOK_ZF, radio);
}

/* D12, loc_6F729 morale: bl = morale 0..4, [esp+0x1c] = the man; attitude 1 never falls to 0,
 * attitude 2 is always 1. */
void HookAiMoraleFloor(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) return;
    r->eax = HOOK_STACK(r, 7);
    r->eax = (r->eax & ~0xffu) | G8(r->eax + 0x1d3);
    uint32_t al = r->eax & 0xff;
    if (al == 2 || (!(r->ebx & 0xff) && al == 1)) r->ebx = (r->ebx & ~0xffu) | 1;
}

/* D14, loc_70850 cover search radius: bl = radius from the difficulty table (JA1's 3/5/7, the
 * same values as DG's levels 1 to 3), [esp+0x54] = the man. Attitude 0: +1, 1/2: -2, 3/4: +2,
 * 5: -1; at most wisdom/10; at most AP/2 when alert >= 2 (JA1: only when alert = 3). ZF:
 * jz loc_70B10 with the radius in ebx; CF: jc loc_70FC2, no search at 0 or less (edx =
 * [esp+0x80], no tile). */
void HookAiCoverRadius(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) { ai_way(r, 0); return; }
    uint32_t man = HOOK_STACK(r, 0x54 / 4);
    if (!ai_cover_radius(man, r->ebx & 0xff, GS8(man + 0x1a5), &r->ebx)) {
        r->edx = HOOK_STACK(r, 0x80 / 4);
        ai_way(r, 2);
        return;
    }
    ai_way(r, 1);
}

/* D1, loc_6F015 in Black: the attack-versus-cover decision (ai2_decide; frame of loc_6EB54 at
 * this point: [esp+0x18..0x21] best attack (+1 target, +2, +3 hit chance, +8 tile), [esp+0x30]
 * in gas, [esp+0x3c] can attack, [esp+0x40] morale, [esp+0x44] attack action (0 = none),
 * [esp+0x48] in water, [esp+0x4c] can move; ebp = the man); then DG loc_97D73: neither attack
 * nor cover, he runs when hopeless (morale 0) or unable to attack. ZF: jz loc_6F28F with the
 * action in eax; CF: jc loc_6F1F7. */
void HookAiBlack(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) { ai_way(r, 0); return; }
    uint32_t sp = AI_SP(r);
    HookRegs g = *r;
    g.eax = g.ebp;
    g.edx = sp;
    ai2_decide(&g);
    g.eax = ai_attack_stance(r, g.eax);
    int way;
    if (g.eax) way = 1;
    else if (!G8(sp + 0x4c)) way = 2;
    else if (G8(sp + 0x40) && G8(sp + 0x3c) == 1) way = 2;
    else way = ai_run(&g) ? 1 : 2;
    hook_take_regs(r, &g);
    ai_way(r, way);
}

/* Yellow (DG loc_96D62): morale from loc_6F314, then the cover finder ai2_cover in place of
 * loc_70850; esi = the man. ZF: jz ai2_yellow_done with the tile in eax. */
void HookAiYellow(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) { hook_set_flag(r, HOOK_ZF, 0); return; }
    HookRegs g = *r;
    g.eax = g.esi;
    ai_call(&g, GL(loc_6F314));
    g.edx = g.eax & 0xff;
    g.eax = g.esi;
    ai2_cover(&g);
    hook_take_regs(r, &g);
    hook_set_flag(r, HOOK_ZF, 1);
}

/* Red (DG loc_97493): no cover search right after a turn (CF: jc loc_6EA46); otherwise
 * ai2_cover with the morale in bl in place of loc_70850; esi = the man. ZF: jz ai2_red_done with
 * the tile in eax. */
void HookAiRed(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_ai_enhanced) { ai_way(r, 0); return; }
    if (guest_ai2_turned) { ai_way(r, 2); return; }
    HookRegs g = *r;
    g.edx = g.ebx & 0xff;
    g.eax = g.esi;
    ai2_cover(&g);
    hook_take_regs(r, &g);
    ai_way(r, 1);
}

/* DG loc_4A3FD: the attacker's "my last attack did damage" (guest_ai2_hit[slot], DG's soldier
 * byte 0x189) is set when his attack took something off the victim. Damage routine loc_392FC,
 * dl = attacker's slot (below 0x40), [esp+0x8] = damage dealt. */
void HookAiHit(HookRegs *r)
{
    HOOK_COUNT();
    if (HOOK_STACK(r, 2)) G8(guest_addr(guest_ai2_hit) + r->edx) = 1;
}

/* DG loc_95BAC (a man's turn begins, loc_10696, ebx = the man): his "last attack did damage" is
 * cleared before the alert update ... */
void HookAiTurnBegins(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = G8(r->ebx + 0x17a);
    G8(r->eax + guest_addr(guest_ai2_hit)) = 0;
}

/* ... and "the last action was a turn" (guest_ai2_turned, DG loc_11977C) after it, when he is on
 * alert 1 (eax). */
void HookAiTurnAlert(HookRegs *r)
{
    HOOK_COUNT();
    if (r->eax == 1) guest_ai2_turned = 0;
}

/* DG loc_95EFC (execute action, loc_6D904, ecx = eax = the man): both flags are cleared. */
void HookAiExecute(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = G8(r->ecx + 0x17a);
    G8(r->eax + guest_addr(guest_ai2_hit)) = 0;
    guest_ai2_turned = 0;
    r->eax = r->ecx;
}
