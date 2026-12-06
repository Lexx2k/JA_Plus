# Fixes to the original game. Each fix has its own
# mark, so the script can be run again when a fix is added.
#
# 1. Escape on the tactical screen with an action pending (loc_142EA): the handler deselects
#    the soldier (loc_33570 sets loc_284F0E to 0x40, "nobody") and then reads soldier pointer
#    number 0x40 from the 40-entry table loc_100958, which is map data. loc_1D2BC then tests a
#    byte through that value for the action kinds 0x91, 0xB5 and 0xA4. Under DOS the read hit
#    low memory and did no harm; here it faults. loc_1D2BC now leaves the action unchanged when
#    it is not given a real pointer.
#
# 2. Tile effects in save games. The table loc_229E24 (10 records of 11 bytes: active, a
#    counter, a pointer at +7 to the effect's frame list, set by loc_15720) is written to the
#    save as it is, pointer included. Under DOS the program always sat at the same address, so
#    the pointer was still right after loading. Here the address differs from start to start
#    and from build to build, and the map redraw (loc_16BAB) faulted on the stale pointer right
#    after a load. The pointer is now stored relative to the start of the game's data
#    (loc_90000) with the top bit set, and turned back after writing and after reading. A
#    record that still holds a plain address comes from a save made before this fix; its
#    effect is switched off, because the address cannot be trusted.
#
# 3. The font renderer's right-edge clip can leave no columns to draw. Its
#    glyph blitters expect a positive width and would write past the picture.
#
# 4. Low wisdom and dexterity can give a doctor a negative daily capacity. Clamp it
#    before the assignment preview reads it and before loc_483AC caps it to kit supplies.
# 5. Consuming a key from the middle of a pocket stack must clear that stack's tail.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
$before = $source

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Fixes patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if (-not $source.Contains('FIXES_APPLIED_MARK')) {
    Swap 'action test without a soldier' "loc_1D2DF:`ncmp byte [edx+0x183], 0x0`n" "loc_1D2DF:`ncmp edx, 0x10000 ; FIXES_APPLIED_MARK`njb loc_1D30B`ncmp byte [edx+0x183], 0x0`n"
}

if (-not $source.Contains('HOST_HOOK HookFixPackEffects')) {
    # The pointer conversion is HookFixPackEffects / HookFixUnpackEffects (host-mods.c, source\host\host-hook.h).
    # loc_758AD reads a block from the save file (it is called from the restore routine loc_2C898), loc_75FE3 writes one (save routine loc_2D880).
    Swap 'effects read from a save' "mov edx, 0x6e`nmov eax, loc_229E24`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n" "mov edx, 0x6e`nmov eax, loc_229E24`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`nHOST_HOOK HookFixUnpackEffects`n"
    Swap 'effects written to a save' "mov edx, 0x6e`nmov eax, loc_229E24`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_75FE3`n" "HOST_HOOK HookFixPackEffects`nmov edx, 0x6e`nmov eax, loc_229E24`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_75FE3`nHOST_HOOK HookFixUnpackEffects`n"
    $source = "extern _HookFixPackEffects`nextern _HookFixUnpackEffects`n" + $source
}

if (-not $source.Contains('FIXES_TEXT_WIDTH_MARK')) {
    Swap 'empty glyph after right-edge clipping' "loc_359C2:`ncmp dword [esp+0x3c], 0x12c" "loc_359C2:`ntest esi, esi ; FIXES_TEXT_WIDTH_MARK`njle loc_35A96`ncmp dword [esp+0x3c], 0x12c"
}

if (-not $source.Contains('fixes_doctor_capacity_ready:')) {
    Swap 'nonnegative doctor capacity' "lea edx, [eax+eax]`nmov eax, ebx`nmov [ecx], edx`n" @"
lea edx, [eax+eax]
test edx, edx
jge fixes_doctor_capacity_ready
xor edx, edx
fixes_doctor_capacity_ready:
mov eax, ebx
mov [ecx], edx

"@
}

