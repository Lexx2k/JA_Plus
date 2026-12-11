# Compile the production relation routines (host-mods-relvoices.c): the 25 % a merc asks after his
# friend was let go, and the save block that keeps it. Requires clang on PATH or -Compiler.
param([string]$Compiler = 'clang')
$ErrorActionPreference = 'Stop'
$source = (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../host/host-mods-relvoices.c')) -replace "`r", ''
function Get-Function([string]$name) {
    $match = [regex]::Match($source, "(?ms)^(?:static )?(?:int|void|unsigned char \*)\s*${name}\([^)]*\)\n\{.*?^\}")
    if (!$match.Success) { throw "Cannot find production function $name" }
    return $match.Value
}
$header = @'
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define MERCS 256u
#define PROFILE_BYTES 0x5Au
#define CampaignRelMark "JARELAT\x01"
typedef int HookRegs;
static unsigned char guest_likes[MERCS], guest_rel_complain[MERCS], raised[MERCS];
static unsigned char guest_profiles[MERCS * PROFILE_BYTES], team[8][0x200], file[1024];
static uint32_t warned_shooter;
static unsigned written, at;
static unsigned HostRosterCapacity(void) { return 8; }
static unsigned HostRosterRecord(unsigned slot) { return slot; }
static void *guest_ptr(unsigned slot) { return team[slot]; }
static int logging(void) { return 0; }
static int HostCampaignWrite(HookRegs *r, unsigned char *bytes, unsigned size) { memcpy(file, bytes, size); written = size; return 1; }
static int HostCampaignRead(HookRegs *r, unsigned char *bytes, unsigned size) {
    if (at + size > written) return 0;
    memcpy(bytes, file + at, size); at += size; return 1;
}
'@
$cases = @'
static unsigned word(const unsigned char *p) { return p[0] | p[1] << 8; }
static void set(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
/* loc_65B40: at the end of the day the contract salaries go over the profile fees */
static void end_of_day(void) {
    for (int i = 0; i < 8; ++i) if (team[i][0x182]) memcpy(guest_profiles + team[i][0x179] * PROFILE_BYTES + 0x28, team[i] + 0x110, 2);
}
int main(void) {
    enum { Friend = 3, OnTeam = 10, Away = 20, Other = 30 };
    unsigned char *fee = guest_profiles + OnTeam * PROFILE_BYTES + 0x28, *away = guest_profiles + Away * PROFILE_BYTES + 0x28;
    memset(guest_likes, 99, sizeof guest_likes);
    guest_likes[OnTeam] = guest_likes[Away] = Friend;
    team[2][0x182] = 1; team[2][0x179] = OnTeam; team[2][0x183] = 80;
    set(fee, 400); set(team[2] + 0x110, 1000); set(away, 800);
    HookRegs r = 0;
    HostRelVoicesSave(&r);
    assert(!written);                                   /* nothing to keep: no block */
    guest_rel_fired(Friend);
    assert(word(team[2] + 0x110) == 1250 && word(away) == 1000);
    assert(guest_rel_complain[OnTeam] && !guest_rel_complain[Away] && !raised[Other]);
    end_of_day();
    assert(word(fee) == 1250);
    HostRelVoicesSave(&r);
    assert(written == 12 + 4 && !memcmp(file, CampaignRelMark, 8));
    HostRelVoicesReset();                               /* another campaign */
    assert(!raised[OnTeam] && !guest_rel_complain[OnTeam]);
    at = 12;
    assert(HostRelVoicesLoad(&r, 4) && raised[OnTeam] && raised[Away] && guest_rel_complain[OnTeam] && !guest_rel_complain[Away]);
    guest_rel_fired(Friend);                            /* once only, also after loading */
    assert(word(team[2] + 0x110) == 1250 && word(away) == 1000);
    at = 12; assert(!HostRelVoicesLoad(&r, 3));
    at = 12; assert(!HostRelVoicesLoad(&r, 6));
    puts("Passed the relation raise and save cases.");
    return 0;
}
'@
$work = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ('ja-relations-' + [guid]::NewGuid().ToString('N')))
try {
    $src = Join-Path $work 'test.c'; $exe = Join-Path $work 'test.exe'
    (@($header) + ('on_team', 'guest_rel_fired', 'HostRelVoicesReset', 'HostRelVoicesSave', 'HostRelVoicesLoad' |
        ForEach-Object { Get-Function $_ }) + $cases) | Set-Content -LiteralPath $src -Encoding ascii
    & $Compiler -std=c11 $src -o $exe
    if ($LASTEXITCODE) { throw "Compiler failed ($LASTEXITCODE)" }
    & $exe
    if ($LASTEXITCODE) { throw "Relation regression failed ($LASTEXITCODE)" }
} finally { Remove-Item -LiteralPath $work -Recurse -Force }
