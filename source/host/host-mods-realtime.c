/* Host part of patch-realtime.ps1: real time until contact.
 *
 * Setting "realTimeUntilContact" (1 = on, the default; 0 = the original game: turns from the moment
 * mercs and enemies are in the same sector), read from settings.json (HostSettingsDir: next to the
 * exe) and then from ja-settings.json in JA_WRITE_ROOT, whose value wins.  true / false work too.
 * "realTimeLog": 1 (or environment JA_RT_LOG=1) adds lines for every real-time round and every turn
 * boundary with each enemy's place and state (2: the mercs too); the lines for a change of mode are
 * always written.  All lines go to stderr and start with "RT" and the host's clock in ms.
 *
 * At the turn boundary, with no current sightings, green/yellow enemies
 * allow an immediate return to real time. Red/black enemies require
 * "realTimeQuietTurns" quiet rounds (default 2; 0 disables this timed exit).
 * HostRtWatch tracks sightings, attacks, damage and alarm events during the
 * round. Until the next such event, alert alone cannot restart turns after
 * an exit. The enemy alert bytes themselves are left to the native AI.
 * The quiet-round count restarts on load or sector change.
 *
 * Turns on request (patch-realtime3.ps1): the D key, which ends the player's turn in turn-based
 * mode and does nothing otherwise, starts turn-based mode when the sector holds enemies and the
 * game is in real time because of this feature (HostRtAsk; not in sector 1, not with the switch
 * off).  HostRtState then reports bit 4 ("asked for") once, the guest runs its ordinary start
 * steps and the player has the first turn. The same exit rules apply at
 * the next round boundary.
 *
 * The patch's hooks (Hook* at the end of this file, one HOST_HOOK line each in the listing) call:
 *   HostRtInit()                          once, at the first use: reads the setting
 *   HostRtState(soldiers, alarm, sector)  contact bits from the game's own knowledge state
 *   HostRtLog(kind, soldiers, first, viewer, target, bits)
 *   HostRtWatch(soldiers, alarm, sector, turns, flying)   every pass (patch-realtime2.ps1)
 *   HostRtAsk(sector, enemies)            the D key without turns (patch-realtime3.ps1)
 *   HostRtTurn(soldiers, alarm, sector)   at a turn boundary: 0 the turns go on, 1 real time
 *                                         because there is no contact, 2 because of quiet turns
 *
 * Soldier records: 0x200 bytes each, slot = index; 0-7 mercs, 8-15 sector guards, 16-39 other people
 * of the player's side, 40-47 enemies.  Fields used: +0x182 in use, +0x138 in the sector, +0x183
 * life (below 15 = down), +0x13A opponent list (a man of slots 0-39: one byte per enemy, index
 * slot - 40; an enemy: one byte per slot 0-39; 1 = sees him now, 2-4 = saw him that many turns ago,
 * negative = heard), +0xBB alert level of the AI (0 green, 1 yellow, 2 red, 3 black), +0x1C4 under
 * fire, +0x114 tile, +0x1A1 facing (1 north, clockwise to 8), +0x1A5 action points, +0x1D1 current
 * AI action, +0x1B0 turn finished.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"
#include <stdarg.h>
#include <time.h>

const char *HostSettingsDir(void); /* host-mods-window.c */

unsigned char guest_rt_enabled = 1;
static int rt_trace;
static int rt_quiet_limit = 2;  /* "realTimeQuietTurns" */
static int rt_quiet_turns;       /* quiet turn pairs in a row */
static int rt_quiet;             /* real time after disengaging: alert alone is no contact */
static int rt_asked;             /* the player asked for turns (D): passes left to honour it */
static int rt_event;             /* something happened since the last turn boundary */
static const char *rt_event_text = "";
static int rt_sector = -1, rt_turns, rt_alarm;
static unsigned rt_noise_heard;   /* enemy slots investigating noise first heard in real time */
static signed char rt_life[48];
static unsigned char rt_fire[48];

enum {
    RecordSize = 0x200, Mercs = 8, OurSeers = 16, Ours = 40, Enemies = 8,
    InUse = 0x182, InSector = 0x138, Life = 0x183, Opponents = 0x13a, Alert = 0xbb, UnderFire = 0x1c4,
    LastStepTile = 0xf4, Tile = 0x114, PositionX = 0x116, PositionY = 0x118,
    TargetX = 0x126, TargetY = 0x128, StepPending = 0x193,
    Facing = 0x1a1, Points = 0x1a5, Action = 0x1d1, Finished = 0x1b0,
    HeardNoise = 0x1c0, Suspicious = 1, HighAlert = 2
};

/* One log line, with the host's clock so that lines can be related to scripted input. */
static void say(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fprintf(stderr, "RT %7ld: ", (long)clock());
    vfprintf(stderr, format, arguments);
    va_end(arguments);
}

