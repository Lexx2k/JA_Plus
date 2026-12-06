#include "host-text.h"
/* Auto-bandage after a sector is cleared (patch-autobandage.ps1).
 *
 * When the last enemy of the sector dies (loc_3A0B0, the sector victory routine) the sector is
 * remembered; the first safe tactical frame after that asks "Auto-bandage squad?" with the
 * tactical exit prompt's panel and native Yes/No buttons (loc_278A0), when someone bleeds and a
 * medic with a first-aid or medical kit is free. On Yes the medics walk to the wounded and treat
 * them with the stock first-aid action, one job per medic, until nobody bleeds; tactical input is
 * consumed meanwhile (Escape cancels), and the round and animation timers run at 3x.
 *
 * The tactical loop owns the session. The action bridges at the end of this file (once assembly
 * of patch-autobandage-actions.ps1, the prompt once patch-autobandage-popup.ps1) use the same
 * pathfinder, inventory records and first-aid action as a player order; they call the game's
 * routines through host_guest_call with the registers the assembly gave them. Entry points are
 * the hooks at the end of the file.
 *
 * The merc swaps of patch-swap-mercs.ps1 (X on a merc next to the selected one) are in this file
 * too: their pair check and exchange (swap_pair) is also how a medic gets past a squad mate who
 * blocks the way (GuestBandageSwap). */
#include "host-hook-util.h"
#include "host-expanded-roster.h"
#include "host-maps.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GUEST_LABEL(loc_92DCB);    /* turn-based combat (declared again below) */
GUEST_LABEL(loc_3A4A4);    /* a soldier dies (eax soldier, edx 0); JA_AB_TEST only */
GUEST_LABEL(loc_4B48C);    /* the day-end duty work; JA_DUTY_TEST only */
GUEST_LABEL(loc_FA958);

enum {
    MercCount = 8, AlliedCount = 16, SoldierSize = 0x200, MapWidth = 56,
    Grid = 0x114, InSector = 0x138, Assignment = 0x17e, Active = 0x182,
    Health = 0x183, FullHealth = 0x184, Bleeding = 0x185, Critical = 0x186,
    Medical = 0x18e, PendingHealing = 0x19a, AidAction = 0x1b9, Attendants = 0x1ca,
    ConsciousHealth = 15, DutyRest = 1, DutyPatient = 4
};

static void release_recovered_patient(uint32_t merc)
{
    if (G8(merc + Active) && G8(merc + Assignment) == DutyPatient &&
        GS8(merc + Health) > 0 && GS8(merc + Health) >= GS8(merc + FullHealth))
        G8(merc + Assignment) = HostRosterCanJoinDuty(merc) ? 0 : DutyRest;
}

void HookPatientAssignment(HookRegs *r)
{
    HOOK_COUNT();
    release_recovered_patient(r->eax);
}

void HookPatientPassiveRecovery(HookRegs *r)
{
    HOOK_COUNT();
    release_recovered_patient(r->ebx);
}

void HookPatientDayEnd(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    unsigned capacity = HostRosterCapacity();
    for (unsigned slot = 0; slot < capacity; ++slot)
        release_recovered_patient(HostRosterRecord(slot));
}

/* The allocator has already identified this teammate as a Patient or Doctor.
 * A Patient whose missing health is covered by pending recovery needs no share. */
void HookPatientAllocation(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t merc = GL(loc_FA958) + r->edx;
    hook_set_flag(r, HOOK_ZF, r->ebx == DutyPatient &&
        GS8(merc + Health) + G8(merc + PendingHealing) >= GS8(merc + FullHealth));
}

/* The high-resolution counter of the platform layer (host-platform.h, which clashes with
 * host-sys.h in the portable check); both runs on the virtual clock read it. */
uint64_t HostOsCounter(void);
uint64_t HostOsCounterFrequency(void);
void HostMineReset(void);
int HostMinePrompt(const HookRegs *r);

enum JobPhase { Idle, Walking, Treating, Crossed };

typedef struct BandageJob {
    enum JobPhase phase;
    int patient;
    int destination;
    int patient_tile;
    int blocker;
    int health;
    int bleeding;
    uint64_t last_aid;
    uint64_t last_progress;
    int last_tile;
} BandageJob;

static int GuestBandageKit(int doctor);
static int GuestBandageFindTile(int doctor, int patient);
static int GuestBandageWalk(int doctor, int tile);
static int GuestBandageFindSwapTile(int doctor, int patient, unsigned int allowed);
static int GuestBandageSwap(int doctor, int blocker);
static int GuestBandageTreat(int doctor, int patient, int kit_slot);
static int GuestBandageMoving(int doctor);
static int GuestBandageStanding(int doctor);
static int ab_log(void);
static void GuestBandageAidTick(int doctor);
static void GuestBandageStop(int doctor);
static void GuestBandageRestoreHand(int doctor);

unsigned char guest_ab_active;
static int pending_sector = -1;
static int offered_sector = -1;
static int active_sector = -1;
static BandageJob jobs[MercCount];
static uint8_t original_hand_slot[MercCount];  /* zero if auto-bandage has not displaced the primary item */
static unsigned int failed_doctors[MercCount];
static uint64_t last_assignment;
static uint16_t crossed_blockers[MercCount][MercCount];

static const unsigned char *merc(const unsigned char *soldiers, int slot)
{
    return soldiers + slot * SoldierSize;
}

static int grid(const unsigned char *soldier)
{
    return soldier[Grid] | (soldier[Grid + 1] << 8);
}

static int health(const unsigned char *soldier)
{
    return (int8_t)soldier[Health];
}

static int bleeding(const unsigned char *soldier)
{
    return (int8_t)soldier[Bleeding];
}

static int present(const unsigned char *soldier)
{
    return soldier[Active] && soldier[InSector] && health(soldier) > 0;
}

static int needs_aid(const unsigned char *soldier)
{
    return present(soldier) && (bleeding(soldier) > 0 || soldier[Critical] == 1);
}

static int can_give_aid(const unsigned char *soldier)
{
    return present(soldier) && health(soldier) >= ConsciousHealth &&
           soldier[Medical] && !soldier[Assignment] && !soldier[AidAction] &&
           !soldier[Attendants];
}

static int distance_to(int start, int destination)
{
    int dx = start % MapWidth - destination % MapWidth;
    int dy = start / MapWidth - destination / MapWidth;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx > dy ? dx : dy;
}

static unsigned int occupied_slots(void)
{
    unsigned int slots = 0;
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        if (jobs[doctor].phase == Idle) continue;
        slots |= (1u << doctor) | (1u << jobs[doctor].patient);
        if (jobs[doctor].blocker >= 0) slots |= 1u << jobs[doctor].blocker;
    }
    return slots;
}

static void HostAutoBandageCancel(void)
{
    if (!guest_ab_active) return;
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        if (jobs[doctor].phase != Idle) GuestBandageStop(doctor);
        GuestBandageRestoreHand(doctor);
    }
    memset(jobs, 0, sizeof jobs);
    guest_ab_active = 0;
    active_sector = -1;
}

static void HostAutoBandageReset(void)
{
    /* Called at tactical entry and after loading, when unit IDs may refer to
     * a different squad. Never issue a stop using that new roster. */
    memset(jobs, 0, sizeof jobs);
    memset(original_hand_slot, 0, sizeof original_hand_slot);
    memset(failed_doctors, 0, sizeof failed_doctors);
    guest_ab_active = 0;
    pending_sector = offered_sector = active_sector = -1;
}

static void HostAutoBandageClear(int sector)
{
    pending_sector = sector;
}

static void HostAutoBandageAnswer(int yes)
{
    if (yes && offered_sector >= 0) {
        /* A merc whose move order ran out of action points in turn-based combat keeps its
         * destination (+0x120 / +0x12a) after the fight, standing still: it would count as walking
         * and never be given a job. Such orders are dropped the way the game stops a merc. */
        for (int slot = 0; slot < MercCount; ++slot)
            if (GuestBandageMoving(slot) && GuestBandageStanding(slot)) GuestBandageStop(slot);
        guest_ab_active = 1;
        active_sector = offered_sector;
        last_assignment = 0;
        memset(failed_doctors, 0, sizeof failed_doctors);
        memset(crossed_blockers, 0, sizeof crossed_blockers);
    }
    offered_sector = -1;
}

static int cross_blocker(int doctor, BandageJob *job)
{
    if (!GuestBandageSwap(doctor, job->blocker)) return 0;
    crossed_blockers[job->patient][doctor] |= (uint16_t)(1u << job->blocker);
    return 1;
}

