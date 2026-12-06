/* Y toggles the native sneak order for eligible tactical mercs. */
#include "host-hook.h"
#include "host-sneak.h"
#include <string.h>

GUEST_LABEL(loc_100958);
GUEST_LABEL(loc_284F11);
GUEST_LABEL(loc_92DCC);

enum { Grid = 0x114, Destination = 0x120, Step = 0x124, InSector = 0x138,
       Profile = 0x179, Slot = 0x17a, Assignment = 0x17e,
       Active = 0x182, Life = 0x183, SneakOrder = 0x1a8, FirstAid = 0x1b9, Attendants = 0x1ca };
static unsigned char owner[8], manual_orders;
static int health[8];
static struct { uint8_t ticks, strength, wet; } feedback[8];

void HookSneakNewStep(HookRegs *r)
{
    unsigned slot = G8(r->ebp + Slot);
    if (slot < 8) feedback[slot].strength = 0;
}

void HookSneakPending(HookRegs *r)
{
    unsigned slot = G8(r->ebp + Slot);
    if (slot >= 8) return;
    feedback[slot].ticks = (uint8_t)r->eax;
    feedback[slot].strength = G8(HOOK_ESP(r) + 4);
    feedback[slot].wet = G8(HOOK_ESP(r));
}

void HookSneakFeedbackTick(HookRegs *r)
{
    unsigned slot = G8(r->esi + Slot);
    hook_set_flag(r, HOOK_CF, 0);
    if (slot >= 8 || !feedback[slot].strength || !G8(r->esi + SneakOrder)) return;
    if (feedback[slot].ticks) { --feedback[slot].ticks; return; }
    r->eax = feedback[slot].strength;
    r->edx = feedback[slot].wet;
    feedback[slot].strength = 0;
    hook_set_flag(r, HOOK_CF, 1);
}

void HookSneakCaptionAllowed(HookRegs *r)
{
    unsigned slot = G8(r->ebp + Slot);
    hook_set_flag(r, HOOK_CF, !HostGroupSneakFollower(slot, G16(r->ebp + Destination)));
}

static int enabled(uint32_t merc)
{
    unsigned slot = G8(merc + Slot);
    return slot < 8 && owner[slot] == 1u + G8(merc + Profile);
}

static int eligible(uint32_t merc)
{
    return G8(merc + Active) && G8(merc + InSector) && GS8(merc + Life) >= 15 &&
           !G8(merc + Assignment) && !G8(merc + FirstAid) && !G8(merc + Attendants);
}

static int walking(uint32_t merc)
{
    return G16(merc + Grid) != G16(merc + Step) ||
           G32(merc + Grid + 2) != G32(merc + Step + 2);
}

static void disable(uint32_t merc, int interrupted)
{
    unsigned slot = G8(merc + Slot);
    if (slot >= 8) return;
    if (interrupted || (enabled(merc) && !(manual_orders & (1u << slot))))
        G8(merc + SneakOrder) = 0;
    owner[slot] = 0;
    manual_orders &= ~(1u << slot);
}

void HookSneakKey(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    unsigned leader = G8(GL(loc_284F11));
    if (leader >= 8 || !G8(GL(loc_92DCC))) return;
    uint32_t first = G32(GL(loc_100958) + 4 * leader);
    int turn_on = !enabled(first);
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (slot != leader && !HostGroupMember(slot)) continue;
        uint32_t merc = G32(GL(loc_100958) + 4 * slot);
        if (!turn_on) disable(merc, 0);
        else if (eligible(merc) && !enabled(merc)) {
            owner[slot] = G8(merc + Profile) + 1;
            health[slot] = GS8(merc + Life);
            if (G8(merc + SneakOrder)) manual_orders |= 1u << slot;
            else manual_orders &= ~(1u << slot);
            if (walking(merc) || G16(merc + Destination) < 56 * 56)
                G8(merc + SneakOrder) = 1;
        }
    }
}

/* The move routine uses CL for both its path cost and its committed order. */
void HookSneakOrder(HookRegs *r)
{
    if (enabled(r->ebp) && eligible(r->ebp)) r->ecx |= 1;
}

void HookSneakPreview(HookRegs *r)
{
    r->eax = enabled(r->esi) && eligible(r->esi);
}

void HookSneakOrdered(HookRegs *r)
{
    HookSneakNewStep(r);
    HOOK_COUNT();
    if (!enabled(r->ebp)) return;
    unsigned bit = 1u << G8(r->ebp + Slot);
    if (G8(HOOK_ESP(r) + 0xd)) manual_orders |= bit;
    else manual_orders &= ~bit;
}

void HookSneakInjury(HookRegs *r)
{
    disable(r->esi, 1);
}

void HookSneakPatient(HookRegs *r)
{
    disable(r->edi, 1);
}

void HostSneakTick(void)
{
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (!owner[slot]) continue;
        uint32_t merc = G32(GL(loc_100958) + 4 * slot);
        if (!merc || !enabled(merc)) { owner[slot] = 0; continue; }
        int life = GS8(merc + Life);
        if (!G8(merc + Active) || life < 15 || (health[slot] && life < health[slot]) ||
            G8(merc + FirstAid) || G8(merc + Attendants))
            disable(merc, 1);
        health[slot] = life;
    }
}

int HostSneakIndicator(uint32_t merc)
{
    return eligible(merc) &&
           (enabled(merc) || (G8(merc + SneakOrder) && walking(merc)));
}

size_t HostSneakSave(unsigned char *out)
{
    static const unsigned char empty[8] = {0};
    if (memcmp(owner, empty, sizeof owner)) {
        memcpy(out, "SNK1", 4);
        memcpy(out + 4, owner, 8);
        out[12] = manual_orders;
        return SneakSaveBytes;
    }
    return 0;
}

void HostSneakLoad(const unsigned char *data, size_t size)
{
    memset(owner, 0, sizeof owner);
    memset(feedback, 0, sizeof feedback);
    memset(health, 0, sizeof health);
    manual_orders = 0;
    if (size == SneakSaveBytes && !memcmp(data, "SNK1", 4)) {
        memcpy(owner, data + 4, 8);
        manual_orders = data[12];
    }
}