static void read_switch(const char *folder, const char *name)
{
    static const char *keys[] = { "\"realTimeUntilContact\"", "\"realTimeLog\"", "\"realTimeQuietTurns\"" };
    static char text[8192];
    char path[512];
    if (!folder || !*folder || host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", folder, name) < 0) return;
    FILE *file = fopen(path, "rb");
    if (!file) return;
    size_t length = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[length] = '\0';
    for (int k = 0; k < 3; ++k) {
        const char *p = strstr(text, keys[k]);
        if (!p) continue;
        p += strlen(keys[k]);
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (*p != ':') continue;
        ++p;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        int value;
        if (*p >= '0' && *p <= '9') value = atoi(p);
        else if (strncmp(p, "true", 4) == 0) value = 1;
        else if (strncmp(p, "false", 5) == 0) value = 0;
        else continue;
        if (k == 0) guest_rt_enabled = (unsigned char)(value != 0);
        else if (k == 1) rt_trace = value;
        else rt_quiet_limit = value < 0 ? 0 : value > 1000 ? 1000 : value;
    }
}

void HostRtInit(void)
{
    const char *trace = getenv("JA_RT_LOG");
    read_switch(HostSettingsDir(), "settings.json");
    read_switch(getenv("JA_WRITE_ROOT"), "ja-settings.json");
    if (trace && *trace && *trace != '0') rt_trace = atoi(trace) > 1 ? 2 : 1;
    say("real time until contact %s", guest_rt_enabled ? "on" : "off (original turn rule)");
    if (!guest_rt_enabled) fprintf(stderr, "\n");
    else if (rt_quiet_limit) fprintf(stderr, "; back to real time after %d quiet turns\n", rt_quiet_limit);
    else fprintf(stderr, "; no quiet turn limit\n");
}

static int present(const unsigned char *man)
{
    return man[InUse] && man[InSector] && man[Life];
}

static int has_heard_noise(const unsigned char *enemy)
{
    if (enemy[HeardNoise]) return 1;
    for (unsigned slot = 0; slot < Ours; ++slot)
        if ((signed char)enemy[Opponents + slot] < 0) return 1;
    return 0;
}

static int last_seer, last_seen, last_alerted;

/* Bit 0: someone of slots 0-15 who is on his feet sees a living enemy.  Bit 1: an enemy on his feet
 * sees someone of ours.  Bit 2: a living enemy is alerted (alert level not green, or under fire),
 * or the sector alarm has been raised while enemies live.  Bit 3: sector 1 (index 0), Santino's
 * base, whose escape sequence is counted in turns: there the original turn rule always applies.
 * No bit set = no contact: real time. */
static int contact_bits(const unsigned char *soldiers, int alarm, int sector, int *high_alert)
{
    int bits = 0, living = 0;
    last_seer = last_seen = last_alerted = -1;
    if (high_alert) *high_alert = 0;
    if (sector == 0) bits |= 8;
    for (int e = 0; e < Enemies; ++e) {
        const unsigned char *enemy = soldiers + (Ours + e) * RecordSize;
        if (!present(enemy)) continue;
        ++living;
        int investigating = !rt_turns && enemy[Alert] == Suspicious && (rt_noise_heard & (1u << e));
        if ((enemy[Alert] && !investigating) || enemy[UnderFire]) {
            bits |= 4;
            if (last_alerted < 0) last_alerted = Ours + e;
        }
        for (int m = 0; m < OurSeers; ++m) {
            const unsigned char *man = soldiers + m * RecordSize;
            if (present(man) && (signed char)man[Life] >= 15 && man[Opponents + e] == 1) {
                if (!(bits & 1)) { last_seer = m; last_seen = Ours + e; }
                bits |= 1;
            }
        }
        if ((signed char)enemy[Life] < 15) continue;
        if (high_alert && enemy[Alert] >= HighAlert) *high_alert = 1;
        for (int m = 0; m < Ours; ++m) {
            const unsigned char *man = soldiers + m * RecordSize;
            if (present(man) && enemy[Opponents + m] == 1) {
                if (!(bits & 3)) { last_seer = Ours + e; last_seen = m; }
                bits |= 2;
            }
        }
    }
    if (alarm && living) bits |= 4;
    return bits;
}

/* The same, but during a quiet period (see the top) alert alone is no contact. */
int HostRtState(const unsigned char *soldiers, int alarm, int sector)
{
    int bits = contact_bits(soldiers, alarm, sector, NULL);
    if (rt_quiet && !(bits & 8)) bits &= ~4;
    if (rt_asked && !rt_turns) bits |= 16;
    return bits;
}

/* The D key while there are no turns.  enemies = the sector's enemy count. */
void HostRtAsk(int sector, int enemies)
{
    if (!guest_rt_enabled || sector == 0 || enemies <= 0 || rt_turns) return;
    rt_asked = 3; /* the main loop starts the turns in its next pass; the request lapses if it cannot */
}

static void baseline(const unsigned char *soldiers)
{
    for (int i = 0; i < 48; ++i) {
        const unsigned char *man = soldiers + i * RecordSize;
        rt_life[i] = man[InUse] ? (signed char)man[Life] : 0;
        rt_fire[i] = (unsigned char)(man[InUse] && man[UnderFire] == 1);
    }
}

static void happened(const char *what, int who)
{
    static const char *logged[8];
    int known = 0;
    if (!rt_event) memset((void *)logged, 0, sizeof logged);
    for (int i = 0; i < 8; ++i) if (logged[i] == what) known = 1;
    for (int i = 0; i < 8 && !known; ++i) if (!logged[i]) { logged[i] = what; break; }
    if (!known && rt_trace && rt_turns) {   /* each kind of event once per turn pair */
        if (who >= 0) say("not a quiet turn: %s (%s %d)\n", what, who >= Ours ? "enemy" : "man", who);
        else say("not a quiet turn: %s\n", what);
    }
    rt_event = 1;
    rt_event_text = what;
    if (rt_quiet) {
        rt_quiet = 0;
        if (who >= 0) say("the quiet period is over: %s (%s %d)\n", what, who >= Ours ? "enemy" : "man", who);
        else say("the quiet period is over: %s\n", what);
    }
}

/* Every pass of the tactical main loop.  turns = the turn flag loc_92DCB, flying = loc_284F28,
 * the man whose bullet or thrown thing is in the air (0x40 and up: none). */
void HostRtWatch(const unsigned char *soldiers, int alarm, int sector, int turns, int flying)
{
    if (sector != rt_sector) {
        rt_sector = sector;
        rt_quiet = rt_quiet_turns = rt_event = 0;
        rt_noise_heard = 0;
        rt_alarm = alarm;
        rt_turns = turns;
        baseline(soldiers);
        return;
    }
    if (turns && !rt_turns) rt_quiet_turns = rt_event = 0; /* the turns have just started */
    if (turns) {
        rt_asked = 0;
        rt_noise_heard = 0;
    }
    else if (rt_asked && rt_turns == turns) --rt_asked;
    rt_turns = turns;
    for (unsigned e = 0; rt_noise_heard && e < Enemies; ++e) {
        const unsigned char *enemy = soldiers + (Ours + e) * RecordSize;
        if (!present(enemy) || enemy[Alert] > Suspicious || (!enemy[Alert] && !has_heard_noise(enemy)))
            rt_noise_heard &= ~(1u << e);
    }
    if (contact_bits(soldiers, 0, -1, NULL) & 3) happened("someone sees an opponent", last_seer);
    if (flying >= 0 && flying < 0x40) happened("a shot or a throw", flying);
    if (alarm && !rt_alarm) happened("the sector alarm was raised", -1);
    rt_alarm = alarm;
    for (int i = 0; i < 48; ++i) {
        const unsigned char *man = soldiers + i * RecordSize;
        signed char life = man[InUse] ? (signed char)man[Life] : 0;
        unsigned char fire = (unsigned char)(man[InUse] && man[UnderFire] == 1);
        if (life < rt_life[i]) happened("a man was hurt", i);
        if (fire && !rt_fire[i]) happened("a man came under fire", i);
        rt_life[i] = life;
        rt_fire[i] = fire;
    }
}

static void dump(const unsigned char *soldiers);

/* The enemies' turn is over, the player's next turn is about to begin. */
int HostRtTurn(const unsigned char *soldiers, int alarm, int sector)
{
    int high_alert;
    int bits = contact_bits(soldiers, alarm, sector, &high_alert);
    int event = rt_event || (bits & 3);
    rt_event = 0;
    if (bits & 8) return 0;
    if (!(bits & 3) && !high_alert) {
        rt_quiet_turns = 0;
        /* A suspicious enemy can still investigate without restarting turns. */
        if (bits & 4) rt_quiet = 1;
        return 1;
    }
    if (event) rt_quiet_turns = 0;
    else ++rt_quiet_turns;
    if (rt_trace) {
        if (event) say("quiet turns: 0 (%s)\n", (bits & 3) ? "someone sees an opponent" : rt_event_text);
        else if (rt_quiet_limit) say("quiet turns: %d of %d\n", rt_quiet_turns, rt_quiet_limit);
        else say("quiet turns: %d (no limit set)\n", rt_quiet_turns);
    }
    if (!rt_quiet_limit || rt_quiet_turns < rt_quiet_limit) return 0;
    say("back to real time: %d quiet turns (the enemies stay alerted; turns start again with the next sighting or attack)\n", rt_quiet_turns);
    if (rt_trace) dump(soldiers);
    rt_quiet_turns = 0;
    rt_quiet = 1;
    return 2;
}

/* A save was loaded (first pass after it; HostRtWatch has already seen the loaded state). */
static void loaded(const unsigned char *soldiers)
{
    rt_noise_heard = 0;
    if (!rt_turns) {
        for (unsigned e = 0; e < Enemies; ++e) {
            const unsigned char *enemy = soldiers + (Ours + e) * RecordSize;
            if (present(enemy) && enemy[Alert] <= Suspicious && has_heard_noise(enemy))
                rt_noise_heard |= 1u << e;
        }
    }
    int bits = contact_bits(soldiers, rt_alarm, rt_sector, NULL);
    rt_quiet_turns = rt_event = 0;
    baseline(soldiers);
    rt_quiet = !rt_turns && (bits & 4) && !(bits & 11);
    if (rt_quiet) say("the save was made in a quiet period (real time although an enemy is alerted): it goes on\n");
}

static void dump(const unsigned char *soldiers)
{
    if (rt_trace > 1)
        for (int m = 0; m < OurSeers; ++m) {
            const unsigned char *man = soldiers + m * RecordSize;
            int tile = man[Tile] | man[Tile + 1] << 8;
            if (man[InUse])
                say("  %s %d tile %d (row %d, column %d) facing %d life %d points %d%s\n", m < Mercs ? "merc" : "guard", m,
                    tile, tile / 56, tile % 56, man[Facing], (signed char)man[Life], (signed char)man[Points],
                    man[InSector] ? "" : " (not in the sector)");
        }
    for (int e = 0; e < Enemies; ++e) {
        const unsigned char *enemy = soldiers + (Ours + e) * RecordSize;
        int tile = enemy[Tile] | enemy[Tile + 1] << 8;
        if (enemy[InUse])
            say("  enemy %d tile %d (row %d, column %d) facing %d life %d alert %d points %d action %d done %d%s\n", Ours + e,
                tile, tile / 56, tile % 56, enemy[Facing], (signed char)enemy[Life], enemy[Alert], (signed char)enemy[Points],
                enemy[Action], enemy[Finished], enemy[InSector] ? "" : " (not in the sector)");
    }
}

static const char *side(int slot)
{
    return slot >= Ours ? "enemy" : slot < Mercs ? "merc" : slot < OurSeers ? "guard" : "civilian";
}

static const char *contact(int bits)
{
    static char text[160];
    host_snprintf(text, sizeof text, "%s%s%s%s%s", bits & 16 ? " asked for with D;" : "", bits & 1 ? " our side sees an enemy;" : "",
                bits & 2 ? " an enemy sees our side;" : "", bits & 4 ? " an enemy is alerted;" : "",
                bits & 8 ? " sector 1 always has turns;" : "");
    return text;
}

/* kind: 1 the turns start, 2 the start steps are done, 3 first sighting without turns, 4 back to
 * real time at a turn boundary, 5 a real-time round, 7 a save was
 * loaded, 8 a turn boundary (the enemies' turn is over).  bits = HostRtState for this moment. */
void HostRtLog(int kind, const unsigned char *soldiers, int first, int viewer, int target, int bits)
{
    switch (kind) {
    case 1:
        say("turn-based mode starts:%s", contact(bits));
        if (first) fprintf(stderr, " first sighting: %s %d saw %s %d", side(viewer), viewer, side(target), target);
        else if (bits & 16) ;
        else if (last_seer >= 0) fprintf(stderr, " no sighting noted in real time (now: %s %d sees %s %d)", side(last_seer), last_seer, side(last_seen), last_seen);
        else if (last_alerted >= 0) fprintf(stderr, " no sighting; enemy %d is alerted", last_alerted);
        fprintf(stderr, "\n");
        if (rt_trace) dump(soldiers);
        break;
    case 2:
        say("first turn: %s\n", first == 2 ? "the enemies (an enemy saw first)" : "the player");
        break;
    case 3:
        say("sighting in real time: %s %d sees %s %d\n", side(viewer), viewer, side(target), target);
        break;
    case 4:
        say("back to real time: nobody sees an opponent and no enemy is on high alert\n");
        if (rt_trace) dump(soldiers);
        break;
    case 5:
        if (rt_trace) {
            say("real-time round\n");
            dump(soldiers);
        }
        break;
    case 7:
        loaded(soldiers);
        if (rt_trace) {
            say("a save was loaded:%s%s\n", contact(bits), bits ? "" : " no contact");
            dump(soldiers);
        }
        break;
    case 8:
        if (rt_trace) {
            say("turn-based mode: the enemies' turn is over;%s%s\n", contact(bits), bits ? " the turns go on" : " no contact");
            dump(soldiers);
        }
        break;
    }
}

/* ---- the hooks (patch-realtime.ps1, patch-realtime2.ps1, patch-realtime3.ps1) ------------------
 *
 * Each site in the listing is one HOST_HOOK line; a decision goes back in ZF to the conditional
 * jump after it (named at each hook). The game routines the patch calls run through
 * host_guest_call with one register block carried from call to call, so each sees the registers
 * the former assembly gave it. */

GUEST_LABEL(loc_92DCA);    /* DONE usable */
GUEST_LABEL(loc_92DCB);    /* the turn flag */
GUEST_LABEL(loc_92DCC);    /* the player's turn */
GUEST_LABEL(loc_92DCD);
GUEST_LABEL(loc_92DCF);
GUEST_LABEL(loc_92DD0);
GUEST_LABEL(loc_92DD1);
GUEST_LABEL(loc_229D1C);   /* the 20 s round clock (dword) */
GUEST_LABEL(loc_22A039);   /* the sector */
GUEST_LABEL(loc_22A0CE);   /* the sector alarm */
GUEST_LABEL(loc_22979D);   /* enemies in a sector: + 9 * sector */
GUEST_LABEL(loc_284F28);   /* the man whose bullet or thrown thing is in the air (0x40 and up: none) */
GUEST_LABEL(loc_FA958);    /* the soldier records, slot 0 */
GUEST_LABEL(loc_284F11);   /* selected merc slot */
GUEST_LABEL(loc_106F4);    /* routines */
GUEST_LABEL(loc_1148C);    /* select merc */
GUEST_LABEL(loc_11FB4);
GUEST_LABEL(loc_121D8);
GUEST_LABEL(loc_17F90);    /* request an animation state */
GUEST_LABEL(loc_196F8);
GUEST_LABEL(loc_197D8);    /* cancel orders and stop at the current tile */
GUEST_LABEL(loc_23A34);    /* soldier is in water */
GUEST_LABEL(loc_39C10);    /* terrain energy cost */
GUEST_LABEL(loc_329BC);    /* deduct AP (in turns) and energy */
GUEST_LABEL(loc_1D8B8);    /* clear the path preview and invalidate its hover tile */
GUEST_LABEL(loc_284F14);   /* redraw the tactical map */
GUEST_LABEL(loc_100A18);   /* tactical tiles, with preview markers at byte 7 */
GUEST_LABEL(loc_229DD8);   /* retained movement preview */
GUEST_LABEL(loc_229DF4);   /* preview active */
GUEST_LABEL(loc_229E08);   /* number of tracked preview tiles */
GUEST_LABEL(loc_6D1A8);
GUEST_LABEL(loc_73578);
GUEST_LABEL(loc_740FC);

static unsigned char rt_ready, rt_first, rt_check;   /* rt_first: 0 nobody yet, 1 our side, 2 an enemy saw first */
static unsigned rt_first_idle;   /* mercs who just stopped walking at contact */
static int rt_viewer, rt_target;

#define SOLDIER(slot) (GL(loc_FA958) + (uint32_t)(slot) * 0x200u)
#define SECTOR() G8(GL(loc_22A039))

/* The feature is on (reads the settings at the first use). */
static int rt_on(void)
{
    if (!rt_ready) {
        HostRtInit();
        rt_ready = 1;
    }
    return guest_rt_enabled != 0;
}

static int rt_state(void)
{
    return HostRtState(guest_ptr(SOLDIER(0)), G8(GL(loc_22A0CE)), SECTOR());
}

static void rt_log(int kind)
{
    int bits = rt_state();
    HostRtLog(kind, guest_ptr(SOLDIER(0)), rt_first, rt_viewer, rt_target, bits);
}

static int rt_enemies(void)
{
    return G8(GL(loc_22979D) + 9u * SECTOR());
}

/* Use the native range and hearing checks in combat and in extended real time. */
void HookRtNoiseGate(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !G8(GL(loc_92DCB)) && !rt_on());
}