static void update_jobs(const unsigned char *soldiers, uint64_t now, uint64_t frequency)
{
    const uint64_t aid_interval = frequency * 85 / 100;
    const uint64_t stall_limit = frequency * 10;
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        BandageJob *job = &jobs[doctor];
        if (job->phase == Idle) continue;
        if (job->phase == Crossed) {
            job->phase = Idle;
            continue;
        }
        const unsigned char *medic = merc(soldiers, doctor);
        const unsigned char *patient = merc(soldiers, job->patient);
        if (ab_log()) fprintf(stderr, "Auto-bandage: job %d -> %d phase %d, medic tile %d dest %d moving %d aid %d ap %d turn-based %d, patient bleeding %d\n",
                              doctor, job->patient, job->phase, grid(medic), job->destination, GuestBandageMoving(doctor), medic[AidAction], medic[0x1a5], G8(GL(loc_92DCB)), bleeding(patient));
        if (!present(medic) || health(medic) < ConsciousHealth || !present(patient)) {
            GuestBandageStop(doctor);
        } else if (job->phase == Walking) {
            int tile = grid(medic);
            if (tile != job->last_tile) {
                job->last_tile = tile;
                job->last_progress = now;
            }
            if (GuestBandageMoving(doctor)) {
                if (now - job->last_progress < stall_limit) continue;
                GuestBandageStop(doctor);
            } else if (needs_aid(patient) && tile == job->destination) {
                if (job->blocker >= 0) {
                    if (GuestBandageFindTile(doctor, job->patient) >= 0 || cross_blocker(doctor, job)) {
                        job->phase = Idle;
                        continue;
                    }
                } else {
                    int kit = GuestBandageKit(doctor);
                    if (kit >= 0 && GuestBandageTreat(doctor, job->patient, kit)) {
                        job->phase = Treating;
                        job->last_aid = job->last_progress = now;
                        continue;
                    }
                }
            }
        } else {
            if ((medic[AidAction] == 5 || medic[AidAction] == 6) &&
                now - job->last_aid >= aid_interval) {
                int before_health = health(patient), before_bleeding = bleeding(patient);
                GuestBandageAidTick(doctor);
                job->last_aid = now;
                if (health(patient) > before_health || bleeding(patient) < before_bleeding)
                    job->last_progress = now;
            }
            if (medic[AidAction] == 5 || medic[AidAction] == 6) {
                if (now - job->last_progress < stall_limit) continue;
                GuestBandageStop(doctor);
            } else if (now - job->last_progress < stall_limit && GuestBandageMoving(doctor)) {
                /* The native treatment exit still has a stand-up animation to finish. */
                continue;
            }
        }

        if (health(patient) > job->health || bleeding(patient) < job->bleeding) {
            /* A completed job can free a previously blocked approach. */
            memset(failed_doctors, 0, sizeof failed_doctors);
        } else if (grid(patient) == job->patient_tile) {
            failed_doctors[job->patient] |= 1u << doctor;
        }
        job->phase = Idle;
    }
}

static int more_urgent(const unsigned char *patient, const unsigned char *other)
{
    if (patient[Critical] != other[Critical]) return patient[Critical] > other[Critical];
    if (health(patient) != health(other)) return health(patient) < health(other);
    return bleeding(patient) > bleeding(other);
}

static int next_patient(const unsigned char *soldiers, unsigned int unavailable)
{
    int best = -1;
    for (int slot = 0; slot < MercCount; ++slot) {
        const unsigned char *patient = merc(soldiers, slot);
        if ((unavailable & (1u << slot)) || !needs_aid(patient) || patient[Attendants]) continue;
        if (best < 0 || more_urgent(patient, merc(soldiers, best))) best = slot;
    }
    return best;
}

typedef struct BandageRoute {
    int destination;
    int kit_slot;
    int blocker;
    unsigned int reserved;
} BandageRoute;

static int find_bandage_routes(const unsigned char *soldiers, int patient, unsigned int occupied,
                               BandageRoute routes[MercCount])
{
    int count = 0;
    unsigned int unavailable = occupied | failed_doctors[patient];
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        BandageRoute *route = &routes[doctor];
        route->reserved = 0;
        if ((unavailable & (1u << doctor)) || !can_give_aid(merc(soldiers, doctor)) ||
            GuestBandageMoving(doctor)) continue;
        int kit = GuestBandageKit(doctor);
        if (kit < 0) continue;
        int tile = GuestBandageFindTile(doctor, patient);
        int blocker = -1;
        unsigned int reserved = (1u << doctor) | (1u << patient);
        if (tile < 0) {
            unsigned int allowed = ((1u << AlliedCount) - 1u) &
                                   ~(occupied | reserved | crossed_blockers[patient][doctor]);
            if (!allowed) continue;
            int swap = GuestBandageFindSwapTile(doctor, patient, allowed);
            if (swap < 0) continue;
            blocker = swap >> 16;
            tile = swap & 0xffff;
            reserved |= 1u << blocker;
        }
        *route = (BandageRoute){ tile, kit, blocker, reserved };
        ++count;
    }
    return count;
}

/* The tactical squad is at most eight mercs. Count the simultaneous jobs each choice
 * leaves available, without assigning anyone as both doctor and patient. */
static int count_bandage_jobs(const BandageRoute routes[][MercCount], int rows,
                              unsigned int occupied, int destinations[MercCount], int used)
{
    if (!rows) return 0;
    int best = 0;
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        const BandageRoute *route = &routes[0][doctor];
        if (!route->reserved || (occupied & route->reserved)) continue;
        int i = 0;
        while (i < used && destinations[i] != route->destination) ++i;
        if (i < used) continue;
        destinations[used] = route->destination;
        int count = 1 + count_bandage_jobs(routes + 1, rows - 1, occupied | route->reserved,
                                           destinations, used + 1);
        if (count == rows) return count;
        if (count > best) best = count;
    }
    int skipped = count_bandage_jobs(routes + 1, rows - 1, occupied, destinations, used);
    return best > skipped ? best : skipped;
}

static unsigned int assign_doctor(const unsigned char *soldiers, int patient, unsigned int occupied, uint64_t now)
{
    BandageRoute routes[MercCount];
    int count = find_bandage_routes(soldiers, patient, occupied, routes);
    if (!count) return 0;

    BandageRoute other_routes[MercCount - 1][MercCount];
    int rows = 0;
    if (count > 1) {
        unsigned int considered = occupied | (1u << patient);
        int other;
        while ((other = next_patient(soldiers, considered)) >= 0) {
            considered |= 1u << other;
            if (find_bandage_routes(soldiers, other, occupied, other_routes[rows])) ++rows;
        }
    }

    int best = -1, best_followups = -1, best_distance = 0;
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        const BandageRoute *route = &routes[doctor];
        if (!route->reserved) continue;
        int destinations[MercCount] = { route->destination };
        int followups = count_bandage_jobs(other_routes, rows, route->reserved, destinations, 1);
        int distance = distance_to(grid(merc(soldiers, doctor)), route->destination);
        if (best >= 0 && followups <= best_followups) {
            if (followups < best_followups) continue;
            int needs_swap = route->blocker >= 0;
            int best_needs_swap = routes[best].blocker >= 0;
            if (needs_swap > best_needs_swap) continue;
            if (needs_swap == best_needs_swap && (distance > best_distance ||
                (distance == best_distance && merc(soldiers, doctor)[Medical] <= merc(soldiers, best)[Medical]))) continue;
        }
        best = doctor;
        best_followups = followups;
        best_distance = distance;
    }
    const BandageRoute *route = &routes[best];
    int destination = route->destination;
    int blocker = route->blocker;

    const unsigned char *wounded = merc(soldiers, patient);
    int start_tile = grid(merc(soldiers, best));
    BandageJob job = { Walking, patient, destination, grid(wounded), blocker, health(wounded), bleeding(wounded),
                       now, now, start_tile };
    int started;
    if (destination == start_tile && blocker >= 0) {
        job.phase = Crossed;
        started = cross_blocker(best, &job);
    } else if (destination == start_tile) {
        job.phase = Treating;
        started = GuestBandageTreat(best, patient, route->kit_slot);
    } else {
        started = GuestBandageWalk(best, destination);
    }
    if (!started) {
        failed_doctors[patient] |= 1u << best;
        return assign_doctor(soldiers, patient, occupied, now);
    }
    jobs[best] = job;
    return route->reserved;
}

enum { BandageTest = 1, DutyTest = 2 };

