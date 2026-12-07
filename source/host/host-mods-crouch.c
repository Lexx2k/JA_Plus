/* Shooting while crouched (patch-crouch-fire.ps1): the larger animation script table and the
 * extra soldier pictures.
 *
 * The patch moves the game's animation script table (68 states of 80 bytes, which the game
 * reads from JAGGED.DAT) into guest_anim_scripts. It has 8 more rows, 68-75: the crouched
 * variants of states 26-33 (pistol raise, aim, fire, lower; the same four for rifles). Those
 * rows and the 14 pictures per direction they use (frame numbers 182-195, which the first
 * game's SH.DAT does not have) come from
 *
 *     <folder of this executable>\data\crouch-fire.bin
 *
 * which build-crouch-data.js makes from a Deadly Games installation (layout: see that script).
 * Without the file guest_crouch_fire stays 0 and the game behaves as before: a crouched merc
 * stands up to shoot.
 *
 * HostModsApply() calls HostModsLoadCrouch(). build-host.cmd has to compile and link this file.
 */
#include "host-sys.h"
#include "host-hook-flags.h"
#include <stdio.h>
#include <string.h>

const char *HostModsDataDir(void);   /* host-mods-data.c */

#define ANIM_STATES         68u    /* rows the game reads from JAGGED.DAT */
#define ANIM_ROW_BYTES      80u    /* 40 words: frame numbers and commands */
#define CROUCH_ROWS         8u     /* rows 68-75: crouched variants of states 26-33 */
#define ENEMY_KNEEL_ROW     (ANIM_STATES + CROUCH_ROWS)
#define CROUCH_FIRST_FRAME  182u
#define CROUCH_FRAMES       14u    /* frame numbers 182-195 */
#define CROUCH_DIRECTIONS   8u
#define CROUCH_FRAME_BYTES  (32u * 28u)
#define CROUCH_IDLE_FRAME   179u   /* the crouched idle picture of the original */

unsigned char guest_anim_scripts[(ENEMY_KNEEL_ROW + 1u) * ANIM_ROW_BYTES]; /* was loc_106C18 */
unsigned char *guest_crouch_frames[CROUCH_DIRECTIONS * CROUCH_FRAMES];          /* pixels of frames 182-195 */
unsigned char guest_crouch_fire;                       /* 1 when data\crouch-fire.bin was loaded */
static unsigned char crouch_pixels[CROUCH_DIRECTIONS * CROUCH_FRAMES * CROUCH_FRAME_BYTES];
static unsigned char crouch_blank[CROUCH_FRAME_BYTES];

static void put_word(unsigned char *at, unsigned int value)
{
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
}

static unsigned long get_dword(const unsigned char *at)
{
    return at[0] | ((unsigned long)at[1] << 8) | ((unsigned long)at[2] << 16) | ((unsigned long)at[3] << 24);
}

/* Until the file is loaded the extra rows only say "show the crouched idle picture, then go to
 * state 5" and the extra pictures are empty, so a quick save that points into them stays
 * harmless when the file is missing. */
void HostModsLoadCrouch(void)
{
    /* Deadly Games state 6 goes to crouched idle after frames 181 and 180. */
    static const unsigned int enemy_kneel[] = {181u, 180u, 505u, 499u, 999u};
    unsigned char *kneel = guest_anim_scripts + ENEMY_KNEEL_ROW * ANIM_ROW_BYTES;
    for (unsigned int i = 0; i < sizeof enemy_kneel / sizeof enemy_kneel[0]; ++i)
        put_word(kneel + i * 2u, enemy_kneel[i]);

    unsigned char *rows = guest_anim_scripts + ANIM_STATES * ANIM_ROW_BYTES;
    for (unsigned int row = 0; row < CROUCH_ROWS; ++row) {
        unsigned char *words = rows + row * ANIM_ROW_BYTES;
        put_word(words, CROUCH_IDLE_FRAME);
        for (unsigned int i = 1; i < ANIM_ROW_BYTES / 2u - 1u; ++i) put_word(words + i * 2u, 505u);
        put_word(words + ANIM_ROW_BYTES - 2u, 999u);
    }
    memset(crouch_blank, 0x18, sizeof crouch_blank); /* 0x18 is the transparent colour */
    for (unsigned int i = 0; i < CROUCH_DIRECTIONS * CROUCH_FRAMES; ++i) guest_crouch_frames[i] = crouch_blank;

    char path[HOST_MAX_PATH + 32];
    const char *data = HostModsDataDir();   /* JA_DATA_DIR or data next to the exe */
    if (!data || host_snprintf(path, sizeof path, "%s" HOST_SEP "crouch-fire.bin", data) < 0) return;
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Crouched firing: off, no %s\n", path);
        return;
    }
    unsigned char header[32];
    static unsigned char scripts[CROUCH_ROWS * ANIM_ROW_BYTES];
    int good = fread(header, 1, sizeof header, file) == sizeof header &&
               memcmp(header, "JA1CRF01", 8) == 0 &&
               get_dword(header + 8) == CROUCH_FIRST_FRAME && get_dword(header + 12) == CROUCH_FRAMES &&
               get_dword(header + 16) == CROUCH_DIRECTIONS && get_dword(header + 20) == CROUCH_FRAME_BYTES &&
               get_dword(header + 24) == CROUCH_ROWS && get_dword(header + 28) == ANIM_ROW_BYTES &&
               fread(scripts, 1, sizeof scripts, file) == sizeof scripts &&
               fread(crouch_pixels, 1, sizeof crouch_pixels, file) == sizeof crouch_pixels;
    fclose(file);
    if (!good) {
        fprintf(stderr, "Crouched firing: off, %s is not a crouch-fire file of this version\n", path);
        return;
    }
    memcpy(rows, scripts, sizeof scripts);
    for (unsigned int i = 0; i < CROUCH_DIRECTIONS * CROUCH_FRAMES; ++i)
        guest_crouch_frames[i] = crouch_pixels + i * CROUCH_FRAME_BYTES;
    guest_crouch_fire = 1;
    fprintf(stderr, "Crouched firing: on (%s)\n", path);
}