/* In real time keep a heard sound on the native investigation path. The direct
 * red escalations remain in use during turns. */
void HookRtNoiseSuspicion(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !G8(GL(loc_92DCB)));
}

void HookRtNoiseHeard(HookRegs *r)
{
    unsigned slot = G8(r->esi + 0x17a);
    if (!G8(GL(loc_92DCB)) && slot >= Ours && slot < Ours + Enemies && !G8(r->esi + Alert))
        rt_noise_heard |= 1u << (slot - Ours);
}

/* in the sector and alive (+0x182 in use, +0x138 in the sector, +0x183 life) */
static int rt_present(uint32_t man)
{
    return G8(man + 0x182) && G8(man + 0x138) && G8(man + 0x183);
}

static void rt_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

/* A canceled route must also leave its movement animation. The native stop logic
 * chooses standing or one of the three water idle states based on the current tile. */
void HostSettleStoppedMercMovement(const HookRegs *r, uint32_t man, int recover_only)
{
    if (!rt_present(man) || G8(man + Life) < 15 || G16(man + 0x120) != 0xc41) return;
    unsigned state = G16(man + 0x1e8 + 2 * G8(man + 0x1f3));
    int land_movement = state >= 21 && state <= 25;
    int water_movement = state >= 49 && state <= 56;
    if (!land_movement && !water_movement) return;
    if (recover_only && (!water_movement || state == 49)) return;

    /* At contact loc_197D8 has aimed the interrupted step at the occupied
     * tile. Finish the interpolation before the first turn is drawn, since
     * the idle animation can delay the next movement update. */
    if (!recover_only && G16(man + Tile) < 56 * 56) {
        G16(man + PositionX) = G16(man + TargetX);
        G16(man + PositionY) = G16(man + TargetY);
    }

    HookRegs g = *r;
    g.eax = man;
    rt_call(&g, GL(loc_23A34));
    unsigned idle = 4;
    if (g.eax & 0xff) {
        if (recover_only) return;
        unsigned terrain = G8(man + 0x1b2);
        idle = terrain >= 154 ? 57 : terrain >= 151 ? 54 : 51;
    }
    if (state == idle) return;

    g.eax = man;
    g.edx = idle;
    g.ebx = 1;
    g.ecx = 1; /* replace the interrupted movement animation */
    rt_call(&g, GL(loc_17F90));
    if (!recover_only && idle == 4 && G8(man + 0x17a) < Mercs)
        rt_first_idle |= 1u << G8(man + 0x17a);
}