static int diagnostic_flags(void)
{
    static int flags = -1;
    if (flags < 0) {
        flags = getenv("JA_AB_TEST") ? BandageTest : 0;
        if (getenv("JA_DUTY_TEST")) flags |= DutyTest;
    }
    return flags;
}

/* JA_AB_LOG: the session's decisions to the log (tests). */
static int ab_log(void)
{
    static int on = -1;
    if (on < 0) on = getenv("JA_AB_LOG") != NULL || (diagnostic_flags() & BandageTest);
    return on;
}

static void ab_log_doctors(const unsigned char *soldiers, int patient)
{
    for (int doctor = 0; doctor < MercCount; ++doctor) {
        const unsigned char *medic = merc(soldiers, doctor);
        if (!medic[Active] || !medic[InSector]) continue;
        fprintf(stderr, "Auto-bandage: patient %d, doctor %d: health %d medical %d assignment %d aid %d attendants %d "
                        "can %d moving %d (tile %d, dest %d/%d, aid %d) kit %d route %d failed %d\n", patient, doctor, health(medic), medic[Medical],
                medic[Assignment], medic[AidAction], medic[Attendants], can_give_aid(medic), GuestBandageMoving(doctor),
                grid(medic), medic[0x120] | (medic[0x121] << 8), medic[0x12a] | (medic[0x12b] << 8), medic[AidAction],
                GuestBandageKit(doctor), GuestBandageFindTile(doctor, patient), (failed_doctors[patient] >> doctor) & 1);
    }
}

static int HostAutoBandageTick(const unsigned char *soldiers, int sector, int safe)
{
    if (guest_ab_active && ab_log() && (safe < 0 || sector != active_sector))
        fprintf(stderr, "Auto-bandage: cancelled (safe %d, sector %d, active sector %d)\n", safe, sector, active_sector);
    if (guest_ab_active && (safe < 0 || sector != active_sector)) HostAutoBandageCancel();
    if (pending_sector >= 0 && pending_sector != sector) pending_sector = -1;
    if (safe <= 0) return 0;

    if (pending_sector == sector) {
        pending_sector = -1;
        if (next_patient(soldiers, 0) >= 0) {
            for (int doctor = 0; doctor < MercCount; ++doctor) {
                if (can_give_aid(merc(soldiers, doctor)) && GuestBandageKit(doctor) >= 0) {
                    offered_sector = sector;
                    return 1;
                }
            }
        }
    }
    if (!guest_ab_active) return 0;

    uint64_t now = HostOsCounter();
    uint64_t frequency = HostOsCounterFrequency();
    update_jobs(soldiers, now, frequency);
    unsigned int occupied = occupied_slots();
    if (occupied && now - last_assignment < frequency / 8) return 0;
    last_assignment = now;

    unsigned int considered = 0;
    int patient;
    while ((patient = next_patient(soldiers, occupied | considered)) >= 0) {
        considered |= 1u << patient;
        unsigned int got = assign_doctor(soldiers, patient, occupied, now);
        if (ab_log()) {
            fprintf(stderr, "Auto-bandage: patient %d (health %d, bleeding %d, critical %d): %s\n", patient,
                    health(merc(soldiers, patient)), bleeding(merc(soldiers, patient)), merc(soldiers, patient)[Critical],
                    got ? "a doctor is on the way" : "no doctor");
            if (!got) ab_log_doctors(soldiers, patient);
        }
        occupied |= got;
    }
    if (!occupied && ab_log()) fprintf(stderr, "Auto-bandage: nothing to do, ends (patients considered %#x)\n", considered);
    if (!occupied) HostAutoBandageCancel();
    return 0;
}

/* ---- the game's side ----------------------------------------------------------------------------
 *
 * Translated from the assembly of patch-autobandage-actions.ps1 and patch-autobandage-popup.ps1.
 * Each bridge works on the registers the assembly had (HookRegs g: pushad / popad became a copy),
 * so that every game routine is called with the registers it was called with before; the first
 * registers are those of the hook that runs (ab_regs). A tile is a map cell 0..3135 (56 x 56). */

GUEST_LABEL(loc_100958);   /* soldier record address per slot (dword) */
GUEST_LABEL(loc_100A1D);   /* per map cell (8 bytes): occupant slot (bits 0-6), gas (bit 7) */
GUEST_LABEL(loc_284F50);   /* the pathfinder's route table: link word, direction byte */
GUEST_LABEL(loc_284F52);
GUEST_LABEL(loc_92DCB);    /* turn-based combat */
GUEST_LABEL(loc_92DCC);    /* the tactical screen is up */
GUEST_LABEL(loc_92DE1);
GUEST_LABEL(loc_22A039);   /* the current sector */
GUEST_LABEL(loc_22979D);   /* per sector (9 bytes): enemies left */
GUEST_LABEL(loc_22A129);
GUEST_LABEL(loc_9300C);
GUEST_LABEL(loc_222B50);   /* the item on the pointer */
GUEST_LABEL(loc_284F28);
GUEST_LABEL(loc_229E00);
GUEST_LABEL(loc_229E04);
GUEST_LABEL(loc_FA958);    /* the soldier records (0x200 bytes each) */
GUEST_LABEL(loc_908E4);    /* q_mark.pcc */
GUEST_LABEL(loc_278A0);    /* the tactical exit prompt's dialog (Yes = 1) */
GUEST_LABEL(loc_15A24);    /* tile distance, including diagonals */
GUEST_LABEL(loc_15E50);    /* tile -> y */
GUEST_LABEL(loc_15E6C);    /* tile -> x */
GUEST_LABEL(loc_58760);    /* line of sight between two points */
GUEST_LABEL(loc_72578);    /* a route to the tile exists (probe, keeps the merc's route) */
GUEST_LABEL(loc_40810);    /* pathfinder (ebx 0x6163: returns the route's first step) */
GUEST_LABEL(loc_47010);    /* direction -> tile offset */
GUEST_LABEL(loc_23944);    /* level / passability of a tile */
GUEST_LABEL(loc_2395C);    /* clear a tile's occupant */
GUEST_LABEL(loc_1C608);    /* move order */
GUEST_LABEL(loc_1EE84);    /* the merc stands still */
GUEST_LABEL(loc_4A464);    /* the slot is locked */
GUEST_LABEL(loc_151BC);    /* kit points across the stack */
GUEST_LABEL(loc_17C88);    /* the merc's equipment changed */
GUEST_LABEL(loc_284F11);  /* selected tactical slot */
GUEST_LABEL(loc_55FD8);    /* draw the tactical inventory bar */
GUEST_LABEL(loc_3D750);    /* start first aid */
GUEST_LABEL(loc_3DDB8);
GUEST_LABEL(loc_3D98C);    /* stop first aid */
GUEST_LABEL(loc_197D8);    /* stop moving */
GUEST_LABEL(loc_56210);    /* the merc's full action points */
GUEST_LABEL(loc_15260);    /* one step of first aid */
GUEST_LABEL(loc_5616C);    /* key waiting? */
GUEST_LABEL(loc_560F4);    /* read key */

enum { AidTileLimit = 3136, AidNoTile = 0xc41 };
#define AB_SOLDIER(slot) G32(GL(loc_100958) + 4u * (uint32_t)(slot))

static HookRegs ab_regs;   /* the registers of the hook that runs */
static const int32_t ab_neighbours[4] = { -56, -1, 1, 56 };

static void ab_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

/* autobandage_doctor_ready: esi = field merc; nonzero when present and able to administer aid. */
static uint32_t ab_doctor_ready(uint32_t s)
{
    if (!G8(s + 0x182) || !G8(s + 0x138) || G8(s + 0x194) || G8(s + 0x17e) || G8(s + 0x188)) return 0;
    if (GS8(s + 0x183) < 15 || !G8(s + 0x18e)) return 0;
    return 1;
}

/* autobandage_patient_ready: edi = field merc. The native start test accepts bleeding or the
 * critical flag. */
static uint32_t ab_patient_ready(uint32_t s)
{
    if (!G8(s + 0x182) || !G8(s + 0x138) || G8(s + 0x194) || G8(s + 0x188)) return 0;
    if (GS8(s + 0x183) <= 0) return 0;
    return G8(s + 0x185) || G8(s + 0x186) == 1;
}

/* autobandage_adjacent: esi = doctor, edi = patient, eax = candidate tile. Requires the same
 * cardinal approach as native item use, with a clear ray. Returns eax; the other registers are
 * kept (pushad / popad). */
