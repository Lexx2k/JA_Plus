# Bullets: speed, drawing for the zoomed-out map and the tracer (host part: host-mods-ai.c, the
# Hook* functions of the bullet section; the zoomed-out minimum and the tracer are composed in
# host-zoom.c). Once patch-bullets.ps1 to patch-bullets4.ps1; every site is one HOST_HOOK line
# (source\host\host-hook.h). Apply after patch-weapons.ps1 (guest_wx, the mortar's steps).
#
# 1. Bullet speed (settings.json "bulletSpeedPercent", default 150, 25..400): gun shots fly that
# many percent as fast as in the original.
# How the game moves a projectile (loc_57BB8, called once per main-loop pass for every soldier
# whose projectile state [soldier+0x1bf] is 3):
#   - [soldier+0xcc] is a countdown that the 10 ms timer (loc_5EE98) lowers by 10 per tick.
#     While it is above 0 the routine returns. Otherwise it sets it to 15 and moves the
#     projectile by [soldier+0x1cb] Bresenham steps of one map unit each, testing tile changes,
#     obstacles (loc_46F70) and hits (loc_577B4) after every step. So one batch per 20 ms of
#     timer time (15 -> 5 -> -5), independent of how many passes the main loop makes.
#   - [soldier+0x1cb] is set when the shot starts (loc_58DE4): a gun shot takes byte 4 of the
#     weapon record (M16: 12 steps), a throw 2 (the mortar 4, patch-weapons.ps1).
# The 20 ms batches stay; only the number of original steps of a gun-shot batch changes: steps *
# percent / 100 with the remainder carried to the next batch (per soldier), so 150 % gives 1.5x
# steps on average, every step still tested as before. Thrown items, the mortar shell and the
# grenade from the launcher (guest_wx "fires" 1) keep the original count. HookBulletShot and
# HookBulletThrow note at the start whether the projectile is a bullet (guest_bul_gun),
# HookBulletBatch works out the steps of each batch (guest_bul_limit, which the step loop compares
# with; ZF = 1: a bullet's batch without a step returns at once).
#
# 2. Drawing (once patch-bullets2/3/4.ps1). The game draws a flying projectile on every map redraw
# (loc_17548, for every soldier whose [soldier+0x1c7] is set) with picture [soldier+0x1c5] at its
# map position into the map picture; a gun's bullet is picture 0xd2-0xdb or 0: one white pixel
# with a dark shadow pixel three pixels to the lower right. Zoomed out, the map picture is shown
# reduced (level 3 = 1/2, level 6 = 1/4), so the bullet would shrink to a fraction of a window
# pixel. HookBulletDraw takes the place of the call of loc_1698C there: the game draws the
# projectile as always (so it shrinks with the map like everything else); for a gun's bullet the
# hook also hands its picture pixels and their place in the logical view, with the soldier, the
# scroll position and the frame's map area, to the host (HostBulletRecord, one list per map
# redraw), at every zoom level. When the host composes the zoomed-out map in the window (box
# filter), it puts each of those pixels back at full colour into the one window pixel that covers
# it, where one window pixel covers more than one view pixel (darker pixels first, so the white dot
# wins over its shadow). From the same records it keeps a short history of the bullet's places
# and draws a tracer behind it (settings.json "bulletTracer", "bulletTracerLength"). The game's
# own drawing, hit tests and timing are as before; the hook is only reached for a projectile the
# game shows ([soldier+0x1c7]), so a hidden bullet (first steps, over trees and structures)
# leaves a gap the host sees.
#
# 3. Test aid (JA_BULLET_TRACE=1 or "bulletLog"): one log line per shot, batch, hit and wall
# (HookBulletHit, HookBulletWall; the shot and the batch from their hooks). The hooks keep every
# register and flag.
#
# Every snippet must match exactly the count given.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$Path = (Resolve-Path -LiteralPath $Path).Path
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookBulletBatch')) { throw 'Bullet patch: already applied.' }

function T([string[]]$lines) { return ($lines -join "`n") + "`n" }
function Swap([string]$what, [string[]]$needle, [string[]]$replacement, [int]$expected = 1) {
    $n = T $needle
    $found = ([regex]::Matches($script:source, [regex]::Escape($n))).Count
    if ($found -ne $expected) { throw "Bullet patch: '$what' expected $expected times, found $found." }
    $script:source = $script:source.Replace($n, (T $replacement))
}