/* Settle the cost now, while movement is still free of AP. Keep the pending
 * step so the native update still processes tile-entry effects and sight. */
static void rt_settle_step_cost(const HookRegs *r, uint32_t man)
{
    unsigned tile = G16(man + Tile);
    if (!G8(man + StepPending) || tile >= 56 * 56 || tile == G16(man + LastStepTile)) return;

    HookRegs g = *r;
    g.eax = tile;
    rt_call(&g, GL(loc_39C10));
    g.ebx = (uint32_t)(int32_t)(int16_t)g.eax;
    g.eax = man;
    g.edx = 0;
    rt_call(&g, GL(loc_329BC));
    G16(man + LastStepTile) = (uint16_t)tile;
}

/* Everyone stops where he is, orders and interrupts are dropped. */
static void rt_halt(HookRegs *r)
{
    HookRegs g = *r;
    rt_first_idle = 0;
    G8(GL(loc_92DD0)) = G8(GL(loc_92DCF)) = G8(GL(loc_92DD1)) = 0;
    g.eax &= ~0xffu;
    for (uint32_t slot = 0; slot < 0x30; ++slot) {
        uint32_t man = SOLDIER(slot);
        if (!rt_present(man)) continue;
        rt_settle_step_cost(r, man);
        if (slot >= Mercs && slot < Ours) continue;
        g.ecx = slot;
        g.esi = man;
        g.eax = man;
        g.edx = 1;
        /* Clearing the order alone leaves the current walking coordinates active.
         * Stop player mercs at their current tile before the first turn and selection. */
        rt_call(&g, slot < Mercs ? GL(loc_197D8) : GL(loc_196F8));
        if (slot < Mercs) {
            HostSettleStoppedMercMovement(&g, man, 0);
        } else {
            G8(man + 0x1c1) = 1;
            G8(man + 0x1b0) = 1;
        }
    }
}