static uint32_t ab_adjacent(const HookRegs *in)
{
    HookRegs g = *in;
    g.ebp = g.eax;
    g.edx = G16(g.edi + 0x114);
    if (g.eax >= AidTileLimit || g.edx >= AidTileLimit) return 0;
    if (g.esi == g.edi) return g.ebp == g.edx;
    g.eax -= g.edx;
    if (g.eax != (uint32_t)-56 && g.eax != 56) {
        if (g.eax != 1 && g.eax != (uint32_t)-1) return 0;
        g.eax = g.ebp;
        ab_call(&g, GL(loc_15A24));
        if (g.eax != 1) return 0;
    }
    /* .check_ray: do not use the attack penetration fallback (0) */
    uint32_t args[5];
    args[4] = G8(g.edi + 0x17a);
    args[3] = 8;
    args[2] = 0;
    g.eax = G16(g.edi + 0x114);
    ab_call(&g, GL(loc_15E6C));
    args[1] = g.eax;
    g.eax = G16(g.edi + 0x114);
    ab_call(&g, GL(loc_15E50));
    args[0] = g.eax;
    g.eax = g.ebp;
    ab_call(&g, GL(loc_15E6C));
    g.ebx = g.eax;
    g.eax = g.ebp;
    ab_call(&g, GL(loc_15E50));
    g.edx = g.eax;
    g.ecx = g.ebp;
    g.eax = g.esi;
    host_guest_call(&g, GL(loc_58760), 5, args);
    return g.eax;
}

/* autobandage_tile_reserved: esi = doctor, eax = tile. Rejects destinations claimed by another
 * allied soldier. No register changes. */
static int ab_tile_reserved(uint32_t doctor, uint32_t tile)
{
    for (uint32_t slot = 0; slot < AlliedCount; ++slot) {
        uint32_t s = AB_SOLDIER(slot);
        if (s == doctor || !G8(s + 0x182) || !G8(s + 0x138) || GS8(s + 0x183) <= 0) continue;
        if ((uint16_t)tile == G16(s + 0x12a) || (uint16_t)tile == G16(s + 0x120)) return 1;
    }
    return 0;
}

/* autobandage_reachable: eax = doctor, edx = destination. The engine can plan through friendly
 * occupants that would stop the doctor on arrival; inspect the same native route before relying
 * on it for an uninterrupted walk. ebx, esi, edi are kept; eax is the result. */
static void ab_reachable(HookRegs *g)
{
    uint32_t ebx = g->ebx, esi = g->esi, edi = g->edi;
    g->esi = g->eax;
    g->edi = g->edx;
    ab_call(g, GL(loc_72578));
    if (!(g->eax & 0xffu)) goto blocked;
    g->eax = g->esi;
    g->edx = g->edi;
    g->ebx = 0x6163;
    ab_call(g, GL(loc_40810));
    if (!g->eax) goto blocked;
    g->ebx = g->eax;
    g->edi = G16(g->esi + 0x114);
    do {
        g->eax = (uint32_t)G8(GL(loc_284F52) + g->ebx * 4u) + 1u;
        ab_call(g, GL(loc_47010));
        g->edi += g->eax;
        g->eax = g->edi;
        ab_call(g, GL(loc_23944));
        if ((g->eax & 0xffu) < 0x30) goto blocked;
        g->ebx = G16(GL(loc_284F50) + g->ebx * 4u);
    } while (g->ebx);
    g->eax = 1;
    goto done;
blocked:
    g->eax = 0;
done:
    g->ebx = ebx;
    g->esi = esi;
    g->edi = edi;
}

/* int GuestBandageFindTile(int doctor, int patient). Tie-break in N/W/E/S order. loc_72578
 * probes without replacing his route. */
static int ab_find_tile(HookRegs g, int doctor, int patient)
{
    uint32_t result = (uint32_t)-1, best, tile;
    if ((uint32_t)doctor >= 8 || (uint32_t)patient >= 8) return (int)result;
    g.eax = (uint32_t)doctor;
    g.edx = (uint32_t)patient;
    g.esi = AB_SOLDIER(doctor);
    g.edi = AB_SOLDIER(patient);
    if (!(g.eax = ab_doctor_ready(g.esi))) return (int)result;
    if (!(g.eax = ab_patient_ready(g.edi))) return (int)result;
    g.eax = G16(g.esi + 0x114);
    if ((g.eax = ab_adjacent(&g)) != 0) return (int)G16(g.esi + 0x114);
    best = 112;
    for (uint32_t i = 0; i < 4; ++i) {
        g.ecx = i;
        g.eax = G16(g.edi + 0x114) + (uint32_t)ab_neighbours[i];
        if (g.eax >= AidTileLimit) continue;
        tile = g.eax;
        if (ab_tile_reserved(g.esi, g.eax)) continue;
        if ((g.eax = ab_adjacent(&g)) == 0) continue;
        g.eax = G16(g.esi + 0x114);
        g.edx = tile;
        ab_call(&g, GL(loc_15A24));
        if (g.eax >= best) continue;
        g.ebp = g.eax;
        g.edx = tile;
        g.eax = g.esi;
        ab_reachable(&g);
        if (!(g.eax & 0xffu)) continue;
        result = tile;
        best = g.ebp;
    }
    return (int)result;
}

static int GuestBandageFindTile(int doctor, int patient)
{
    return ab_find_tile(ab_regs, doctor, patient);
}


/* ---- merc swaps (patch-swap-mercs.ps1) ------------------------------------------------------
 *
 * X already invokes the native exchange loc_40568 (two adjacent actors change places). The hooks
 * check that the exchange is a legal step in both directions, animate both steps together, then
 * commit the native exchange. Translated from the assembly of patch-swap-mercs.ps1, register by
 * register (HookRegs g), like the bridges above; swap_pair is shared with the medics
 * (GuestBandageSwap). What stayed in the listing: the turn-based gate of loc_406F9, the AP debit
 * entry swap_mercs_charge (it enters loc_329BC after its raw-AP cap) and the one-step test of the
 * pathfinder's route swap_mercs_path_result (in loc_40810's frame). */

GUEST_LABEL(loc_92DDF);    /* view: 0 none, 1 map with portraits at the side, ... */
GUEST_LABEL(loc_92E4F);
GUEST_LABEL(loc_92DCE);
GUEST_LABEL(loc_284F1B);   /* pointer mode: 1 = movement */
GUEST_LABEL(loc_22A46C);   /* key modifiers (Shift, Alt, Ctrl: 0x30f) */
GUEST_LABEL(loc_229CB8);   /* map area in the frame: left, top, right, bottom */
GUEST_LABEL(loc_229CC4);
GUEST_LABEL(loc_229CD8);
GUEST_LABEL(loc_229CDC);
GUEST_LABEL(loc_67C0C);    /* the pointer is inside a rectangle */
GUEST_LABEL(loc_23538);    /* a tile can be stood on (> 0) */
GUEST_LABEL(loc_23760);
GUEST_LABEL(loc_23530);
GUEST_LABEL(loc_23A10);    /* outside water or on a bridge */
GUEST_LABEL(loc_40568);    /* the native exchange */
GUEST_LABEL(loc_52560);    /* direction from one point to another */
GUEST_LABEL(loc_176C8);    /* redraw */
GUEST_LABEL(loc_92EFC);    /* the game's millisecond counter */
GUEST_LABEL(loc_195A0);    /* start a move using the route in the soldier's path buffer */
GUEST_LABEL(loc_109BD8);   /* one byte per step in each soldier's route */
GUEST_LABEL(loc_92FB6);    /* native direction offsets, as read by loc_47010 */
extern unsigned char guest_anim_scripts[];   /* host-mods-crouch.c */

/* swap_mercs_idle: eax = actor; 1 if standing or crouched with no active or pending order.
 * Changes ecx as the assembly did. */
static void swap_idle(HookRegs *g)
{
    uint32_t a = g->eax;
    g->eax = 0;
    if (!G8(a + 0x182) || !G8(a + 0x138) || GS8(a + 0x183) < 15 || !G8(a + 0x18a) || G8(a + 0x17e) ||
        G8(a + 0x188) || G8(a + 0x1b9) || G16(a + 0x12a) < 0xc40 || G16(a + 0x120) < 0xc40 ||
        G8(a + 0x1a6) || G8(a + 0x1d1) || G8(a + 0x1f6)) return;
    g->ecx = (g->ecx & 0xffff0000u) | G16(a + 0x114);
    if ((uint16_t)g->ecx != G16(a + 0x124)) return;
    g->ecx = G8(a + 0x1f3);
    g->eax = (uint32_t)G16(a + g->ecx * 2u + 0x1e8) - 4u <= 1u;
}