# At a closed door JA has already computed this projectile's impact. Keep the
# original handling of unlocked doors and the native open/sound/skill continuation.
Swap 'cumulative lock damage' @('call loc_39FD8', 'cwde ', 'cmp ecx, eax', 'ACTION_CONDITIONAL_JUMP_FORWARD', 'jge loc_577A9', 'mov eax, 0x3', 'ACTION_CALL', 'call loc_53538', 'test eax, eax', 'ACTION_CONDITIONAL_JUMP_FORWARD', 'jnz loc_577A9', 'movsx edi, di') @(
    'call loc_39FD8', 'cwde ', 'test ecx, ecx', 'jz bullet_native_door', 'HOST_HOOK HookBulletDoorLock',
    'jz bullet_native_door', 'jnc loc_577A9', 'jmp bullet_open_door', 'bullet_native_door:', 'cmp ecx, eax',
    'ACTION_CONDITIONAL_JUMP_FORWARD', 'jge loc_577A9', 'mov eax, 0x3', 'ACTION_CALL', 'call loc_53538',
    'test eax, eax', 'ACTION_CONDITIONAL_JUMP_FORWARD', 'jnz loc_577A9', 'bullet_open_door:', 'movsx edi, di')
# Shot starts, gun branch (after the steps per batch came from the weapon record): is it a bullet.
Swap 'gun shot: steps per batch' @('mov [esi+0x1cb], al', 'xor eax, eax', 'mov al, [esi+0x17a]', 'cmp eax, 0x8') `
    @('mov [esi+0x1cb], al', 'HOST_HOOK HookBulletShot', 'xor eax, eax', 'mov al, [esi+0x17a]', 'cmp eax, 0x8')
# Shot starts, throw branch (after the steps per batch were set): not a bullet.
Swap 'throw: steps per batch' @('cmp eax, 0x8', 'ACTION_CONDITIONAL_JUMP_FORWARD', 'jge near loc_590AB') `
    @('HOST_HOOK HookBulletThrow', 'cmp eax, 0x8', 'ACTION_CONDITIONAL_JUMP_FORWARD', 'jge near loc_590AB')
# Projectile step routine: a batch is due; work out how many steps it makes.
Swap 'step routine: batch due' @('jg near loc_580C2', 'mov dword [esi+0xcc], 0xf') `
    @('jg near loc_580C2', 'mov dword [esi+0xcc], 0xf', 'HOST_HOOK HookBulletBatch', 'jz loc_580C2')
# Step loop: compare with that count instead of [soldier+0x1cb].
Swap 'step loop: limit' @('inc dl', 'mov eax, [esi+0x1c8]', 'mov [esp+0x14], dl', 'xor edx, edx', 'sar eax, 0x18') `
    @('inc dl', 'movzx eax, byte [esi+0x17a]', 'mov eax, [eax*4+_guest_bul_limit]', 'mov [esp+0x14], dl', 'xor edx, edx')
# Test aid: the flight ends (hit, wall, out of the map).
Swap 'trace: hit' @('mov ecx, [esp+0xc]', 'ACTION_CALL', 'call loc_5713C') @('mov ecx, [esp+0xc]', 'HOST_HOOK HookBulletHit', 'ACTION_CALL', 'call loc_5713C')
Swap 'trace: wall' @('mov al, [esi+0x17a]', 'ACTION_CALL', 'call loc_57B34') @('HOST_HOOK HookBulletWall', 'mov al, [esi+0x17a]', 'ACTION_CALL', 'call loc_57B34')
# Projectile cleanup must preserve the target tile of a new attack.
Swap 'finish projectile' @('mov bl, [loc_92DD0]', 'mov word [eax+0xdc], 0xc41', 'mov [loc_284F28], dh') `
    @('mov bl, [loc_92DD0]', 'HOST_HOOK HookWpnFinishProjectile', 'mov [loc_284F28], dh')
# The two projectile loops of loc_17548 (soldiers 0-15 and 40-47).
Swap 'projectile drawing' @('mov al, [esi+0x1c5]', 'call loc_1698C') @('mov al, [esi+0x1c5]', 'HOST_HOOK HookBulletDraw') 2

$head = @"
extern _guest_bul_limit
extern _HookBulletDoorLock
extern _HookBulletShot
extern _HookBulletThrow
extern _HookBulletBatch
extern _HookBulletHit
extern _HookBulletWall
extern _HookBulletDraw
extern _HookWpnFinishProjectile

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
"Bullet patch applied to $Path"