if (-not $source.Contains('FIXES_POCKET_KEY_MARK')) {
    Swap 'pocket key stack tail' "loc_3AF66:`nmov byte [edi+0xb], 0x0`n" `
        "loc_3AF66:`nimul eax, dword [esp+0x4], 0xc ; FIXES_POCKET_KEY_MARK`nmov byte [edi+eax+0xb], 0x0`n"
}

if (-not $source.Contains('HOST_HOOK HookFixPlantCharge')) {
    Swap 'place one timed charge before starting its fuse' "mov eax, esi`nmov byte [esi+0x2], 0xffffffff`nACTION_CALL`ncall loc_5ABCC`nmov eax, [loc_92DC8]" `
        "mov eax, esi`nACTION_CALL`ncall loc_5ABCC`nHOST_HOOK HookFixPlantCharge`njc fixes_charge_refresh`nmov eax, [loc_92DC8]"
    Swap 'skip the stock drop for a planted charge' "call loc_157BC`npush 0x1`npush 0x0`npush 0x1`npush 0x1`nmov ebx, [esi+0x8]" `
        "call loc_157BC`ntest ebp, ebp`njnz fixes_charge_skill`npush 0x1`npush 0x0`npush 0x1`npush 0x1`nmov ebx, [esi+0x8]"
    Swap 'skill after planting a charge' "call loc_3FC78`nxor ecx, ecx`nmov eax, esi`nACTION_CALL`ncall loc_62A68`nACTION_UNCONDITIONAL_JUMP`njmp loc_3CCB3" `
        "call loc_3FC78`nfixes_charge_skill:`nxor ecx, ecx`nmov eax, esi`nACTION_CALL`ncall loc_62A68`nACTION_UNCONDITIONAL_JUMP`njmp loc_3CCB3"
    Swap 'keep unplanted charges in hand' "call loc_17B70`nmov eax, esi`nACTION_CALL`ncall loc_470B0`nmov dh, [loc_284F11]" `
        "call loc_17B70`nmov eax, esi`nHOST_HOOK HookFixClearPlantedItem`nfixes_charge_refresh:`nmov dh, [loc_284F11]"
    $source = "extern _HookFixPlantCharge`nextern _HookFixClearPlantedItem`n" + $source
}

if (-not $source.Contains('fixes_recipe_store')) {
    # Skill-based crafting makes one unit. The input's units byte can be 99
    # for a non-stackable item. Keep the condition computed by the skill check.
    $store = "mov al, [esi+_guest_recipes+2]`nmov [ebp+0x0], al"
    Swap 'initialize crafted stack' $store @"
cmp byte [esi+_guest_recipes+3], 3
jne fixes_recipe_store
movzx eax, byte [esi+_guest_recipes+2]
imul eax, eax, 12
cmp byte [eax+_guest_items+4], 1
jbe fixes_recipe_store
$store
mov byte [ebp+1], 1
mov dword [ebp+8], 0
jmp loc_4AAA4
fixes_recipe_store:
$store
"@
    # A 12-byte record holds the first condition and up to four more.
    # Treat a malformed old stack as one item when removing its first piece.
    Swap 'bound stack removal' "loc_53625:`nmov al, [ecx+0x8]" "loc_53625:`ncmp byte [ecx+1], 5`nja loc_5361A`nmov al, [ecx+0x8]"
}

if (-not $source.Contains('fixes_merge_sound_sync')) {
    # Only successful combinations use a sentinel caption to request one-shot playback.
    foreach ($site in @(@('loc_49B1C','loc_90BE8'), @('loc_546FA','loc_91028'))) {
        Swap 'nonblocking merge cue' "$($site[0]):`nmov edx, $($site[1])" "$($site[0]):`nmov edx, -1"
    }
    Swap 'play the merge cue from the open INV archive' "call loc_534A4`nmov edx, 0x46`nmov [loc_229D18], eax" @"
call loc_534A4
cmp esi, -1
jnz fixes_merge_sound_sync
mov [loc_229D18], eax
test eax, eax
jnz loc_25B79
HOST_HOOK HookMergeSound
jmp loc_25B79
fixes_merge_sound_sync:
mov edx, 0x46
mov [loc_229D18], eax
"@
    $source = "extern _HookMergeSound`n" + $source
}

if ($source -ne $before) { [IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII) }