/* swap_mercs_corner: eax, edx = adjacent tiles. A diagonal must have at least one clear side.
 * Returns eax; ebx, esi, edi are kept. */
static void swap_corner(HookRegs *g)
{
    uint32_t ebx = g->ebx, esi = g->esi, edi = g->edi;
    g->ebx = 56;
    g->esi = g->edx;
    g->edx = g->eax % 56u;
    g->eax = g->eax / 56u;
    g->edi = g->eax;
    g->ecx = g->edx;
    g->edx = g->esi % 56u;
    g->eax = g->esi / 56u;
    if (g->eax == g->edi || g->edx == g->ecx) goto open;
    g->esi = g->eax * 56u + g->ecx;      /* destination row, source column */
    g->eax = g->edi * 56u + g->edx;      /* source row, destination column */
    ab_call(g, GL(loc_23538));
    if ((int32_t)g->eax > 0) goto open;
    g->eax = g->esi;
    ab_call(g, GL(loc_23538));
    if ((int32_t)g->eax > 0) goto open;
    g->eax = 0;
    goto done;
open:
    g->eax = 1;
done:
    g->ebx = ebx;
    g->esi = esi;
    g->edi = edi;
}

/* swap_mercs_can_step: eax = actor, edx = the other actor's tile. Ignores its occupant for the
 * terrain check only; the pathfinder already permits an occupied destination. Returns eax; ebx,
 * esi, edi are kept. */
static void swap_can_step(HookRegs *g)
{
    uint32_t ebx = g->ebx, esi = g->esi, edi = g->edi;
    g->esi = g->eax;
    g->edi = g->edx;
    g->ebx = G8(GL(loc_100A1D) + g->edi * 8u);
    if ((g->ebx & 0x80u) && G8(g->esi + 0x24) != 0x28) goto no_step;   /* gas; the native gas mask check */
    g->eax = g->edi;
    ab_call(g, GL(loc_2395C));
    g->eax = g->edi;
    ab_call(g, GL(loc_23538));
    G8(GL(loc_100A1D) + g->edi * 8u) = (uint8_t)g->ebx;
    if ((int32_t)g->eax <= 0) goto no_step;
    g->edx = 0;
    g->eax = g->edi;
    ab_call(g, GL(loc_23760));
    g->edx = (g->edx & 0xffffff00u) | (g->eax & 0xffu);
    g->eax = g->edi;
    ab_call(g, GL(loc_23530));
    ab_call(g, GL(loc_23A10));
    if (g->eax & 0xffu) goto no_step;
    g->eax = g->esi;
    g->edx = g->edi;
    g->ebx = 0x6162;                   /* require a single step, without writing a movement order */
    ab_call(g, GL(loc_40810));
    goto done;
no_step:
    g->eax = 0;
done:
    g->ebx = ebx;
    g->esi = esi;
    g->edi = edi;
}

/* swap_mercs_pair: esi and edi are the actors. eax = 1 only if the native exchange commits.
 * Shared by the tactical X command and the post-combat medic. Changes registers as the assembly
 * did (no pushad there). */
static void swap_pair(HookRegs *g, int walking)
{
    g->ebx = G16(g->edi + 0x114);
    if (g->ebx >= 0xc40) goto failed;
    g->eax = g->ebx;
    ab_call(g, GL(loc_23944));
    if ((uint8_t)g->eax != G8(g->edi + 0x17a)) goto failed;
    g->ebp = G16(g->esi + 0x114);
    if (g->ebp >= 0xc40) goto failed;
    g->eax = g->ebp;
    ab_call(g, GL(loc_23944));
    if ((uint8_t)g->eax != G8(g->esi + 0x17a)) goto failed;
    g->eax = g->ebp;
    g->edx = g->ebx;
    ab_call(g, GL(loc_15A24));         /* tile distance, including diagonals */
    if (g->eax != 1) goto failed;
    if (!walking) {
        g->eax = g->esi;
        swap_idle(g);
        if (!g->eax) goto failed;
    }
    g->eax = g->edi;
    swap_idle(g);
    if (!g->eax) goto failed;
    g->eax = g->ebp;
    g->edx = g->ebx;
    swap_corner(g);
    if (!g->eax) goto failed;
    g->eax = g->esi;
    g->edx = g->ebx;
    swap_can_step(g);
    if (!g->eax) goto failed;
    g->eax = g->edi;
    g->edx = g->ebp;
    swap_can_step(g);
    if (!g->eax) goto failed;
    g->eax = g->esi;
    g->edx = g->ebx;
    ab_call(g, GL(loc_40568));
    g->eax = (uint16_t)g->ebx == G16(g->esi + 0x114);
    return;
failed:
    g->eax = 0;
}

/* swap_mercs_key, at loc_13F06 (X): eax = selected merc, edx = the hovered tile from the
 * tactical input handler. No register changes. */
void HookSwapKey(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    if (!G8(GL(loc_92DCC)) || !G8(GL(loc_92DDF)) || G8(GL(loc_92E4F)) || G8(GL(loc_92DCE)) ||
        G8(GL(loc_92DE1))) return;
    if (G8(GL(loc_284F1B)) != 1) return;                 /* movement cursor */
    if (G16(GL(loc_22A46C)) & 0x30f) return;             /* Shift, Alt or Ctrl */
    g.esi = g.eax;
    g.ebp = g.edx;
    if (g.ebp >= 0xc40) return;
    g.ecx = G32(GL(loc_229CDC));
    g.ebx = G32(GL(loc_229CD8));
    g.edx = G32(GL(loc_229CC4));
    g.eax = G32(GL(loc_229CB8));
    ab_call(&g, GL(loc_67C0C));                          /* pointer is over the tactical map */
    if (!g.eax) return;
    g.eax = g.ebp;
    ab_call(&g, GL(loc_23944));
    g.eax &= 0xffu;
    if (g.eax >= AlliedCount) return;
    g.edi = AB_SOLDIER(g.eax);
    if (g.edi == g.esi || (uint16_t)g.ebp != G16(g.edi + 0x114)) return;
    swap_pair(&g, 0);
}

enum { SwapRouteSteps = 80 };

const char *HostSettingText(const char *key); /* host-mods-options.c */
int HostGroupMember(uint32_t slot);
int HostGroupMovePartners(unsigned mover, unsigned blocker, uint16_t goal);
void HostGroupResetMoves(void);

static int move_swaps_enabled(void)
{
    if (G8(GL(loc_92DCB)) || guest_ab_active) return 0;
    const char *text = HostSettingText("autoSwap");
    return !text || !(*text == '0' || *text == 'f');
}

typedef struct SwapOccupant {
    uint16_t tile;
    uint8_t occupant;
} SwapOccupant;

/* Hide idle allies for a path probe. Terrain, gas and the positions of moving
 * units stay visible to the pathfinder. Every saved entry is restored before moving. */
static int swap_hide_allies(SwapOccupant saved[AlliedCount], unsigned allowed)
{
    int hidden = 0;
    for (unsigned slot = 0; slot < AlliedCount; ++slot) {
        saved[slot].tile = AidTileLimit;
        if (!(allowed & (1u << slot))) continue;
        HookRegs g = { .eax = AB_SOLDIER(slot) };
        uint16_t tile = G16(g.eax + Grid);
        if (tile >= AidTileLimit) continue;
        uint32_t cell = GL(loc_100A1D) + tile * 8u;
        uint8_t occupant = G8(cell);
        if ((occupant & 0x7fu) != slot) continue;
        swap_idle(&g);
        if (!g.eax) continue;
        saved[slot] = (SwapOccupant){ tile, occupant };
        G8(cell) = (uint8_t)((occupant & 0x80u) | 0x40u);
        ++hidden;
    }
    return hidden;
}

static void swap_restore_allies(const SwapOccupant saved[AlliedCount])
{
    for (unsigned slot = 0; slot < AlliedCount; ++slot)
        if (saved[slot].tile < AidTileLimit)
            G8(GL(loc_100A1D) + saved[slot].tile * 8u) = saved[slot].occupant;
}

/* At the move confirmation prompt, the pathfinder has already filled the
 * selected merc's route. A planned exchange commits the original click.
 * The movement hook still checks the exchange when the merc reaches it. */