int HostCrouchedPose(uint32_t soldier, unsigned state);

/* Only stand after the sector is clear, even though both exits share this reset. */
void HookRtStandMercs(HookRegs *r)
{
    HOOK_COUNT();
    if (rt_enemies()) return;
    for (unsigned slot = 0; slot < Mercs; ++slot) {
        uint32_t man = SOLDIER(slot);
        if (!rt_present(man) || G8(man + 0x183) < 15) continue;
        unsigned state = G16(man + 0x1e8 + 2 * G8(man + 0x1f3));
        if (!HostCrouchedPose(man, state)) continue;

        HookRegs g = *r;
        g.eax = man;
        g.edx = 7;  /* stand from crouch */
        g.ebx = 1;
        g.ecx = 1;  /* replace any crouched weapon animation still playing */
        rt_call(&g, GL(loc_17F90));
    }
}

/* The game's steps at the end of the turns (loc_10A01). */
static void rt_leave(HookRegs *r)
{
    G8(GL(loc_92DCB)) = G8(GL(loc_92DCA)) = G8(GL(loc_92DD0)) = G8(GL(loc_92DCF)) = 0;
    G8(GL(loc_92DD1)) = G8(GL(loc_92DCD)) = 0;
    rt_first = 0;
    G32(GL(loc_229D1C)) = 20000;
    HookRegs g = *r;
    g.eax = 0;
    rt_call(&g, GL(loc_106F4));
}