/* ---- the hooks (patch-crouch-fire.ps1) --------------------------------------------------------
 *
 * Each place in the listing is one HOST_HOOK line. "Is crouched" is: state 5, or a script pointer
 * (soldier + 0x90) inside the rows 68-75. Where the listing reads flags after the hook line, the
 * hook leaves the flags of the compare the former assembly ended with (host-hook-flags.h). */

GUEST_LABEL(loc_A5588);    /* the soldier pictures: frame index per direction and frame */
GUEST_LABEL(loc_123B08);   /* the soldier pictures: pixel address per frame index */

#define SCRIPT_ROW(n) (guest_addr(guest_anim_scripts) + (uint32_t)(n) * ANIM_ROW_BYTES)

/* The soldier's script pointer minus the address of row 68 (below 8 * 80: a crouched variant). */
static uint32_t crouch_variant_offset(uint32_t soldier)
{
    return G32(soldier + 0x90) - SCRIPT_ROW(ANIM_STATES);
}

int HostCrouchedPose(uint32_t soldier, unsigned state)
{
    return state == 5 || crouch_variant_offset(soldier) < CROUCH_ROWS * ANIM_ROW_BYTES;
}

/* A state 26-33 is starting with the script row *row: the crouched variant (row + 42) when the
 * soldier is crouched (his script is the crouched idle, row 5, or already a crouched variant)
 * and the data file was loaded. The listing goes on with an instruction that sets the flags. */
static void crouch_row(uint32_t soldier, uint32_t *row)
{
    unsigned int slot = G8(soldier + 0x17a);
    if (*row == SCRIPT_ROW(6) && slot >= 40 && slot < 48) {
        *row = SCRIPT_ROW(ENEMY_KNEEL_ROW);
        return;
    }
    if (*row - SCRIPT_ROW(26) >= 8u * ANIM_ROW_BYTES) return;
    if (!guest_crouch_fire) return;
    uint32_t script = G32(soldier + 0x90) - SCRIPT_ROW(5);
    if (script >= ANIM_ROW_BYTES) {
        script -= 63u * ANIM_ROW_BYTES;
        if (script >= 8u * ANIM_ROW_BYTES) return;
    }
    *row += 42u * ANIM_ROW_BYTES;
}

/* loc_18441 and the jump inside a script (esi = soldier, edx = row) */
void HookCrouchRow(HookRegs *r)
{
    HOOK_COUNT();
    /* loc_15BB8 has set the interval for the new row. The outstanding timer
     * still belongs to the old pose, which can idle for over a second. */
    unsigned slot = G8(r->esi + 0x17a);
    if ((slot < 8 || (slot >= 40 && slot < 48)) &&
        (r->edx == SCRIPT_ROW(6) || r->edx == SCRIPT_ROW(7)))
        G32(r->esi + 0xb0) = G16(r->esi + 0xd2);
    crouch_row(r->esi, &r->edx);
}

/* a queued state (ecx = soldier, esi = row) */
void HookCrouchRowQueued(HookRegs *r)
{
    HOOK_COUNT();
    crouch_row(r->ecx, &r->esi);
}