void HookSwapConfirmMove(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, 1);
    if (!move_swaps_enabled()) return;
    uint32_t mover = r->ebp, goal = r->eax;
    unsigned slot = G8(mover + 0x17a), count = G16(mover + 0xd4);
    int tile = G16(mover + Grid);
    if (slot >= AlliedCount || goal >= AidTileLimit ||
        tile >= AidTileLimit || !count || count > SwapRouteSteps) return;

    uint32_t route = GL(loc_109BD8) + slot * SwapRouteSteps;
    for (unsigned step = 0; step < count; ++step) {
        unsigned direction = G8(route + step);
        if (direction >= 8) return;
        tile += GS16(GL(loc_92FB6) + 2u * (direction + 2u));
        if ((unsigned)tile >= AidTileLimit || (unsigned)tile == goal) return;
        unsigned occupant = G8(GL(loc_100A1D) + (unsigned)tile * 8u) & 0x7fu;
        if (occupant >= 48 || occupant == slot) continue;
        if (occupant >= AlliedCount || (HostGroupMember(slot) && HostGroupMember(occupant))) return;
        HookRegs blocker = { .eax = AB_SOLDIER(occupant) };
        if (!blocker.eax || G16(blocker.eax + Grid) != tile) return;
        swap_idle(&blocker);
        if (blocker.eax) {
            r->eax = 1;
            hook_set_flag(r, HOOK_ZF, 0);
        }
        return;
    }
}

/* The next movement step was refused before any position or AP changed.
 * The native exchange clears orders, so resume the unconsumed portion of
 * this move after crossing. Treat the exchange as the entire step. */
void HookSwapBlockedStep(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, 0);
    if (!move_swaps_enabled()) return;
    uint32_t mover = r->esi, tile = r->edi;
    uint16_t goal = G16(mover + 0x120), count = G16(mover + 0xd4);
    uint8_t step = G8(mover + 0x1af), slot = G8(mover + 0x17a);
    if (slot >= AlliedCount || !G8(mover + Active) || !G8(mover + InSector) ||
        GS8(mover + Health) < ConsciousHealth ||
        !G8(mover + 0x18a) || G8(mover + 0x188) || G8(mover + 0x1d1) ||
        tile >= AidTileLimit || goal >= AidTileLimit || tile == goal ||
        count == 0 || step >= SwapRouteSteps || count > (unsigned)SwapRouteSteps - step) return;
    unsigned blocker = G8(GL(loc_100A1D) + tile * 8u) & 0x7fu;
    if (blocker >= AlliedCount || blocker == slot || HostGroupMovePartners(slot, blocker, goal)) return;
    uint8_t move_style = G8(mover + 0x1a8), reverse = G8(mover + 0x196);
    HookRegs g = *r;
    g.esi = mover;
    g.edi = AB_SOLDIER(blocker);
    swap_pair(&g, 1);
    if (!g.eax) return;
    G16(mover + 0xd4) = count - 1;
    G8(mover + 0x1af) = step + 1;
    G8(mover + 0x1a8) = move_style;
    G8(mover + 0x196) = reverse;
    G8(mover + 0x1fa) = count > 1;   /* Replan if this was the last step of a truncated route. */
    g.eax = mover;
    g.edx = goal;
    ab_call(&g, GL(loc_195A0));
    hook_set_flag(r, HOOK_ZF, 1);
}

/* swap_mercs_walk, in the native exchange after the AP debit: esi, edi are the two stationary
 * actors. Their cells stay occupied until the animation finishes; only the draw positions and
 * walk poses change, so the two sprites can cross in either direction without exposing a free
 * cell or disturbing either actor's route. State 21 begins with ten display frames, before the
 * script's loop command: the existing sprites and renderer, one pose per 30 ms tick. Each
 * intermediate point is computed from the original endpoints. No register changes. */
void HookSwapWalk(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    uint32_t a = g.esi, b = g.edi;
    uint32_t a_point = G32(a + 0x116), b_point = G32(b + 0x116);
    uint32_t a_script = G32(a + 0x90), b_script = G32(b + 0x90);
    g.eax = a_point & 0xffffu;
    g.edx = a_point >> 16;
    g.ebx = b_point & 0xffffu;
    g.ecx = b_point >> 16;
    ab_call(&g, GL(loc_52560));
    uint8_t direction = (uint8_t)g.eax;
    G8(a + 0x1a1) = direction;
    G8(a + 0x1a2) = direction;
    direction = (uint8_t)(((direction + 3) & 7) + 1);
    G8(b + 0x1a1) = direction;
    G8(b + 0x1a2) = direction;
    g.eax = (g.eax & 0xffffff00u) | direction;
    g.ebx = 0;
    do {
        g.eax = guest_addr(guest_anim_scripts) + 21u * 80u + g.ebx * 2u;
        G32(a + 0x90) = g.eax;
        G32(b + 0x90) = g.eax;
        ++g.ebx;
        for (int axis = 0; axis < 2; ++axis) {
            /* .offset: (other - own) * frame / 10, signed */
            int32_t delta = (int32_t)((b_point >> (16 * axis)) & 0xffffu) - (int32_t)((a_point >> (16 * axis)) & 0xffffu);
            int32_t product = delta * (int32_t)g.ebx;
            g.eax = (uint32_t)(product / 10);
            g.edx = (uint32_t)(product % 10);
            g.ecx = 10;
            G16(a + 0x116 + 2u * axis) = (uint16_t)(G16(a + 0x116 + 2u * axis) + (uint16_t)g.eax);
            G16(b + 0x116 + 2u * axis) = (uint16_t)(G16(b + 0x116 + 2u * axis) - (uint16_t)g.eax);
        }
        g.eax = 1;
        ab_call(&g, GL(loc_176C8));
        uint32_t start = G32(GL(loc_92EFC));
        do {
            host_guest_checkpoint(&g);   /* where the assembly had a timer checkpoint */
            g.eax = G32(GL(loc_92EFC)) - start;
        } while (g.eax < 30);
        G32(a + 0x116) = a_point;
        G32(b + 0x116) = b_point;
    } while (g.ebx < 10);
    G32(a + 0x90) = a_script;
    G32(b + 0x90) = b_script;
}

/* int GuestBandageFindSwapTile(int doctor, int patient, unsigned allowed). Only the pathfinder
 * sees allied occupants as absent. Copy the first obstruction and its predecessor, then put the
 * map back before any order. Returns blocker slot << 16 | tile, or -1. */
static int GuestBandageFindSwapTile(int doctor, int patient, unsigned int allowed)
{
    HookRegs g = ab_regs;
    SwapOccupant saved[AlliedCount];
    uint32_t result = (uint32_t)-1, node, current;
    g.eax = (uint32_t)doctor;
    g.esi = AB_SOLDIER(doctor);
    if (!swap_hide_allies(saved, allowed)) return -1;
    g.eax = (uint32_t)ab_find_tile(g, doctor, patient);
    if ((int32_t)g.eax < 0) goto restore;
    g.edx = g.eax;
    g.eax = g.esi;
    g.ebx = 0x6163;
    ab_call(&g, GL(loc_40810));
    if (!g.eax) goto restore;
    node = g.eax;
    current = G16(g.esi + 0x114);
    for (;;) {
        g.ecx = node;
        g.eax = (uint32_t)G8(GL(loc_284F52) + g.ecx * 4u) + 1u;
        ab_call(&g, GL(loc_47010));
        g.eax += current;
        for (g.ebx = 0; g.ebx < AlliedCount; ++g.ebx) {
            if (saved[g.ebx].tile < AidTileLimit && (uint16_t)g.eax == saved[g.ebx].tile) {
                g.ebx = (g.ebx << 16) | current;
                result = g.ebx;
                goto restore;
            }
        }
        current = g.eax;
        g.ecx = G16(GL(loc_284F50) + g.ecx * 4u);
        node = g.ecx;
        if (!g.ecx) break;
    }
restore:
    swap_restore_allies(saved);
    g.ebx = result;
    if ((int32_t)g.ebx < 0 || (uint16_t)g.ebx == G16(g.esi + 0x114)) return (int)g.ebx;
    g.edx = g.ebx & 0xffffu;
    g.eax = g.esi;
    ab_reachable(&g);
    if (g.eax & 0xffu) return (int)g.ebx;
    return -1;
}