/* Main loop, enemies and mercs in the sector, no turns yet (loc_1095A): ZF = 0 when the turns
 * start now, ZF = 1 goes on in real time (jz loc_10A40). */
void HookRtWant(HookRegs *r)
{
    HOOK_COUNT();
    int start = 1;
    if (rt_on()) {
        int bits = rt_state();
        if (!bits) rt_first = 0;
        if (!bits || G8(GL(loc_284F28)) < 0x40) {   /* no contact, or a bullet or throw in the air */
            if (GS32(GL(loc_229D1C)) < 0) G32(GL(loc_229D1C)) = 20000;   /* the rounds go on */
            start = 0;
        } else {
            rt_halt(r);
            rt_log(1);
        }
    }
    hook_set_flag(r, HOOK_ZF, !start);
}

static int rt_player_spotter(void)
{
    if (rt_first != 1 || rt_viewer >= Mercs || rt_target < Ours ||
        rt_target >= Ours + Enemies || !rt_present(SOLDIER(rt_viewer)))
        return -1;
    return rt_viewer;
}

/* The native first-turn marker runs before our first-contact selection. */
void HookRtSpotterPing(HookRegs *r)
{
    HOOK_COUNT();
    int spotter = rt_player_spotter();
    if (spotter >= 0) r->eax = (uint32_t)spotter;
}

/* After the start steps: select the player merc who spotted the enemy, or hand over
 * the turn if an enemy saw first. */