/* eax = state of the soldier: ZF = 1 when he is crouched (flags as "cmp eax, 5", "cmp eax, eax"
 * or "test esp, esp" left them; the listing's jnz reads ZF). */
static void crouch_cmp(HookRegs *r, uint32_t soldier)
{
    if (r->eax == 5u) {
        hook_flags_cmp(r, r->eax, 5u, 32);
    } else if (crouch_variant_offset(soldier) < 8u * ANIM_ROW_BYTES) {
        hook_flags_cmp(r, r->eax, r->eax, 32);
    } else {
        hook_flags_test(r, HOOK_ESP(r), 32);
    }
}

/* the crouch toggle (two places, esi = soldier) */
void HookCrouchCmpEsi(HookRegs *r)
{
    HOOK_COUNT();
    crouch_cmp(r, r->esi);
}

/* patch-features.ps1, to-hit at loc_56675 (edi = shooter, esi = chance so far): +10 for a shooter
 * who is crouched (state 5, as in Deadly Games, or a crouched variant). Every register but esi is
 * kept; the listing compares next. */
void HookCrouchAimBonus(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs s = *r;
    s.eax = G16(r->edi + G8(r->edi + 0x1f3) * 2u + 0x1e8);
    crouch_cmp(&s, r->edi);
    if (s.eflags & HOOK_ZF) r->esi += 10u;
}

/* al = state of the soldier: 5 for a crouched variant (the macro CROUCHSTATE of the listing, also
 * used by patch-quirks.ps1). */
static void crouch_state(HookRegs *r, uint32_t soldier)
{
    uint32_t offset = crouch_variant_offset(soldier);
    hook_flags_cmp(r, offset, 8u * ANIM_ROW_BYTES, 32);
    if (offset < 8u * ANIM_ROW_BYTES) r->eax = (r->eax & ~0xffu) | 5u;
}

void HookCrouchStateEbx(HookRegs *r)
{
    HOOK_COUNT();
    crouch_state(r, r->ebx);
}

void HookCrouchStateEsi(HookRegs *r)
{
    HOOK_COUNT();
    crouch_state(r, r->esi);
}

/* State request routine loc_17F90 at loc_1804F (esi = soldier, di = requested state): "back to
 * idle" (4) from a crouched variant is state 5. */
void HookCrouchIdle(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, r->edi, 4u, 16);
    if ((r->edi & 0xffffu) != 4u) return;
    uint32_t offset = crouch_variant_offset(r->esi);
    hook_flags_cmp(r, offset, 8u * ANIM_ROW_BYTES, 32);
    if (offset < 8u * ANIM_ROW_BYTES) r->edi = (r->edi & ~0xffffu) | 5u;
}

/* loc_17F90 at loc_18105 / loc_18115, after the lowering state was chosen as the step before di
 * (ecx = 0x1d pistol, 0x21 rifle): a crouched variant asked to walk (21) lowers the gun first
 * ([esp] = that lowering state; the former macro wrote the same constant), then stands up
 * (ecx = 7), then walks. */
void HookCrouchWalk(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, r->edi, 0x15u, 16);
    if ((r->edi & 0xffffu) != 0x15u) return;
    uint32_t offset = crouch_variant_offset(r->esi);
    hook_flags_cmp(r, offset, 8u * ANIM_ROW_BYTES, 32);
    if (offset >= 8u * ANIM_ROW_BYTES) return;
    G32(HOOK_ESP(r)) = r->ecx;
    r->ecx = 7u;
}

/* Soldier drawing: eax = frame number within a direction, ebx = direction * 182 * 4; ebx becomes
 * the address of the pixels. Frames 182-195 come from guest_crouch_frames (eax = direction * 14 +
 * frame - 182, edx kept), the others from the game's tables. Also called by HookWpnFrame
 * (host-mods-weapons.c) for the frames below its own. */
void HostCrouchFrame(HookRegs *r)
{
    if (r->eax < CROUCH_FIRST_FRAME) {
        r->eax = G32(r->ebx + r->eax * 4u + GL(loc_A5588));
        r->ebx = G32(r->eax * 4u + GL(loc_123B08));
        return;
    }
    uint32_t frame = r->eax - CROUCH_FIRST_FRAME;
    uint32_t direction = (r->ebx / 0x2d8u) & 7u;
    r->eax = direction * CROUCH_FRAMES + frame;
    r->ebx = guest_addr(guest_crouch_frames[r->eax]);
}

void HookCrouchFrame(HookRegs *r)
{
    HOOK_COUNT();
    HostCrouchFrame(r);
}