/* int GuestBandageSwap(int doctor, int blocker). Only used in clear sectors. */
static int GuestBandageSwap(int doctor, int blocker)
{
    HookRegs g = ab_regs;
    g.eax = 0;
    if (G8(GL(loc_92DCB))) return 0;
    g.ecx = (uint32_t)doctor;
    g.edx = (uint32_t)blocker;
    if (g.ecx >= MercCount || g.edx >= AlliedCount || g.ecx == g.edx) return 0;
    g.esi = AB_SOLDIER(g.ecx);
    g.edi = AB_SOLDIER(g.edx);
    swap_pair(&g, 0);
    return (int)g.eax;
}

/* int GuestBandageWalk(int doctor, int tile). Zero arguments bypass safety confirmation, group
 * movement and alternate gaits. */
static int GuestBandageWalk(int doctor, int tile)
{
    HookRegs g = ab_regs;
    uint32_t args[4] = { 0, 0, 0, 0 };
    g.eax = (uint32_t)doctor;
    g.edx = (uint32_t)tile;
    if (g.eax >= 8 || g.edx >= AidTileLimit) return 0;
    g.esi = AB_SOLDIER(g.eax);
    if (!(g.eax = ab_doctor_ready(g.esi))) return 0;
    if (G8(g.esi + 0x1b9)) return 0;
    g.eax = g.edx;
    if (ab_tile_reserved(g.esi, g.eax)) return 0;
    g.eax = g.esi;
    ab_reachable(&g);
    if (!(g.eax & 0xffu)) return 0;
    g.edx = (uint32_t)tile;
    g.eax = g.esi;
    g.ebx = 0;
    g.ecx = 0;
    host_guest_call(&g, GL(loc_1C608), 4, args);
    return (int)g.eax;
}

/* int GuestBandageMoving(int doctor). Includes a step still finishing in the destination. */
/* The merc stands still (loc_1EE84), whatever destination he may still have. */
static int GuestBandageStanding(int doctor)
{
    HookRegs g = ab_regs;
    if ((uint32_t)doctor >= 8) return 1;
    g.edx = 0;
    g.eax = AB_SOLDIER(doctor);
    if (!G8(g.eax + 0x182)) return 1;
    ab_call(&g, GL(loc_1EE84));
    return g.eax != 0;
}

static int GuestBandageMoving(int doctor)
{
    HookRegs g = ab_regs;
    g.edx = 0;
    g.eax = (uint32_t)doctor;
    if (g.eax >= 8) return 0;
    g.eax = AB_SOLDIER(g.eax);
    if (G16(g.eax + 0x12a) < AidTileLimit || G16(g.eax + 0x120) < AidTileLimit) return 1;
    ab_call(&g, GL(loc_1EE84));
    return g.eax ? 0 : 1;
}

/* autobandage_kit_usable: esi = doctor, edx = slot. loc_151BC sums conditions across the kit
 * stack. Returns eax (callers test its sign); edx comes back as the routines leave it. */
static void ab_kit_usable(HookRegs *g)
{
    if (g->edx >= 7) {
        uint32_t slot = g->edx;
        g->eax = g->esi;
        ab_call(g, GL(loc_4A464));
        g->edx = slot;
        if (g->eax) { g->eax = 0; return; }
    }
    uint8_t item = G8(g->esi + g->edx * 12u);
    if (item != 73 && item != 74) { g->eax = 0; return; }
    g->eax = g->esi;
    ab_call(g, GL(loc_151BC));
}

/* int GuestBandageKit(int doctor). Prefers an already-equipped kit. */
static int GuestBandageKit(int doctor)
{
    HookRegs g = ab_regs;
    g.eax = (uint32_t)doctor;
    if (g.eax >= 8) return -1;
    g.esi = AB_SOLDIER(g.eax);
    if (!(g.eax = ab_doctor_ready(g.esi))) return -1;
    g.edx = 0;
    do {
        uint32_t slot = g.edx;
        ab_kit_usable(&g);
        g.edx = slot;
        if ((int32_t)g.eax > 0) return (int)g.edx;
        ++g.edx;
        if (g.edx == 2) g.edx = 7;
    } while (g.edx < 12);
    return -1;
}

/* autobandage_swap_kit: esi = doctor, ebp = kit slot address; exchanges the two 12-byte item
 * records (eax and edx keep the last words, as in the assembly). */
static void ab_swap_kit(HookRegs *g)
{
    for (uint32_t i = 0; i < 12; i += 4) {
        g->eax = G32(g->esi + i);
        g->edx = G32(g->ebp + i);
        G32(g->esi + i) = g->edx;
        G32(g->ebp + i) = g->eax;
    }
}

/* int GuestBandageTreat(int doctor, int patient, int kit_slot). Validates current positions, then
 * exchanges complete inventory records and starts the stock animation and ongoing treatment. */
static int GuestBandageTreat(int doctor, int patient, int kit_slot)
{
    HookRegs g = ab_regs;
    g.eax = (uint32_t)doctor;
    g.edx = (uint32_t)patient;
    if (g.eax >= 8 || g.edx >= 8) return 0;
    g.esi = AB_SOLDIER(g.eax);
    g.edi = AB_SOLDIER(g.edx);
    if (!(g.eax = ab_doctor_ready(g.esi))) return 0;
    if (!(g.eax = ab_patient_ready(g.edi))) return 0;
    if (G8(g.esi + 0x1b9) || G8(g.edi + 0x1ca)) return 0;
    g.eax = g.esi;
    ab_call(&g, GL(loc_1EE84));
    if (!g.eax) return 0;
    g.eax = G16(g.esi + 0x114);
    if (!(g.eax = ab_adjacent(&g))) return 0;
    g.eax = G16(g.edi + 0x114);
    ab_call(&g, GL(loc_23944));
    if ((uint8_t)g.eax != G8(g.edi + 0x17a)) return 0;
    g.edx = (uint32_t)kit_slot;
    if (g.edx >= 12 || (g.edx >= 2 && g.edx < 7)) return 0;
    {
        uint32_t slot = g.edx;
        ab_kit_usable(&g);
        g.edx = slot;
    }
    if ((int32_t)g.eax <= 0) return 0;
    g.ebp = 0;
    if (g.edx) {
        g.ebp = g.esi + g.edx * 12u;
        ab_swap_kit(&g);
        g.eax = g.esi;
        ab_call(&g, GL(loc_17C88));
    }
    g.eax = g.esi;
    g.edx = G16(g.edi + 0x114);
    g.ebx = g.esi == g.edi ? 6 : 5;
    ab_call(&g, GL(loc_3D750));
    g.eax = g.esi;
    if (G8(g.esi + 0x1b9) >= 5) {
        g.edx = 1;
        ab_call(&g, GL(loc_3DDB8));
        G16(g.esi + 0x120) = AidNoTile;
        if (!original_hand_slot[doctor]) original_hand_slot[doctor] = (uint8_t)kit_slot;
        return 1;
    }
    if (!g.ebp) return 0;
    ab_swap_kit(&g);
    g.eax = g.esi;
    ab_call(&g, GL(loc_17C88));
    return 0;
}

/* Return the displaced item from its original swap slot. A spent or partially used kit
 * goes back into that slot as it is now, preserving the supplies actually consumed. */
static void GuestBandageRestoreHand(int doctor)
{
    uint8_t slot = original_hand_slot[doctor];
    if (!slot) return;
    original_hand_slot[doctor] = 0;

    HookRegs g = ab_regs;
    g.esi = AB_SOLDIER(doctor);
    if (!G8(g.esi + Active)) return;
    g.ebp = g.esi + (uint32_t)slot * 12u;
    ab_swap_kit(&g);
    g.eax = g.esi;
    ab_call(&g, GL(loc_17C88));
    if (G8(GL(loc_284F11)) == doctor) {
        g.eax = g.esi;
        g.ebx = 1;
        g.edx = 0;
        ab_call(&g, GL(loc_55FD8));
    }
}

/* void GuestBandageStop(int doctor). The stock cancellation lets the current movement step
 * settle and releases the patient from ongoing aid. */
static void GuestBandageStop(int doctor)
{
    HookRegs g = ab_regs;
    g.eax = (uint32_t)doctor;
    if (g.eax >= 8) return;
    g.esi = AB_SOLDIER(g.eax);
    if (!G8(g.esi + 0x182)) return;
    if (G8(g.esi + 0x1b9) >= 5) {
        g.eax = g.esi;
        g.edx = 1;
        ab_call(&g, GL(loc_3D98C));
        return;
    }
    if (G16(g.esi + 0x12a) >= AidTileLimit && G16(g.esi + 0x120) >= AidTileLimit) return;
    g.eax = g.esi;
    g.edx = 1;
    ab_call(&g, GL(loc_197D8));
}