void HookRtStarted(HookRegs *r)
{
    HOOK_COUNT();
    if (!rt_on()) return;
    rt_log(2);
    unsigned char first = rt_first;
    int spotter = rt_player_spotter();
    rt_first = 0;
    if (!G8(GL(loc_92DCB)) || !G8(GL(loc_92DCC))) return;
    HookRegs g = *r;
    if (first == 2) {
        g.eax = first;
        rt_call(&g, GL(loc_121D8));
    } else if (spotter >= 0 && spotter != G8(GL(loc_284F11))) {
        g.eax = (uint32_t)spotter;
        g.edx = g.ebx = 1;
        rt_call(&g, GL(loc_1148C));
    }
}

/* A pending player pickup can finish after first contact gives the enemies the turn.
 * The inventory cannot resolve a held item during their turn, so leave it on its tile. */
void HookRtPickup(HookRegs *r)
{
    HOOK_COUNT();
    int opens_inventory = (r->ebx & 0xffu) && G8(r->eax + 0x17a) < 8;
    hook_set_flag(r, HOOK_ZF, opens_inventory && G8(GL(loc_92DCB)) && !G8(GL(loc_92DCC)));
}

/* In loc_72F50 when the viewer (esi) sees the target (edi): the first sighting without turns. */
void HookRtSight(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(GL(loc_92DCB)) || rt_first || !rt_on()) return;
    unsigned int viewer = G8(r->esi + 0x17a), target = G8(r->edi + 0x17a);
    if (viewer >= 0x10 && viewer < 0x28) return;   /* a civilian's sighting is no contact */
    rt_viewer = (int)viewer;
    rt_target = (int)target;
    rt_first = viewer >= 0x28 ? 2 : 1;
    rt_log(3);
}

/* Time compression key (loc_13D8B): ZF = 0 when the feature is on and the sector holds enemies
 * (jnz loc_13DAD: "Can't compress time, there are enemies nearby!"). */
void HookRtHostile(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !(rt_enemies() && rt_on()));
}

/* Main loop, the enemies' turn is over and the player's next turn is about to begin (loc_10EE9):
 * the host decides whether the turns go on (HostRtTurn: 0 go on, 1 no contact, 2 quiet turns). */
void HookRtBoundary(HookRegs *r)
{
    HOOK_COUNT();
    if (!G8(GL(loc_92DCB))) return;
    rt_log(8);
    if (!rt_on()) return;
    int ending = HostRtTurn(guest_ptr(SOLDIER(0)), G8(GL(loc_22A0CE)), SECTOR());
    if (!ending) return;
    rt_leave(r);
    if (ending == 1) rt_log(4);
}

/* The native turn setup can recreate a retained route preview while it
 * restores the selection. Let the next hover calculate a fresh preview. */
void HookRtTurnPreview(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    g.eax = 1;    /* clear even a retained movement preview */
    rt_call(&g, GL(loc_1D8B8));
    G8(GL(loc_284F14)) = 1;
}


/* A save is being loaded (loc_2D7F4): look at the mode once in the next pass. */
void HookRtLoaded(HookRegs *r)
{
    HostWaitForTacticalFrame();
    HOOK_COUNT();
    rt_first_idle = 0;
    /* Tactical saves include the tile array with its old cursor footprints.
     * Discard both the marks and their bookkeeping before the first redraw. */
    for (unsigned tile = 0; tile < 56u * 56u; ++tile)
        G8(GL(loc_100A18) + tile * 8u + 7u) = 0;
    G32(GL(loc_229DD8)) = G32(GL(loc_229DF4)) = G32(GL(loc_229E08)) = 0;
    HookRtTurnPreview(r);
    rt_check = 1;
}

/* Restore contact tracking on load. A loaded player turn ends at the ordinary turn boundary. */
void HookRtPass(HookRegs *r)
{
    HOOK_COUNT();
    if (rt_on())
        HostRtWatch(guest_ptr(SOLDIER(0)), G8(GL(loc_22A0CE)), SECTOR(), G8(GL(loc_92DCB)), G8(GL(loc_284F28)));
    if (!rt_check) return;
    rt_check = 0;
    if (!rt_on()) return;
    rt_log(7);
    (void)r;
}