/* void GuestBandageAidTick(int doctor). Native aid advances without world time. Native aid rates
 * use current AP; a medic may have spent almost all AP when combat ended, before the next
 * real-time round has refreshed it. */
static void GuestBandageAidTick(int doctor)
{
    HookRegs g = ab_regs;
    g.eax = (uint32_t)doctor;
    if (g.eax >= 8) return;
    g.esi = AB_SOLDIER(g.eax);
    if (!(g.eax = ab_doctor_ready(g.esi))) return;
    uint8_t points = G8(g.esi + 0x1a5);
    g.eax = g.esi;
    ab_call(&g, GL(loc_56210));
    G8(g.esi + 0x1a5) = (uint8_t)g.eax;
    g.eax = g.esi;
    ab_call(&g, GL(loc_15260));
    G8(g.esi + 0x1a5) = points;
}

/* autobandage_prompt: the tactical exit prompt's panel and native Yes/No buttons, with its
 * options (restore the scene and the pointer on return). 1 for Yes, 0 for No. */
static int ab_prompt(const HookRegs *r)
{
    HookRegs g = *r;
    uint32_t args[8] = { 0, 0, 0, 0, 0, 1, 1, 0 };
    g.ecx = 0;
    g.ebx = 0;
    g.edx = GL(loc_908E4);
    g.eax = guest_addr(HostText("STR_JAP_TACTICAL_AB_PROMPT_TEXT", "Auto-bandage squad?"));
    host_guest_checkpoint(&g);   /* where the assembly had a timer checkpoint */
    host_guest_call(&g, GL(loc_278A0), 8, args);
    return g.eax == 1;
}

/* ---- the hooks (patch-autobandage.ps1) ------------------------------------------------------ */

/* After the sector victory routine (loc_3A0B0) of the enemy death routine: the count reached zero.
 * Returning to real time after quiet turns or loss of contact never passes through this site. */
/* settings.json "autoBandage": 0 = never offered (default 1; the settings screen changes it at once) */
static int ab_enabled(void)
{
    const char *text = HostSettingText("autoBandage");
    return !text || !(*text == '0' || *text == 'f');
}

/* The combat is over: move orders that ran out of action points in turn-based combat stay behind
 * (destination +0x120 / +0x12a set, the merc standing still) and the mercs would walk on later.
 * On the first safe frame after the last enemy died they are dropped the way the game stops a merc
 * (whether or not auto-bandage is on); a merc that is actually walking keeps going. */
static int cleared_sector = -1;

static void drop_waiting_orders(void)
{
    for (int slot = 0; slot < MercCount; ++slot)
        if (GuestBandageMoving(slot) && GuestBandageStanding(slot)) {
            if (ab_log()) fprintf(stderr, "Combat over: merc %d's waiting move order dropped\n", slot);
            GuestBandageStop(slot);
        }
}

void HookAbSectorClear(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    cleared_sector = G8(GL(loc_22A039));
    if (!ab_enabled()) return;
    HostAutoBandageClear(G8(GL(loc_22A039)));
}

/* loc_10A7D: every tactical frame, after the native turn-mode update and before accepting new
 * tactical commands. safe = -1 while enemies are left (cancels), 0 while something else is going
 * on, 1 when the squad may be offered aid or the medics may work. */
void HookAbFrame(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(GL(loc_92DCC)) && HostMinePrompt(r)) {
        HookRegs outer = ab_regs;
        ab_regs = *r;
        HostAutoBandageCancel();
        ab_regs = outer;
        return;
    }
    uint32_t sector = G8(GL(loc_22A039));
    if (sector >= 60) return;
    int test_flags = diagnostic_flags();
    /* JA_DUTY_TEST (tests only): 300 tactical frames after the screen is up, the game's day-end duty
     * work (loc_4B48C: patients, doctors, training, repair) runs once, with every item's condition of
     * the squad logged before and after. */
    static int duty_frames;
    if ((test_flags & DutyTest) && G8(GL(loc_92DCC)) && ++duty_frames == 300) {
        for (int pass = 0; pass < 2; ++pass) {
            if (pass) {
                HookRegs d = *r;
                host_guest_call(&d, GL(loc_4B48C), 0, NULL);
            }
            unsigned capacity = HostRosterCapacity();
            for (unsigned slot = 0; slot < capacity; ++slot) {
                uint32_t s = HostRosterRecord(slot);
                if (!G8(s + Active)) continue;
                char line[256];
                int at = snprintf(line, sizeof line, "Duty test %s: slot %u assignment %d |", pass ? "after" : "before",
                                  slot, G8(s + Assignment));
                for (int k = 0; k < 12 && at < (int)sizeof line - 16; ++k)
                    if (G8(s + (uint32_t)k * 12u))
                        at += snprintf(line + at, sizeof line - (size_t)at, " %d:%d=%d", k, G8(s + (uint32_t)k * 12u),
                                       (int8_t)G8(s + (uint32_t)k * 12u + 2u));
                fprintf(stderr, "%s\n", line);
            }
        }
    }
    /* JA_AB_TEST (tests only): 300 tactical frames after the screen is up, the enemies left in the
     * sector die through the game's own death routine (loc_3A4A4), so the combat ends as in play. */
    static int test_frames;
    if ((test_flags & BandageTest) && G8(GL(loc_92DCC)) && ++test_frames == 300) {
        for (int slot = MercCount; slot < 64; ++slot) {
            uint32_t s = GL(loc_FA958) + (uint32_t)slot * SoldierSize;
            if (!G8(s + Active) || !G8(s + InSector) || GS8(s + Health) <= 0) continue;
            fprintf(stderr, "Auto-bandage: test, soldier %d dies\n", slot);
            HookRegs k = *r;
            k.eax = s;
            k.edx = 0;
            host_guest_call(&k, GL(loc_3A4A4), 0, NULL);
        }
    }
    int safe = -1;
    if (!G8(GL(loc_22979D) + sector * 9u)) {
        safe = 0;
        if (!G8(GL(loc_92DCB)) && G8(GL(loc_92DCC)) && !G8(r->ebp - 4u) && !G8(GL(loc_92DE1)) &&
            !G8(GL(loc_22A129)) && !G8(GL(loc_9300C)) && !G8(GL(loc_222B50)) &&
            G8(GL(loc_284F28)) >= 0x40 && G8(GL(loc_229E00)) >= 0x30 && G32(GL(loc_229E04)) == 0xffffffffu)
            safe = 1;
    }
    HookRegs outer = ab_regs;
    ab_regs = *r;
    if (cleared_sector >= 0 && cleared_sector != (int)sector) cleared_sector = -1;
    if (cleared_sector == (int)sector && safe == 1) {
        cleared_sector = -1;
        drop_waiting_orders();
    }
    if (HostAutoBandageTick((const unsigned char *)guest_ptr(GL(loc_FA958)), (int)sector, safe) == 1)
    {
        int yes = ab_prompt(r);
        if (ab_log()) fprintf(stderr, "Auto-bandage: offered in sector %u, answer %s\n", sector, yes ? "yes" : "no");
        HostAutoBandageAnswer(yes);
    }
    ab_regs = outer;
}

/* loc_107BC: tactical entry, and after loading, when unit IDs may refer to a different squad. */
void HookAbReset(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    cleared_sector = -1;
    HostGroupResetMoves();
    HostAutoBandageReset();
    HostMineReset();
}

/* loc_11358, loc_2C8CF: leaving the tactical map or replacing soldier records from a confirmed
 * load. The medics' current orders are stopped first. */
void HookAbLeave(HookRegs *r)
{
    HOOK_COUNT();
    HostMineReset();
    HostMapResetPatrols();
    HookRegs outer = ab_regs;
    ab_regs = *r;
    HostAutoBandageCancel();
    ab_regs = outer;
    HostAutoBandageReset();
}

/* autobandage_input (loc_13490 while aid runs): the scheduler owns the medics' orders and
 * equipment changes; tactical input is consumed, including save shortcuts. Escape (or the key
 * that follows a zero, 1) cancels. The listing returns eax = 0 after the hook. */
void HookAbInput(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    ab_call(&g, GL(loc_5616C));
    if (!g.eax) return;
    ab_call(&g, GL(loc_560F4));
    if ((g.eax & 0xffu) != 27) {
        if (g.eax & 0xffu) return;
        ab_call(&g, GL(loc_560F4));
        if ((g.eax & 0xffu) != 1) return;
    }
    HookRegs outer = ab_regs;
    ab_regs = *r;
    HostAutoBandageCancel();
    ab_regs = outer;
}