/* The 20 s round without turns (loc_1286E), before the guards: the enemies' upkeep and decision. */
void HookRtRound(HookRegs *r)
{
    HOOK_COUNT();
    if (!(rt_enemies() && rt_on())) return;
    HookRegs g = *r;
    /* what the mercs and guards know of the enemies gets a turn older, as at the start of their
     * turn (loc_740FC with edx = 1; loc_11FB4 calls it only in turn-based mode) */
    g.ecx = 0x10;
    for (uint32_t slot = 0; slot < 0x10; ++slot, --g.ecx) {
        g.esi = SOLDIER(slot);
        if (!rt_present(g.esi)) continue;
        g.eax = g.esi;
        g.edx = 1;
        rt_call(&g, GL(loc_740FC));
    }
    /* as at the start of an enemy's turn: upkeep and action points, the same for what he knows,
     * a look around */
    g.ecx = 8;
    for (uint32_t slot = 0x28; slot < 0x30; ++slot, --g.ecx) {
        g.esi = SOLDIER(slot);
        if (!rt_present(g.esi)) continue;
        g.eax = g.esi;
        rt_call(&g, GL(loc_11FB4));
        g.eax = g.esi;
        g.edx = 1;
        rt_call(&g, GL(loc_740FC));
        G8(g.esi + 0x1b0) = 0;
        G8(g.esi + 0x197) = 0;
        g.eax = g.esi;
        rt_call(&g, GL(loc_73578));
    }
    /* then each decides, unless one of them has just seen somebody (the turns start next pass) */
    g.ecx = 8;
    for (uint32_t slot = 0x28; slot < 0x30 && !rt_first; ++slot, --g.ecx) {
        g.esi = SOLDIER(slot);
        if (!rt_present(g.esi)) continue;
        g.eax = g.esi;
        rt_call(&g, GL(loc_6D1A8));
    }
    rt_log(5);
}

/* Per-frame update of the soldier in slot ecx (loc_10CE9): ZF = 0 when he is an enemy to be moved
 * without turns (jnz loc_10CF7). */
void HookRtDrive(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !(r->ecx >= 0x28 && !G8(GL(loc_92DCB)) && rt_on()));
}

/* An action of the soldier in esi has ended and it is not his turn (loc_1BDED, loc_1C227): ZF = 0
 * when he is an enemy acting without turns, who then decides again (jz: he does not). */
void HookRtAgain(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !(G8(r->esi + 0x17a) >= 0x28 && !G8(GL(loc_92DCB)) && !G8(r->esi + 0x1b0) &&
                                !rt_first && rt_on()));
}

/* The green routine's "nine times out of ten do nothing in real time" (loc_6DB47), for the man in
 * ebx: ZF = 0 when he is an enemy and the feature is on (jnz loc_6DB86: the rule is skipped). */
void HookRtGreen(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !(G8(r->ebx + 0x17a) >= 0x28 && rt_on()));
}

/* The interrupt routines (loc_73D28, loc_73F3C, loc_73AB4, loc_73C00): ZF = 0 when the feature
 * is on and there are no turns; the routine then returns at once. */
void HookRtNoTurns(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !(!G8(GL(loc_92DCB)) && rt_on()));
}

/* The D key without turns, on the tactical screen in the player's phase (loc_13DBC). */
void HookRtAsk(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (G8(GL(loc_92DCB)) || !G8(GL(loc_92DCC)) || !rt_on()) return;
    HostRtAsk(SECTOR(), rt_enemies());
}
/* ---- time compression with movement (patch-compress.ps1) -------------------------------------
 *
 * The C key (loc_13D8B -> loc_11D40) keeps the game clock at 100x (loc_92F60 = 1000 ms for each
 * 10 ms tick) as before, but no longer cancels the mercs' walk orders (its loc_197D8 calls are
 * gone), the map is drawn about every 30 ms of real time while it runs (the game drew nothing
 * before), and every soldier's steps keep up with the fast clock: the frame delay +0xB0 is not
 * reset at a step but added to what is still owed, up to one tick (1000 ms), so a soldier takes
 * several steps between two pictures and seems to jump.  Without compression nothing changes. */

GUEST_LABEL(loc_9300C);    /* time compression on (byte) */
GUEST_LABEL(loc_92EFC);    /* the game's millisecond counter (real time) */

#define COMPRESS_DRAW_MS 30
#define COMPRESS_OWED_MS 1000

/* Main loop while compressed (loc_11222): ZF = 1 when it is time to draw the map again. */
void HookCompressDraw(HookRegs *r)
{
    static uint32_t last;
    HOOK_COUNT();
    uint32_t now = G32(GL(loc_92EFC));
    int due = now - last >= COMPRESS_DRAW_MS;
    if (due) last = now;
    hook_set_flag(r, HOOK_ZF, due);
}

/* A soldier's step sets his next frame delay (eax) for the man in esi (loc_1C33B, loc_1B781):
 * while compressed the time already overdue counts against it. */
void HookCompressStep(HookRegs *r)
{
    HOOK_COUNT();
    /* The first normal update handles tile entry. Stagger only the following
     * idle frame so the whole squad doesn't shift weight in unison. */
    if (rt_first_idle) {
        unsigned slot = G8(r->esi + 0x17a);
        if (slot < Mercs && (rt_first_idle & (1u << slot))) {
            rt_first_idle &= ~(1u << slot);
            unsigned state = G16(r->esi + 0x1e8 + 2 * G8(r->esi + 0x1f3));
            if (state == 4 && G8(GL(loc_92DCB)) && (int32_t)r->eax > 0)
                r->eax = r->eax * (slot + 1) / Mercs;
        }
    }
    if (!G8(GL(loc_9300C))) return;
    int32_t owed = (int32_t)G32(r->esi + 0xb0);
    if (owed >= 0) return;
    if (owed < -COMPRESS_OWED_MS) owed = -COMPRESS_OWED_MS;
    r->eax = (uint32_t)((int32_t)r->eax + owed);
}
